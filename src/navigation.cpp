// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
namespace files {
using namespace os;
void Browser::pin(View target, bool edit) {
    Path p(target);
    if (p.empty()) return;
    unsigned i = 0;
    while (i < state.pinned && state.bookmarks[i].view() != p.view()) ++i;
    if (i == state.pinned) {
        if (i >= 32) {
            notice("Bookmark list full.");
            return;
        }
        state.bookmarks[i] = p;
        state.labels[i].reset();
        ++state.pinned;
        notice("Bookmarked.");
    } else if (!edit) {
        for (unsigned j = i + 1; j < state.pinned; ++j) state.swap_pins(j - 1, j);
        --state.pinned;
        notice("Bookmark removed.");
    }
    if (edit) {
        edited_pin = i;
        prompt(Dialog::Label, "Bookmark label",
               state.labels[i].empty() ? base(p) : state.labels[i].view());
    }
    schedule();
}
void Browser::jump(View target) {
    Info f{};
    if (os::stat(target, f)) {
        notice("This location is unavailable. Its reference has been kept.");
        return;
    }
    if (folder(f))
        go(target);
    else
        go(parent(target), base(target));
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
                notice(
                    "Choose an SMB, SFTP or secure WebDAV location without embedded credentials.");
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
            notice("This window has reached 16 tabs.");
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
    int x = left + 2;
    screen.bar(left, 4, width, role, ctrl('l'));
    screen.draw(x++, 4, "/", role, crumb_hit + int(side) * crumb_side + 1);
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
    while (from < path_text.size() && x < edge) {
        size_t to = min(path_text.find('/', from), path_text.size());
        auto value = part(path_text, from, to - from);
        screen.draw(x, 4, value, role, crumb_hit + int(side) * crumb_side + int(to), edge - x);
        x += int(value.size());
        if (to < path_text.size() && x < edge) screen.draw(x++, 4, "/", role);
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
    Source target{l.full(l.cursor), l.item(l.cursor).id};
    apps.discover(target);
    menu_pos = 0;
    if (!choose && apps.has_default) {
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
    for (unsigned i = 0; i < apps.count; ++i) body.add(part(apps.choices[i], 0, 38)).ch('\n');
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
    Text<32768> details("Permanently remove ");
    details.number(trash_selection.count)
        .add(" entries and all their contents? This cannot be undone.\n\n");
    for (unsigned i = 0; i < trash_selection.count && details.used < 30000; ++i)
        details.add(printable_path(trash_selection.items()[i].name)).ch('\n');
    show(Dialog::Erase, "Empty Trash permanently?", details);
}
} // namespace files
