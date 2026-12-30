// SPDX-License-Identifier: GPL-3.0-or-later
#include "access.hpp"
namespace files {
using namespace os;
View role_name(Role role) {
    switch (role) {
    case Role::App:
        return "application";
    case Role::Frame:
        return "frame";
    case Role::Label:
        return "label";
    case Role::List:
        return "list";
    case Role::Item:
        return "list item";
    case Role::Menu:
        return "menu item";
    case Role::Tab:
        return "page tab";
    case Role::Dialog:
        return "dialog";
    case Role::Entry:
        return "entry";
    case Role::Password:
        return "password text";
    case Role::Button:
        return "button";
    case Role::Status:
        return "status bar";
    }
    return {};
}
U32 Accessible::states() const {
    U32 s = (1u << 25) | (1u << 30); // showing, visible
    if (!disabled) s |= (1u << 8) | (1u << 24);
    if (active) s |= 1u << 1;
    if (busy) s |= 1u << 3;
    if (focused) s |= 1u << 12;
    if (selected) s |= 1u << 23;
    if (role == Role::Tab || role == Role::Item || role == Role::Menu) s |= 1u << 22;
    if (role == Role::List) s |= 1u << 18;
    if (role == Role::Dialog) s |= 1u << 16;
    if (role == Role::Entry || role == Role::Password) s |= (1u << 7) | (1u << 26);
    if (hit || focused || role == Role::Entry || role == Role::Password) s |= 1u << 11;
    return s;
}
Accessible &Tree::add(Role role, int parent, View label, int hit) {
    auto &node = nodes[count < max_nodes ? count++ : max_nodes - 1];
    node = {};
    node.role = role;
    node.parent = parent;
    node.hit = hit;
    size_t n = min(label.size(), sizeof node.name.data - 1);
    while (n && n < label.size() && (Byte(label[n]) & 192) == 128) --n;
    node.name.assign(part(label, 0, n));
    return node;
}
namespace {
Line text_at(const Surface &s, int y, int start, int end) {
    Line label;
    while (start < end && s.grid[y][start].ch == ' ') ++start;
    while (end > start && s.grid[y][end - 1].ch == ' ') --end;
    for (int x = start; x < end; ++x) {
        char data[4];
        size_t bytes{};
        if (infiltratr_utf8_encode_codepoint(s.grid[y][x].ch, data, 4, &bytes) &&
            label.used + bytes < 510)
            label.add(View(data, bytes));
    }
    return label;
}
void describe_node(Text<4096> &line, const Accessible &node) {
    line.add(tr(role_name(node.role))).add("  ").add(node.name);
    if (node.focused) line.add(tr(", focused"));
    if (node.selected) line.add(tr(", selected"));
    if (node.busy) line.add(tr(", busy"));
    if (node.disabled) line.add(tr(", unavailable"));
    if (!node.detail.empty()) line.add(", ").add(node.detail);
    line.ch('\n');
}
} // namespace
void EntryText::set(unsigned id, View input, size_t position, size_t mark) {
    if (!valid_utf8(input) || !value.assign(input).good) return;
    node = id;
    // AT-SPI indexes characters, while the editor stores byte positions.
    count = caret = anchor = 0;
    for (unsigned i = 0; i < input.size(); ++i) {
        if ((Byte(input[i]) & 192) == 128) continue;
        offsets[count++] = U16(i);
        caret += i < position;
        anchor += i < mark;
    }
    offsets[count] = U16(input.size());
}
U32 EntryText::character(unsigned index) const {
    if (index >= count) return 0;
    auto bytes = slice(index, index + 1);
    if (bytes.size() == 1) return Byte(bytes[0]);
    U32 cp = Byte(bytes[0]) & ((1u << (7 - bytes.size())) - 1);
    for (size_t i = 1; i < bytes.size(); ++i) cp = cp * 64 + (Byte(bytes[i]) & 63);
    return cp;
}
void Tree::read(Browser &app) {
    entry_text = {};
    count = 0;
    focus = 1;
    auto &s = app.screen;
    add(Role::App, -1, "Files");
    add(Role::Frame, 0, printable_path(app.path())).active = s.active;
    bool modal = app.dialog != Dialog::None;
    if (!modal) {
        for (unsigned side = 0; side <= unsigned(app.tab().split); ++side) {
            auto &list = app.lists[side];
            int group = int(count);
            auto &heading = add(Role::List, 1, printable_path(list.location));
            heading.busy = list.loading;
            heading.detail.number(list.size).add(tr(list.size == 1 ? " item" : " items"));
            bool active = app.tab().active == side;
            if (active && !list.size) {
                heading.focused = true;
                focus = unsigned(group);
            }
            // Export a window around the live focus. Scrolling repopulates it
            // independently of the size of the directory.
            auto first = list.cursor > 100 ? list.cursor - 100 : 0;
            auto end = min(first + 220, list.size);
            bool marked = list.marked() != 0;
            for (unsigned i = first; i < end; ++i) {
                auto &file = list.item(i);
                auto &row = add(Role::Item, group, printable_path(list.name(i)),
                                row_hit + side_stride * int(side) + int(i));
                if (active && i == list.cursor) {
                    row.focused = true;
                    focus = count - 1;
                }
                row.selected = file.marked || (!marked && row.focused);
                row.detail.add(tr(folder(file.id) ? "Folder"
                                  : link(file.id) ? (file.broken ? "Broken link" : "Link")
                                                  : "File"));
                if (regular(file.id)) row.detail.add(", ").add(summary(file.id.st_size));
                row.detail.add(", ").number(i + 1).add(tr(" of ")).number(list.size);
            }
        }
    } else {
        auto &dialog = add(Role::Dialog, 1, printable_path(app.title));
        focus = count - 1;
        dialog.focused = true;
        bool edit = app.dialog <= Dialog::Soft || app.dialog == Dialog::CopyTo ||
                    app.dialog == Dialog::MoveTo ||
                    (app.dialog >= Dialog::Label && app.dialog != Dialog::BatchConfirm &&
                     app.dialog != Dialog::OpenWith && app.dialog != Dialog::FormatChoices);
        if (edit) {
            bool hidden = app.dialog == Dialog::Password;
            auto &entry = add(hidden ? Role::Password : Role::Entry, 2, printable_path(app.title));
            if (!hidden && app.dialog != Dialog::PathEntry) {
                entry_text.set(count - 1, app.input, app.caret, app.anchor);
                auto escaped = printable_path(app.input);
                auto length = min(size_t(490), escaped.used);
                while (length && length < escaped.used && (Byte(escaped.data[length]) & 192) == 128)
                    --length;
                entry.detail.add(part(escaped.view(), 0, length));
            }
            entry.focused = true;
            dialog.focused = false;
            focus = count - 1;
        } else if (!app.body.empty() && app.dialog != Dialog::Menu &&
                   app.dialog != Dialog::OpenWith && app.dialog != Dialog::FormatChoices &&
                   app.dialog != Dialog::Bookmark) {
            auto body = app.body.view();
            for (int j = 0; j < app.scroll && !body.empty(); ++j) field(body, '\n');
            while (!body.empty() && count < 40) {
                auto value = field(body, '\n');
                if (!value.empty()) add(Role::Label, 2, printable_path(value));
            }
        }
    }
    for (int y = 0; y < s.h && count < max_nodes - 2; ++y) {
        for (int x = 0; x < s.w && count < max_nodes - 2;) {
            auto cell = s.grid[y][x];
            int start = x++;
            while (x < s.w && s.grid[y][x].hit == cell.hit) ++x;
            int hit = cell.hit;
            if (!hit || (hit >= row_hit && hit < crumb_hit) ||
                (hit >= pane_hit && hit <= pane_hit + 1))
                continue;
            bool choice = hit >= menu_hit && hit < menu_hit + 96;
            if (modal && !(choice || hit == Esc || hit == Enter)) continue;
            auto name = text_at(s, y, start, x);
            if (name.empty()) continue;
            if (hit == ctrl('t')) name.assign(tr("New tab"));
            if (hit == Esc) name.assign(tr("Cancel"));
            if (hit == Enter) name.assign(tr("Apply"));
            bool tab = hit >= tab_hit && hit < tab_hit + int(app.state.count);
            auto &n = add(choice ? Role::Menu
                          : tab  ? Role::Tab
                                 : Role::Button,
                          modal ? 2 : 1, name, hit);
            n.selected = cell.paint == Paint::Selected || cell.paint == Paint::Mark;
            auto &history = app.pane().history;
            if (hit == meta(Left)) n.disabled = history.pos == 0;
            if (hit == meta(Right)) n.disabled = history.pos + 1 >= history.length;
            if (hit == Back) n.disabled = app.path() == "/";
            if (hit == ctrl('t')) n.disabled = app.state.count == Workspace::limit;
            if (hit == F9) n.selected = app.tab().split;
            if (hit == ctrl('1')) n.selected = app.pane().mode == ViewMode::Details;
            if (hit == ctrl('2')) n.selected = app.pane().mode == ViewMode::Icons;
            if (hit == ctrl('3')) n.selected = app.pane().mode == ViewMode::Compact;
            if (hit == meta('p')) n.name.assign(tr("Close preview"));
            if (tab)
                n.detail.assign(
                    part(printable_path(app.state.tabs[hit - tab_hit].pane().history.path()).view(),
                         0, 495));
            if ((choice && n.selected) || (!modal && hit == app.key_focus)) {
                nodes[focus].focused = false;
                focus = count - 1;
                n.focused = true;
            }
        }
    }
    message = count;
    auto &status = add(Role::Status, 1, "");
    if (app.worker) {
        status.busy = true;
        if (!app.platform_action.empty())
            status.name.add(tr("Desktop request ")).add(tr(app.platform_action));
        else {
            auto &job = *app.channel;
            status.name.add(tr(app.inspecting ? View("Inspecting") : verbs[unsigned(app.work.op)]))
                .add(", ");
            if (__atomic_load_n(&job.scheduled, __ATOMIC_ACQUIRE))
                status.name.add(tr("waiting for storage, "));
            if (__atomic_load_n(&job.paused, __ATOMIC_ACQUIRE)) status.name.add(tr("paused, "));
            if (__atomic_load_n(&job.flushing, __ATOMIC_ACQUIRE)) status.name.add(tr("flushing, "));
            status.name.number(__atomic_load_n(&job.completed, __ATOMIC_ACQUIRE))
                .add(tr(" of "))
                .number(app.work.count)
                .add(", ")
                .add(progress_report(job));
        }
    } else if (!app.status.empty())
        status.name.assign(part(printable_path(app.status).view(), 0, 1000));
    else if (app.list().error)
        status.name.add(tr(describe(app.list().error)));
    else if (app.list().loading)
        status.name.add(tr("Reading folder"));
    else
        status.name.number(app.list().size).add(tr(app.list().size == 1 ? " item" : " items"));
}
void Tree::dump() const {
    for (unsigned i = 0; i < count; ++i) {
        Text<4096> line;
        describe_node(line, nodes[i]);
        print(line);
    }
}
void Access::announce(Browser &app) {
    auto &tree = pub->tree;
    Text<4096> line;
    if (app.dialog == Dialog::None) line.add(tree.nodes[1].name).ch('\n');
    describe_node(line, tree.nodes[tree.focus]);
    if (app.dialog != Dialog::None)
        for (unsigned i = 3; i < tree.count && line.used < 2300; i++)
            if (tree.nodes[i].role == Role::Label)
                line.add(part(tree.nodes[i].name, 0, 320)).ch('\n');
    line.add(tree.nodes[tree.message].name).ch('\n');
    if (line.view() == last.view() || (app.worker && last_spoken && now() - last_spoken < 1000))
        return;
    last = line;
    last_spoken = now();
    print(line);
}
void Access::publish(Browser &app) {
    if (!attempted) {
        attempted = true;
        if (!spoken && (env("NO_AT_BRIDGE") == "1" ||
                        (env("DBUS_SESSION_BUS_ADDRESS").empty() &&
                         env("AT_SPI_BUS_ADDRESS").empty() && env("XDG_RUNTIME_DIR").empty())))
            return;
        if (!shared.allocate(sizeof(Publication))) return;
        pub = ::new (shared.data) Publication{};
    }
    if (!pub) return;
    if (child > 0 && sys(__NR_wait4, child, nullptr, 1, 0) == child) {
        child = -1;
        return;
    }
    if (child < 0) return;
    __atomic_add_fetch(&pub->sequence, 1, __ATOMIC_SEQ_CST);
    pub->tree.read(app);
    __atomic_add_fetch(&pub->sequence, 1, __ATOMIC_RELEASE);
    if (spoken) {
        announce(app);
        return;
    }
    if (!child) {
        auto parent = sys(__NR_getpid);
        child = sys(__NR_fork);
        if (!child) {
            sys(__NR_prctl, 1, 15, 0, 0, 0);
            sys(__NR_close_range, 3u, ~0u, 0);
            if (parent == sys(__NR_getppid)) serve(parent);
            quit(0);
        }
    }
}
Access::~Access() {
    if (child > 0) {
        sys(__NR_kill, child, 15);
        sys(__NR_wait4, child, nullptr, 0, 0);
    }
}
} // namespace files
