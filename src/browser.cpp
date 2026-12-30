// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include <infiltratr/timing.h>
#include "inspection.hpp"
#include "labels.hpp"
#include <linux/inotify.h>
namespace files {
using namespace os;
bool Browser::image_allowed(View file) const {
    if (!screen.graphical || !state.image_policy) return false;
    auto volume = volumes.containing(file);
    return state.image_policy == 2 ||
           (volume && !volume->remote && !volume->portable && !volumes.clipped);
}
void Browser::check_places() {
    for (unsigned i = 0; i < 7; ++i) {
        auto &place = special[i];
        Info dir{};
        auto volume = volumes.containing(place);
        visible[i] =
            i == 6 || (!place.empty() && ((volume && (volume->remote || volume->removable)) ||
                                          (!os::stat(place, dir) && folder(dir))));
    }
}
void Browser::init(int argc, char **argv, int start_index, bool snapshot) {
    places[0] = "Computer";
    special[0].assign("/");
    places[1] = "Home";
    special[1] = home();
    places[2] = "Desktop";
    special[2] = join(home(), "Desktop");
    places[3] = "Documents";
    special[3] = join(home(), "Documents");
    places[4] = "Downloads";
    special[4] = join(home(), "Downloads");
    places[5] = "Volumes";
    special[5].assign("/Volumes");
    places[6] = "Trash";
    special[6] = trash_folder();
    user_folders(special);
    volumes.scan();
    if (snapshot && volumes.has_bridge()) {
        Phones phones;
        volumes.discover(phones);
        volumes.publish(phones);
    }
    presentation.load();
    system_policy.dark = env("COLORFGBG").ends_with(";0");
    check_places();
    if (!snapshot && !secondary) (void)state.restore();
    if (start_index < argc) {
        while (state.count) state.tabs[--state.count] = {};
        Path root = cwd();
        for (int i = start_index; i < argc; i++) {
            auto value = View(argv[i]);
            Path arg = value.find("://") != View::npos && !value.starts_with("file://")
                           ? volumes.local(value)
                           : argument(root, value);
            if (arg.good && !arg.empty()) {
                auto volume = volumes.containing(arg);
                if (volume && (volume->remote || volume->removable)) {
                    if (!state.add(arg)) break;
                    continue;
                }
            }
            Info f{};
            if (!arg.good || os::stat(arg, f)) {
                notice("A requested location could not be opened.");
                continue;
            }
            if (!state.add(folder(f) ? arg.view() : parent(arg))) break;
            if (!folder(f)) pane().history.visits[0].refocus(base(arg));
        }
    }
    if (!state.count) state.add("/");
    if (!state.can_save) notice("The previous session is unreadable. It will be preserved.");
    refresh(true);
    if (!snapshot) {
        Map pending(64 * sizeof(Pending));
        Journal journal;
        unsigned count = 0;
        auto records = reinterpret_cast<Pending *>(pending.p);
        if (!records || !journal.open() || !journal.inspect(records, count))
            notice("Cannot inspect the journal. Check permissions or active operations.");
        else if (count) {
            body.reset();
            for (unsigned i = 0; i < count; i++) {
                Text<65536> detail;
                detail.add(records[i].kind)
                    .add(tr("\n   From  "))
                    .add(printable_path(records[i].source))
                    .add("\n   To    ")
                    .add(printable_path(records[i].destination))
                    .add("\n");
                records[i].recovery(detail);
                if (!detail.good || body.used + detail.used + 100 >= sizeof(body.data)) {
                    body.add(tr("More details available with files --pending"));
                    break;
                }
                body.add(detail).add("\n\n");
            }
            dialog = Dialog::Info;
            title.assign(tr("Unfinished operations   /   Check both locations before proceeding"));
        }
    }
}
void Browser::save_view() {
    for (unsigned i = 0; i <= unsigned(tab().split); i++) {
        auto &l = lists[i];
        auto &p = tab().panes[i];
        auto &visit = p.history.visits[p.history.pos];
        if (l.loading || l.error || p.recursive || p.history.path() != l.location.view()) continue;
        visit.first = l.first;
        if (!visit.refocus(l.size ? l.name(l.cursor) : View{})) state.can_save = false;
        SelectionNames names;
        if (l.marked_count) {
            for (unsigned n = 0; n < l.size && names.count < Pane::selection_limit; ++n)
                if (l.item(n).marked && !names.add(l.name(n))) {
                    state.can_save = false;
                    break;
                }
        }
        if (!p.selection.assign(names.view())) state.can_save = false;
    }
    schedule();
}
void Browser::refresh(bool switch_tab) {
    probe.cancel();
    down = 0;
    dragging = band = deferred = false;
    images.stop();
    last_click = 0;
    monitor.reset(int(sys(__NR_inotify_init1, O_CLOEXEC | O_NONBLOCK)));
    for (unsigned i = 0; i < 2; ++i) {
        List &l = lists[i];
        auto &p = tab().panes[i];
        auto &h = p.history;
        if (i == 1 && !tab().split) {
            l.cancel();
            l.location.reset();
            continue;
        }
        if (switch_tab) l.location.reset();
        l.first = h.visits[h.pos].first;
        l.focus.assign(h.visits[h.pos].focus());
        if (valid_remote(h.path())) {
            auto local = volumes.local(h.path());
            auto &visit = h.visits[h.pos];
            if (local.empty() || !visit.set(local, visit.focus())) {
                l.cancel();
                l.location.assign(h.path());
                l.error = -ENOTCONN;
                if (i == tab().active) notice("Remote tab offline. Press Enter to reconnect.");
                continue;
            }
        }
        l.start(h.path(), p.filter, state.options, p.recursive, monitor.n, &p.scope, nullptr,
                switch_tab ? p.selection.view() : View{});
    }
    refresh_at = 0;
    redraw = true;
}
void Browser::go(View location, View select_name) {
    Path stable_path(location);
    Path focus(select_name);
    if (stable_path.empty() || !stable_path.view().starts_with('/')) {
        notice("This folder is unavailable.");
        return;
    }
    save_view();
    auto &p = pane();
    auto &h = p.history;
    if (!h.go(stable_path)) {
        notice("This folder is unavailable.");
        return;
    }
    p.selection.reset();
    p.scope.count = 0;
    p.filter.reset();
    p.recursive = false;
    auto uri = volumes.uri(stable_path);
    p.mode = state.view(uri.empty() ? stable_path.view() : uri.view());
    if (!focus.empty()) h.visits[h.pos].refocus(focus);
    state.remember(stable_path);
    status.reset();
    refresh();
}
void Browser::step(int delta) {
    save_view();
    if (!pane().history.step(delta)) return;
    pane().selection.reset();
    pane().scope.count = 0;
    pane().filter.reset();
    auto uri = volumes.uri(path());
    pane().mode = state.view(uri.empty() ? path() : uri.view());
    pane().recursive = false;
    status.reset();
    refresh();
}
void Browser::new_tab(View target, View focus) {
    Path p(target);
    save_view();
    if (!state.add(p)) {
        notice("This window has reached 128 tabs.");
        return;
    }
    if (!focus.empty()) pane().history.visits[0].refocus(focus);
    refresh(true);
}
void Browser::close_tab() {
    if (state.count == 1) {
        running = false;
        return;
    }
    save_view();
    if (closed_count < 4) ++closed_count;
    for (unsigned i = closed_count - 1; i; --i) closed[i] = closed[i - 1];
    closed[0] = tab();
    for (unsigned i = state.active + 1; i < state.count; i++) state.tabs[i - 1] = state.tabs[i];
    state.tabs[--state.count] = {};
    state.active = min(state.active, state.count - 1);
    schedule();
    refresh(true);
}
void Browser::refresh_policy() {
    auto &s = system_policy;
    auto tick = now();
    if (s.reader) {
        int code{};
        auto done = sys(__NR_wait4, s.reader, &code, 1, 0);
        if (done == s.reader && !code) {
            auto &current = *reinterpret_cast<SystemPolicy::Readout *>(s.result.data);
            auto dark =
                current.scheme == 1 || (!current.scheme && env("COLORFGBG").ends_with(";0"));
            if (dark != s.dark || presentation.fallback != current.fallback ||
                __builtin_memcmp(&current.temporal, &presentation.policy,
                                 sizeof current.temporal)) {
                presentation.policy = current.temporal;
                presentation.select_resources();
                presentation.fallback |= current.fallback;
                s.dark = dark;
                redraw = true;
            }
        } else if (done == 0 || done == -EINTR) {
            if (tick < s.deadline) return;
            retire_reader(s.reader);
        }
        s.result.release();
        s.reader = 0;
    }
    if (tick < s.next || !running) return;
    s.next = tick + 5000;
    if (!reap_readers() || !s.result.allocate(sizeof(SystemPolicy::Readout))) return;
    auto &next = *::new (s.result.data) SystemPolicy::Readout{};
    s.deadline = tick + 2200;
    s.reader = sys(__NR_fork);
    if (!s.reader) {
        Presentation latest;
        latest.load();
        next.temporal = latest.policy;
        next.fallback = latest.fallback;
        if (screen.graphical && state.appearance == 0 && !env("DBUS_SESSION_BUS_ADDRESS").empty())
            (void)system_colour(next.scheme);
        quit(0);
    }
    if (s.reader < 0) s.reader = 0;
}
void Browser::refresh_phones() {
    auto &task = portable_reader;
    auto tick = now();
    if (task.reader) {
        int code{};
        long done = sys(__NR_wait4, task.reader, &code, 1, 0);
        if (done == task.reader && !code) {
            if (volumes.publish(*reinterpret_cast<Phones *>(task.result.data))) {
                down = 0;
                check_places();
                redraw = true;
            }
        } else if (done == 0 || done == -EINTR) {
            if (tick < task.deadline) return;
            retire_reader(task.reader);
            if (volumes.publish(Phones{})) {
                down = 0;
                redraw = true;
            }
        }
        task.reader = 0;
        task.result.release();
    }
    if (!running || tick < task.next) return;
    task.next = tick + 2500;
    if (!volumes.has_bridge() || !reap_readers() || !task.result.allocate(sizeof(Phones))) return;
    task.deadline = tick + 1800;
    task.reader = sys(__NR_fork);
    if (!task.reader) {
        auto &out = *::new (task.result.data) Phones{};
        volumes.discover(out);
        quit(0);
    }
    if (task.reader < 0) task.reader = 0;
}
void Browser::poll() {
    refresh_policy();
    reap_readers();
    finish_jump();
    refresh_phones();
    if (images.collect()) redraw = true;
    if (dialog == Dialog::Devices && now() >= devices_due) {
        volumes.scan();
        Text<32768> next;
        volumes.report_devices(next);
        if (body.view() != next.view()) {
            body = next;
            redraw = true;
        }
        devices_due = now() + 2500;
    }
    if (filter_deadline && now() >= filter_deadline) {
        filter_deadline = 0;
        if ((dialog == Dialog::Filter || dialog == Dialog::Search) && input.used <= 510) {
            if (!filtering) save_view();
            list().start(path(), input, state.options, dialog == Dialog::Search, -1, &search_scope);
            filtering = true;
            redraw = true;
        }
    }
    if (volumes.changed()) {
        portable_reader.next = 0;
        check_places();
        redraw = true;
        down = 0;
        refresh_at = now() + 100;
    }
    for (unsigned i = 0; i <= unsigned(tab().split); i++)
        if (lists[i].collect(state.options)) redraw = true;
    if (monitor) {
        char events[8192];
        if (read(monitor.n, events, sizeof events) > 0) refresh_at = now() + 240;
    }
    if (notifier) {
        int status_code{};
        if (sys(__NR_wait4, notifier, &status_code, 1, 0) != 0) notifier = 0;
    }
    if (worker) {
        if (!running) __atomic_store_n(&channel->paused, 0, __ATOMIC_RELEASE);
        int exitcode = 0;
        auto pid = sys(__NR_wait4, worker, &exitcode, 1, 0);
        if (pid > 0 || pid == -ECHILD) {
            worker = 0;
            if (exitcode || !__atomic_load_n(&channel->ready, __ATOMIC_ACQUIRE)) {
                inspecting = false;
                platform_action.reset();
                notice("Worker stopped. Inspect both locations and the journal.");
                refresh();
            } else if (!platform_action.empty()) {
                bool connected = platform_action.view() == "connect";
                platform_action.reset();
                auto &r = channel->result;
                if (connected && r.error == -EKEYREJECTED)
                    show(
                        Dialog::SignIn, "Desktop sign-in",
                        tr("Authentication failed. Press Enter to open the location with the "
                           "desktop provider. After signing in, reconnect in Files. Esc cancels."));
                else if (r.error)
                    show(Dialog::Info, "Desktop request stopped", platform_error(r.error));
                else
                    notice(r.target);
                volumes.scan();
                check_places();
                if (connected && !r.error && valid_remote(path()) &&
                    path() == platform_target.view())
                    refresh(true);
                else if (connected && !r.error && r.target.view().starts_with('/'))
                    go(r.target);
                else
                    refresh();
            } else {
                auto tick = now();
                if (!notifier && should_notify(worker_started, tick, last_notification, inspecting,
                                               waiting, channel->result.error)) {
                    last_notification = tick;
                    notifier = sys(__NR_fork);
                    if (!notifier) {
                        notify_completion(channel->result.error != 0);
                        quit(0);
                    }
                    if (notifier < 0) notifier = 0;
                }
                result();
            }
            redraw = true;
        } else if (infiltratr_interval_due(double(now()), double(last_paint), 180.0))
            redraw = true;
    }
    advance_queue();
    if (refresh_at && now() >= refresh_at && !worker && !lists[0].loading && !lists[1].loading &&
        dialog == Dialog::None) {
        save_view();
        refresh();
    }
    if (dirty && !secondary && now() >= save_at && !worker && dialog == Dialog::None) {
        save_view();
        dirty = false;
        if (!state.store(&volumes)) notice("Session could not be saved.");
    }
}
void Browser::request_window(View location, bool transfer) {
    if (!exchange.enabled) {
        notice("Open a graphical session to use multiple windows.");
        return;
    }
    if (transfer && (waiting || worker || lists[0].loading || lists[1].loading)) {
        notice("Wait for the active tab to finish loading and transferring.");
        return;
    }
    if (transfer) save_view();
    target_window.assign(location);
    target_focus.reset();
    transfer_tab = transfer;
}
void Browser::activate() {
    auto &l = list();
    if (!l.size) return;
    auto selected = l.full(l.cursor);
    if (pane().recursive) {
        go(parent(selected), base(selected));
        return;
    }
    if (folder(l.item(l.cursor).id)) {
        if (state.open_policy == 1)
            new_tab(selected);
        else if (state.open_policy == 2) {
            request_window(selected);
        } else
            go(selected);
    } else if (regular(l.item(l.cursor).id))
        open_file(false);
    else
        inspect_item(true);
}
void Browser::dismiss() {
    trash_selection.reset();
    if (dialog == Dialog::Password) password.clear();
    exchange.text_request = false;
    dialog = Dialog::None;
    filter_deadline = 0;
    if (filtering) {
        filtering = false;
        refresh();
    }
}
void Browser::prompt(Dialog which, View heading, View initial) {
    composition.reset();
    dialog = which;
    search_scope.count = 0;
    title.assign(tr(heading));
    input.assign(initial);
    caret = anchor = input.used;
    if (which == Dialog::PathEntry || which == Dialog::Pattern) anchor = 0;
    if (which == Dialog::Rename) {
        anchor = 0;
        size_t dot = input.view().rfind('.');
        if (dot != View::npos && dot && !folder(work.items[0].id)) caret = dot;
    }
    redraw = true;
}
void Browser::show(Dialog which, View heading, View message) {
    title.assign(which == Dialog::Preview ? heading : tr(heading));
    dialog = which;
    body.assign(which == Dialog::Info || which == Dialog::Help ? tr(message) : message);
    scroll = 0;
    redraw = true;
}
void Browser::capture(Op op, bool stash) {
    if (worker) {
        notice("An operation is already running.");
        return;
    }
    auto &r = stash ? clipboard : work;
    if (!gather(r, op)) return;
    if (stash) {
        publish();
        return;
    }
    capture_ready(op);
}
bool Browser::gather(Request &r, Op op) {
    auto &l = list();
    r.bound = r.contents_only = false;
    r.member.reset();
    r.op = op;
    r.count = 0;
    r.conflict = Conflict::Ask;
    r.confirmed.conflicts = 0;
    r.destination.reset();
    r.parameter = 0;
    if (creating(op)) {
        Source &s = r.items[0];
        s.path.assign(path());
        if (!l.catalogue || l.loading || l.error || l.location.view() != path() ||
            !folder(s.id = l.catalogue->directory_id)) {
            notice("Choose a folder.");
            return false;
        }
        r.count = 1;
    } else {
        auto count = l.marked();
        if (count > batch_limit) {
            notice("Choose up to 512 items.");
            return false;
        }
        if (!l.size || l.loading || pane().recursive) {
            notice("Select items in their original folder first.");
            return false;
        }
        for (unsigned i = 0; i < l.size; i++)
            if (count ? l.item(i).marked : i == l.cursor) {
                auto &s = r.items[r.count++];
                s.path = l.full(i);
                s.id = l.item(i).id;
            }
    }
    return true;
}
void Browser::capture_ready(Op op) {
    auto &r = work;
    if (r.count != 1 && op != Op::Batch && op != Op::Copy && op != Op::Move && op != Op::Trash &&
        op != Op::Delete && op != Op::Restore) {
        notice("Select a single item.");
        return;
    }
    switch (op) {
    case Op::Folder:
        prompt(Dialog::Folder, "New folder");
        return;
    case Op::Empty:
        prompt(Dialog::Empty, "New file");
        return;
    case Op::Sparse:
        prompt(Dialog::Sparse, "Sparse file    /    Size in bytes, a space, then the name");
        return;
    case Op::Batch:
        prompt(Dialog::Batch, "Rename pattern    /    {stem} {ext} {nnn} {date} {upper}",
               "{stem}-{nnn}{ext}");
        return;
    case Op::Rename:
        prompt(Dialog::Rename, "Rename", base(r.items[0].path));
        return;
    case Op::HardLink:
        prompt(Dialog::Hard, "New hard link");
        return;
    case Op::SymLink:
        prompt(Dialog::Soft, "New symbolic link");
        return;
    case Op::AccessAcl:
    case Op::DefaultAcl: {
        const auto &item = r.items[0];
        if (!regular(item.id) && !folder(item.id)) {
            notice("Choose a file or folder.");
            return;
        }
        look(op == Op::DefaultAcl ? Read::Defaults : Read::Access);
        return;
    }
    case Op::Owner: {
        Line ids;
        ids.number(r.items[0].id.st_uid).ch(':').number(r.items[0].id.st_gid);
        prompt(Dialog::Owner, "Change ownership    /    Numeric UID:GID    /    Enter applies",
               ids);
        return;
    }
    case Op::Mode: {
        Line mode;
        mode.number(r.items[0].id.st_mode & 0777, 8, 3);
        prompt(Dialog::Mode, "Permissions    /    Octal mode", mode);
        return;
    }
    case Op::Trash:
    case Op::Delete: {
        Line m;
        m.add(op == Op::Delete ? tr("Permanently delete ") : tr("Move to Trash    "))
            .number(r.count)
            .add(r.count == 1 ? tr(" item?") : tr(" items?"));
        Text<32768> details;
        for (unsigned i = 0; i < r.count && details.used < 29000; i++)
            details.add(printable_path(r.items[i].path)).ch('\n');
        show(op == Op::Delete ? Dialog::Erase : Dialog::Trash, m, details);
        return;
    }
    case Op::Copy:
    case Op::Move: {
        auto other = tab().split ? tab().panes[1 - tab().active].history.path() : path();
        prompt(op == Op::Copy ? Dialog::CopyTo : Dialog::MoveTo,
               op == Op::Copy ? "Copy to folder" : "Move to folder", other);
        return;
    }
    case Op::Member:
        r.destination.assign(tab().split ? tab().panes[1 - tab().active].history.path() : path());
        prompt(Dialog::Member,
               "Copy member to other pane or current folder    /    Exact name inside archive");
        return;
    case Op::Append:
        prompt(Dialog::Append, "Add selection to existing ZIP    /    Enter the archive path");
        return;
    case Op::Extract:
    case Op::Tar:
    case Op::Zip:
        r.destination.assign(path());
        break;
    default:
        break;
    }
    start();
}
void Browser::request_service(View action, View target) {
    if (worker || waiting) {
        notice("Finish active operations first.");
        return;
    }
    platform_action.assign(action);
    platform_target.assign(target);
    start();
    if (!worker) platform_action.reset();
}
void Browser::start() {
    if (worker) return;
    probe.cancel();
    dialog = Dialog::None;
    if (platform_action.empty() && !inspecting && (work.op == Op::Copy || work.op == Op::Move) &&
        !work.bound) {
        // Bind an already displayed destination by identity. Other typed
        // paths are opened and checked by the operation worker's preflight.
        for (unsigned i = 0; i <= unsigned(tab().split); ++i) {
            const auto &l = lists[i];
            if (l.location.view() == work.destination.view() && !l.loading && !l.error &&
                l.catalogue) {
                work.directory = l.catalogue->directory_id;
                work.bound = true;
                break;
            }
        }
    }
    if (!shared.allocate(sizeof(Channel))) {
        password.clear();
        notice("Insufficient memory.");
        return;
    }
    channel = ::new (shared.data) Channel{};
    if (!password.pass_to_worker()) {
        password.clear();
        notice("Cannot secure password memory.");
        return;
    }
    worker_started = now();
    worker = sys(__NR_fork);
    if (worker) {
        password.clear();
        trash_selection.reset();
    }
    if (worker < 0) {
        worker = 0;
        notice("Could not start file operation.");
        return;
    }
    if (!worker) {
        if (platform_action.view() == "format")
            channel->result.error = formatting.execute(channel->result.target, true);
        else if (!platform_action.empty())
            channel->result.error =
                platform_request(platform_action, platform_target, channel->result.target);
        else if (work.op == Op::Delete && !work.count && trash_selection.count)
            channel->result = trash_selection.empty(*channel);
        else if (inspecting && archive_preview)
            channel->result.error = archive_list(work.items[0], *channel, channel->details);
        else if (inspecting)
            channel->result.error = examine(work.items[0], *channel, checksum, channel->details);
        else {
            if (password.used && !password.relock())
                channel->result.error = -ENOMEM;
            else
                channel->result = perform(work, *channel, password.value());
            password.clear();
        }
        __atomic_store_n(&channel->ready, 1, __ATOMIC_RELEASE);
        quit(0);
    }
    status.reset();
    redraw = true;
}
void Browser::inspect_deep(View expected, bool archive) {
    archive_preview = archive;
    auto &l = list();
    if (worker || !l.size || l.loading) {
        notice("Choose an available file or folder.");
        return;
    }
    work.items[0] = {l.full(l.cursor), l.item(l.cursor).id};
    work.count = 1;
    work.op = Op::Copy;
    checksum.assign(expected);
    inspecting = true;
    start();
    if (!worker) inspecting = false;
}
void Browser::result() {
    auto &r = channel->result;
    if (inspecting) {
        inspecting = false;
        if (archive_preview) {
            archive_preview = false;
            if (r.error)
                show(Dialog::Info, "Archive inspection failed", describe(r.error));
            else
                show(Dialog::Preview, base(work.items[0].path), channel->details);
            return;
        }
        if (r.error)
            show(Dialog::Info, "Inspection stopped",
                 r.error == -EBADMSG ? View("SHA-256 does not match.") : describe(r.error));
        else
            show(Dialog::Info,
                 folder(work.items[0].id) ? "Folder totals"
                 : checksum.empty()       ? "File SHA-256"
                                          : "File SHA-256 verified",
                 channel->details);
        return;
    }
    if ((work.op == Op::Member || work.op == Op::Extract) && r.retained.empty() && !r.uncertain &&
        (r.error == -ENOKEY || r.error == -EKEYREJECTED)) {
        if (!password.create()) {
            notice("Cannot secure password memory.");
            return;
        }
        prompt(Dialog::Password, r.error == -ENOKEY
                                     ? "Archive password    /    Hidden    /    Esc cancels"
                                     : "Password not accepted. Try again or Esc to cancel");
        return;
    }
    if (!r.error && work.op == Op::Trash && r.completed == 1) undo_trash.capture(r.target);
    if (r.error == -EEXIST && work.op == Op::Restore && work.conflict == Conflict::Ask &&
        !r.completed && channel->observed.conflicts) {
        work.confirmed = channel->observed;
        show(Dialog::Conflict, "Original location occupied",
             tr("K   Restore with a unique name\nS   Skip occupied locations\nEsc cancels"));
        return;
    }
    if (r.error == -EEXIST && channel->observed.conflicts && !r.completed && !r.uncertain &&
        work.conflict == Conflict::Ask && (work.op == Op::Copy || work.op == Op::Move)) {
        work.confirmed = channel->observed;
        Text<32768> comparison(tr("K  Keep both     S  Skip     R  Replace     Esc  Cancel\n\n"));
        if (work.contents_only)
            comparison.assign(tr("K  Keep both     S  Skip     Esc  Cancel\n\n"));
        if (!work.contents_only && work.op == Op::Copy && work.count == 1 &&
            folder(work.items[0].id) && folder(work.confirmed.entries[0]))
            comparison.add(
                tr("M  Merge folders. Only missing items are added. Any file collision stops "
                   "the merge.\n\n"));
        comparison.add(tr("Source and destination    ")).add(work.destination).add("\n");
        for (unsigned i = 0; i < work.count && comparison.used < 31500; ++i) {
            if (!work.confirmed.present[i]) continue;
            const auto &src = work.items[i];
            const auto &dst = work.confirmed.entries[i];
            comparison.add("\n")
                .add(base(src.path))
                .add(tr("\n  From   "))
                .add(summary(src.id.st_size))
                .add("   ")
                .add(presentation.show(long(src.id.st_mtime), true));
            comparison.add("\n  To     ")
                .add(summary(dst.st_size))
                .add("   ")
                .add(presentation.show(long(dst.st_mtime), true))
                .ch('\n');
        }
        show(Dialog::Conflict, "Destination conflict", comparison);
        return;
    }
    save_view();
    if (r.error) {
        auto details = failure_report(work.op, r, channel->planned ? channel->planned : work.count);
        bool retry = (work.op == Op::Copy || work.op == Op::Move) &&
                     work.conflict != Conflict::Merge && !r.uncertain && r.retained.empty() &&
                     r.error != -ECANCELED && r.error != -ESTALE && r.error != -EINVAL &&
                     r.next < work.count;
        if (retry && r.metadata_failure && work.op == Op::Copy)
            details.add(tr("\nC   Export private copies of regular data only. Omit permissions, "
                           "timestamps, tags, attributes and hard-link relationships."));
        if (retry) details.add(tr("\nR   Recheck and retry remaining items   /   Esc closes"));
        show(retry ? Dialog::Retry : Dialog::Info, "Operation stopped", details);
    } else {
        if (work.op == Op::Move && clipboard.op == Op::Move && clipboard.count &&
            clipboard.items[0].path.view() == work.items[0].path.view()) {
            clipboard.count = 0;
            exchange.release = exchange.owned;
        }
        Line message;
        message.number(r.completed).add(tr(" completed"));
        if (work.contents_only) message.add(tr(" without source attributes"));
        if (r.skipped) message.add("    ").number(r.skipped).add(tr(" skipped"));
        notice(message);
        for (unsigned i = 0; i <= unsigned(tab().split); i++) {
            auto &h = tab().panes[i].history;
            if (parent(r.target) == h.path()) h.visits[h.pos].refocus(base(r.target));
            lists[i].clear();
        }
    }
    refresh();
}
void Browser::complete() {
    auto which = dialog;
    dialog = Dialog::None;
    if (which >= Dialog::FormatDevice) {
        format_step(which);
        return;
    }
    if (input.empty() && which != Dialog::Label && which != Dialog::Indexed &&
        which != Dialog::Tags && which != Dialog::Filter && which != Dialog::Search &&
        which != Dialog::OpenWith) {
        notice("Enter a valid value.");
        return;
    }
    if (which == Dialog::Indexed) {
        pane().scope.count = 0;
        Line query("all:");
        query.add(input);
        if (!query.good) {
            notice("Shorten the search.");
            return;
        }
        save_view();
        pane().history.go("/");
        pane().recursive = true;
        pane().filter = query;
        refresh();
        return;
    }
    if (which == Dialog::Member || which == Dialog::Append) {
        if (which == Dialog::Member)
            work.member.assign(input);
        else
            work.destination = argument(path(), input, true);
        start();
        return;
    }
    if (which == Dialog::DeviceRequest) {
        View spec = input;
        auto op = field(spec, ' ');
        if (!device_action(op) || !spec.starts_with("/dev/"))
            notice("Enter an action and a /dev device.");
        else
            request_service(op, spec);
        return;
    }
    if (which == Dialog::Fields) {
        if (state.fields.read(input)) {
            schedule();
            notice("Detail columns updated.");
        } else
            notice("Expected type:11,size:14,date:26 or other field widths from 6 to 48.");
        return;
    }
    if (which == Dialog::TagImport) {
        catalogue_file = argument(path(), input, true);
        if (catalogue_file.empty()) {
            notice("Enter a valid value.");
            return;
        }
        prompt(Dialog::TagReplace, "Replace the whole tag catalogue    /    Type REPLACE");
        return;
    }
    if (which == Dialog::TagExport || which == Dialog::TagReplace) {
        if (which == Dialog::TagReplace && input.view() != "REPLACE") {
            notice("Import cancelled.");
            return;
        }
        Labels labels;
        auto rc = which == Dialog::TagExport ? labels.export_file(argument(path(), input, true))
                  : catalogue_file.empty()   ? labels.replace_tsv(exchange.received)
                                             : labels.import(catalogue_file);
        if (rc)
            notice(describe(rc));
        else {
            notice(which == Dialog::TagExport ? tr("Tag catalogue exported.")
                                              : tr("Tag catalogue imported."));
            refresh();
        }
        return;
    }
    if (which == Dialog::Tags) {
        Labels labels;
        if (auto rc = labels.edit(work, input))
            notice(describe(rc));
        else {
            notice("Tags updated.");
            refresh();
        }
        return;
    }
    if (which == Dialog::SaveSearch) {
        if (pane().scope.count) {
            notice("Choose one search root before saving.");
            return;
        }
        Searches saved;
        if (auto rc = saved.update(input, path(), pane().filter, pane().recursive,
                                   state.options.hidden, false))
            notice(describe(rc));
        else
            notice("Saved search updated.");
        return;
    }
    if (which == Dialog::Finder) {
        Searches saved;
        if (auto rc = saved.load()) {
            notice(describe(rc));
            return;
        }
        for (unsigned i = 0; i < saved.count; ++i) {
            const auto &preset = saved.rows[i];
            if (preset.name.view() != input.view()) continue;
            go(preset.directory);
            if (path() != preset.directory.view()) return;
            pane().filter = preset.expression;
            pane().recursive = preset.recursive;
            state.options.hidden = preset.hidden;
            refresh();
            return;
        }
        notice("Unknown saved search.");
        return;
    }
    if (which == Dialog::Batch) {
        work.destination = input;
        Text<32768> preview;
        if (auto rc = preview_rename(work, preview)) {
            show(Dialog::Info, "No items renamed", describe(rc));
            return;
        }
        show(Dialog::BatchConfirm, "Review all proposed names    /    Enter applies", preview);
        return;
    }
    if (which == Dialog::Template) {
        auto from = join(join(home(), "Templates"), input);
        if (!leaf(input) || !work.items[0].capture(from) || !regular(work.items[0].id)) {
            notice("Select a regular template in ~/Templates.");
            return;
        }
        work.op = Op::Template;
        work.count = 1;
        work.conflict = Conflict::Ask;
        work.confirmed.conflicts = 0;
        prompt(Dialog::Rename, "Create from template    /    New filename", input);
        return;
    }
    if (which == Dialog::Verify) {
        if (input.used != 64)
            notice("Expected 64 hexadecimal characters.");
        else
            inspect_deep(input);
        return;
    }
    if (which == Dialog::OpenWith) {
        choose_app(false);
        return;
    }
    if (which == Dialog::PathEntry || which == Dialog::CopyTo || which == Dialog::MoveTo) {
        if (which == Dialog::PathEntry) {
            open_location(input);
            return;
        }
        auto target = argument(path(), input);
        work.destination = target;
        start();
        return;
    }
    if (which == Dialog::Search || which == Dialog::Filter) {
        filter_deadline = 0;
        if (input.used > 510) {
            dismiss();
            notice("Shorten the search.");
            return;
        }
        if (!filtering) save_view();
        filtering = false;
        pane().scope = search_scope;
        pane().recursive = which == Dialog::Search;
        pane().filter.assign(input);
        refresh();
        return;
    }
    if (which == Dialog::Label) {
        unsigned chars = 0;
        for (char c : input.view())
            if ((Byte(c) & 192) != 128) ++chars;
        if (!input.good || !valid_utf8(input) || input.used > 512 || chars > 128 ||
            edited_pin >= state.pinned) {
            notice("Invalid bookmark label.");
            return;
        }
        state.labels[edited_pin].assign(input);
        ++state.pins_changed;
        schedule();
        return;
    }
    if (which == Dialog::Pattern) {
        list().mark_matching(input);
        return;
    }
    if (which == Dialog::Acl) {
        work.member = input;
        start();
        return;
    }
    if (which == Dialog::Owner) {
        if (!owner_pair(input, work.parameter)) {
            notice("Enter numeric UID:GID.");
            return;
        }
    } else if (which == Dialog::Mode) {
        if (!parse(input, work.parameter, 8) || work.parameter > 0777) {
            notice("Enter an octal mode such as 640.");
            return;
        }
    } else {
        View name = input;
        if (which == Dialog::Sparse && !parse(field(name, ' '), work.parameter)) {
            notice("Invalid size.");
            return;
        }
        if (!leaf(name)) {
            notice("Enter one name without a slash.");
            return;
        }
        work.destination = join(path(), name);
    }
    start();
}
} // namespace files
