// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
namespace files {
using namespace os;
void Browser::pin(View target, bool edit) {
    Path p(target);
    if (p.empty() || !p.good) return;
    if (!valid_remote(p)) {
        auto uri = volumes.uri(p);
        if (!uri.empty()) p = uri;
    }
    unsigned i = 0;
    while (i < state.pinned && state.bookmarks[i].view() != p.view()) ++i;
    if (i == state.pinned) {
        if (i >= 128) {
            notice("Bookmark list full.");
            return;
        }
        state.pinned_ids[i] = {};
        if (!valid_remote(p)) {
            auto &l = list();
            const Info *id = nullptr;
            if (!l.loading && !l.error && l.catalogue && l.location.view() == p.view())
                id = &l.catalogue->directory_id;
            else if (l.size && l.full(l.cursor).view() == p.view())
                id = &l.item(l.cursor).id;
            if (!id || !id->st_ino) {
                notice("Refresh before bookmarking an unavailable item.");
                return;
            }
            state.pinned_ids[i] = {id->st_dev, id->st_ino};
        }
        state.bookmarks[i] = p;
        state.labels[i].reset();
        ++state.pinned;
        ++state.pins_changed;
        notice("Bookmarked.");
    } else if (!edit) {
        for (unsigned j = i + 1; j < state.pinned; ++j) state.swap_pins(j - 1, j);
        --state.pinned;
        ++state.pins_changed;
        notice("Bookmark removed.");
    }
    if (edit) {
        edited_pin = i;
        prompt(Dialog::Label, "Bookmark label",
               state.labels[i].empty() ? base(p) : state.labels[i].view());
    }
    schedule();
}
namespace {
struct Resolved {
    Applications associations;
    Source image;
    Line title;
    Text<32768> body;
    Info id{};
    long error{};
};
} // namespace
void Browser::jump(View target, const Workspace::BookmarkIdentity *identity, bool in_tab,
                   bool in_window) {
    probe.cancel();
    if (valid_remote(target)) {
        if (in_window)
            request_window(target);
        else if (in_tab)
            new_tab(target);
        else
            open_location(target);
        return;
    }
    if (target.empty() || !target.starts_with('/') || target.size() >= 4096) {
        notice("Invalid location.");
        return;
    }
    if (!reap_readers() || !probe.result.allocate(sizeof(Resolved))) {
        notice("No reader available.");
        return;
    }
    probe.target.assign(target);
    probe.in_tab = in_tab;
    probe.in_window = in_window;
    probe.mode = Read::Location;
    auto &answer = *::new (probe.result.data) Resolved{};
    probe.begun = now();
    probe.pid = sys(__NR_fork);
    if (probe.pid < 0) {
        probe.cancel();
        notice("No reader available.");
        return;
    }
    if (!probe.pid) {
        answer.error = os::stat(probe.target, answer.id);
        if (!answer.error && identity && identity->inode &&
            (answer.id.st_dev != identity->device || answer.id.st_ino != identity->inode))
            answer.error = -ESTALE;
        quit(0);
    }
    notice("Checking location. Esc cancels.");
}
void Browser::look(Read mode) {
    auto &l = list();
    bool paste = mode == Read::Paste, acl = mode == Read::Access || mode == Read::Defaults;
    if (!paste && !l.size) return;
    probe.cancel();
    if (!reap_readers() || !probe.result.allocate(sizeof(Resolved))) {
        notice("No reader available.");
        return;
    }
    probe.mode = mode;
    auto &answer = *::new (probe.result.data) Resolved{};
    if (paste) {
        if (!probe.paste.allocate(sizeof(Request))) {
            probe.cancel();
            notice("Insufficient memory.");
            return;
        }
        probe.target = paste_target;
    } else if (acl) {
        probe.target = work.items[0].path;
        answer.id = work.items[0].id;
    } else {
        probe.target = l.full(l.cursor);
        answer.id = l.item(l.cursor).id;
    }
    probe.begun = now();
    probe.pid = sys(__NR_fork);
    if (probe.pid < 0) {
        probe.cancel();
        notice("No reader available.");
        return;
    }
    if (!probe.pid) {
        if (paste) {
            auto &job = *::new (probe.paste.data) Request{};
            if (!decode_clipboard(job)) answer.error = -EINVAL;
        } else if (acl) {
            auto f = os::open(probe.target);
            Info held{};
            if (!f || !inspect(f.n, held) || !stable(held, answer.id))
                answer.error = -ESTALE;
            else
                answer.error = acl_text(f.n, held, mode == Read::Defaults, answer.image.path);
        } else if (mode == Read::Link) {
            auto f = Fd(sys(__NR_openat, AT_FDCWD, probe.target.c(), O_PATH | O_CLOEXEC, 0));
            Line ref("/proc/self/fd/");
            ref.number(f.n);
            char target[4096];
            auto n = f ? sys(__NR_readlinkat, AT_FDCWD, ref.c(), target, sizeof target) : long(f.n);
            Info current_link{};
            if (n <= 0 || n >= long(sizeof target) || os::stat(probe.target, current_link) ||
                !stable(current_link, answer.id))
                answer.error = -ESTALE;
            else
                answer.image.path.assign(View(target, size_t(n)));
        } else if (mode == Read::Choose || mode == Read::Open) {
            answer.associations.discover({probe.target, answer.id});
            answer.error = answer.associations.error;
        } else {
            dialog = Dialog::None;
            display_item(mode == Read::Preview);
            if (dialog != Dialog::Preview)
                answer.error = -ESTALE;
            else {
                answer.title = title;
                answer.body = body;
                answer.image = preview_image;
            }
        }
        quit(0);
    }
    notice("Checking item. Esc cancels.");
}
void Browser::finish_jump() {
    if (!probe.pid) return;
    int status_code{};
    long done = sys(__NR_wait4, probe.pid, &status_code, 1, 0);
    if (!done || done == -EINTR) {
        if (now() - probe.begun > 15000) {
            probe.cancel();
            notice("Location timed out. Retry when available.");
        }
        return;
    }
    const auto answer = *reinterpret_cast<Resolved *>(probe.result.data);
    probe.pid = 0;
    probe.result.release();
    redraw = true;
    if (probe.mode == Read::Paste) {
        if (!worker && dialog == Dialog::None && probe.target.view() == path()) {
            if (done < 0 || status_code || answer.error)
                notice("Paste refused. Use a list of available local file URIs.");
            else {
                work = *reinterpret_cast<Request *>(probe.paste.data);
                transfer_prompt();
            }
        }
        probe.paste.release();
        return;
    }
    if (probe.mode != Read::Location) {
        status.reset();
        auto &l = list();
        bool acl = probe.mode == Read::Access || probe.mode == Read::Defaults;
        if (dialog != Dialog::None ||
            (!acl && (!l.size || l.full(l.cursor).view() != probe.target.view() ||
                      !stable(l.item(l.cursor).id, answer.id))))
            return;
        if (done < 0 || status_code || answer.error) {
            show(Dialog::Info, "Could not inspect this item",
                 describe(answer.error ? answer.error : -EIO));
            return;
        }
        if (acl) {
            if (!worker && work.count == 1 && work.items[0].path.view() == probe.target.view() &&
                acl_op(work.op))
                prompt(Dialog::Acl,
                       probe.mode == Read::Defaults ? "Default ACL    /    none removes inheritance"
                                                    : "Access ACL    /    u::rwx,g::r-x,o::---",
                       answer.image.path);
        } else if (probe.mode == Read::Link)
            jump(answer.image.path);
        else if (probe.mode == Read::Choose || probe.mode == Read::Open) {
            apps = answer.associations;
            offer_app(probe.mode == Read::Choose);
        } else {
            preview_image = answer.image;
            show(Dialog::Preview, answer.title, answer.body);
            if (probe.mode == Read::Preview && regular(answer.id)) {
                state.remember(probe.target);
                schedule();
            }
        }
        return;
    }
    if (done < 0 || status_code || answer.error) {
        notice(answer.error == -ESTALE
                   ? tr("This bookmark now points to another object. Its reference has been kept.")
                   : "This location is unavailable. Its reference has been kept.");
        return;
    }
    if (probe.in_tab || probe.in_window) {
        View target = probe.target;
        auto directory_name = folder(answer.id) ? target : parent(target);
        auto focus = folder(answer.id) ? View{} : base(target);
        if (probe.in_window) {
            request_window(directory_name);
            if (!target_window.empty()) target_focus.assign(focus);
        } else
            new_tab(directory_name, focus);
        return;
    }
    if (folder(answer.id))
        go(probe.target);
    else
        go(parent(probe.target), base(probe.target));
}
void Browser::open_location(View value) {
    if (value == "~" || value.starts_with("~/")) {
        auto expand = resolve(home(), value.size() == 1 ? View(".") : part(value, 2));
        if (value == "~/") expand = home();
        jump(expand);
        return;
    }
    if (value == "trash:///") {
        auto trash = trash_folder();
        if (private_dir(trash))
            go(trash);
        else
            notice("Trash unavailable.");
        return;
    }
    if (value.find("://") != View::npos && !value.starts_with("file://")) {
        auto target = volumes.local(value);
        if (target.empty()) {
            if (valid_remote(value))
                request_service("connect", value);
            else
                notice(tr(
                    "Choose an SMB, SFTP or secure WebDAV location without embedded credentials."));
        } else
            jump(target);
        return;
    }
    jump(argument(path(), value));
}
void Browser::tab_action(int k) {
    save_view();
    auto i = state.active;
    if (k == (ctrl('t') | shift) || k == (ctrl('d') | shift)) {
        if (state.count == state.limit) {
            notice("This window has reached 128 tabs.");
            return;
        }
        if (k == (ctrl('t') | shift) && !closed_count) {
            notice("No recently closed tabs.");
            return;
        }
        if (k == (ctrl('t') | shift)) {
            state.tabs[state.count] = closed[0];
            for (unsigned j = 1; j < closed_count; ++j) closed[j - 1] = closed[j];
            --closed_count;
        } else
            state.tabs[state.count] = tab();
        state.active = state.count++;
    } else {
        unsigned j =
            k == (ctrl(PgUp) | shift) ? (i + state.count - 1) % state.count : (i + 1) % state.count;
        Tab tmp = state.tabs[j];
        state.tabs[j] = state.tabs[i];
        state.tabs[i] = tmp;
        state.active = j;
    }
    refresh(true);
}
void Browser::crumbs(unsigned side, int left, int width) {
    auto path_text = tab().panes[side].history.path();
    auto role = side == tab().active ? Paint::Focus : Paint::Muted;
    int x = left;
    screen.bar(left, 4, width, role, ctrl('l'));
    screen.draw(x, 4, " / ", role, crumb_hit + int(side) * crumb_side + 1);
    x += 3;
    if (path_text == "/") return;
    int edge = left + width - 4;
    size_t from = 1;
    while (from < path_text.size() && int(path_text.size() - from) > edge - x - 4) {
        auto k = path_text.find('/', from);
        if (k == path_text.npos) break;
        from = k + 1;
    }
    if (from > 1) {
        screen.draw(x, 4, ".../", role, Back);
        x += 4;
    }
    while (from < path_text.size() && x + 3 <= edge) {
        size_t to = min(path_text.find('/', from), path_text.size());
        auto value = printable_path(part(path_text, from, to - from));
        int cells = 0;
        for (auto c : value.view())
            if ((Byte(c) & 192) != 128) ++cells;
        int field_width = min(edge - x, max(3, cells));
        int hit = crumb_hit + int(side) * crumb_side + int(to);
        screen.bar(x, 4, field_width, role, hit);
        screen.draw(x, 4, value, role, hit, field_width);
        x += field_width;
        if (to < path_text.size() && x < edge) screen.draw(x++, 4, "/", role, hit);
        from = to + 1;
    }
    screen.draw(left + width - 3, 4, "...", role, ctrl('l'));
}
} // namespace files
namespace files {
void Browser::open_file(bool choose) {
    auto &l = list();
    if (!l.size || !os::regular(l.item(l.cursor).id)) {
        notice("Choose a regular file.");
        return;
    }
    look(choose ? Read::Choose : Read::Open);
}
void Browser::offer_app(bool choose) {
    menu_pos = 0;
    auto &policy = apps.policy;
    if (policy.program || policy.origin || policy.unknown) {
        auto volume = volumes.containing(apps.file.path);
        policy.can_run &= volume && !volume->remote && !volume->removable && !volumes.clipped;
        Text<32768> message;
        message.add(printable_path(apps.file.path)).add("\n").add(policy.type).add("\n\n");
        if (policy.origin)
            message.add(tr("Origin or quarantine marker present. Automatic opening disabled.\n"));
        if (policy.mismatch)
            message.add(tr("The content and filename indicate different types.\n"));
        message.add(tr("Enter or V   View without running\n"));
        if (policy.can_run)
            message.add(tr("R            Run this file as your account\n"));
        else
            message.add(tr("Execution is unavailable for this item.\n"));
        message.add(tr("Esc          Cancel"));
        show(Dialog::Program, "View or run", message);
        return;
    }
    if (!choose && apps.has_default && policy.automatic()) {
        choose_app(false);
        return;
    }
    if (!choose || !apps.count) {
        inspect_item(true);
        if (choose) title.assign(tr("No associated program   /   Preview"));
        return;
    }
    dialog = Dialog::OpenWith;
    title.assign(tr("Open with    /    Ctrl+Enter sets the default"));
    body.reset();
    scroll = 0;
    for (unsigned i = 0; i < apps.count; ++i) {
        body.add(printable_path(apps.names[i]));
        if (apps.names[i].view() != apps.choices[i].view())
            body.add("  (").add(apps.choices[i]).ch(')');
        body.ch('\n');
    }
}
void Browser::choose_app(bool make_default) {
    dialog = Dialog::None;
    if (auto rc = apps.launch(menu_pos, make_default)) {
        show(Dialog::Info, "Could not open the file", describe(rc));
        return;
    }
    state.remember(apps.file.path);
    schedule();
}
} // namespace files
namespace files {
void Browser::clear_trash() {
    if (worker) return;
    if (auto rc = trash_selection.collect()) {
        trash_selection.reset();
        notice(describe(rc));
        return;
    }
    if (!trash_selection.count) {
        trash_selection.reset();
        notice("Trash is empty.");
        return;
    }
    work.op = Op::Delete;
    work.count = 0;
    work.destination.reset();
    Text<32768> details(tr("Permanently remove "));
    details.number(trash_selection.count)
        .add(tr(" entries and all their contents? This cannot be undone.\n\n"));
    for (unsigned i = 0; i < trash_selection.count && details.used < 30000; ++i)
        details.add(printable_path(trash_selection.items()[i].name)).ch('\n');
    show(Dialog::Erase, "Empty Trash permanently?", details);
}
} // namespace files
