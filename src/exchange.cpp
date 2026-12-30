// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
namespace files {
using namespace os;
void Browser::publish(int format) {
    auto &c = exchange;
    c.plain.reset();
    c.paths.reset();
    c.gnome.reset();
    c.sending_files = format == 0;
    bool moving = clipboard.op == Op::Move;
    c.gnome.add(moving ? "cut" : "copy");
    if (format == 3)
        c.plain.add(body);
    else
        for (unsigned i = 0; i < clipboard.count; ++i) {
            auto path = clipboard.items[i].path.view();
            auto uri = file_uri(path);
            if (i) c.plain.ch('\n');
            c.plain.add(format == 2 || !valid_utf8(path) ? uri.view() : path);
            c.paths.add(uri).add("\r\n");
            c.gnome.ch('\n').add(uri);
        }
    if (format) clipboard.count = 0;
    if (c.plain.empty() || !c.paths.good || !c.gnome.good) {
        c.sending_files = false;
        c.plain.reset();
        notice(format ? "Clipboard text too long."
                      : "Large selection available inside this window only.");
        c.publish = false;
        c.owned = true;
        return;
    }
    c.publish = c.enabled;
    c.owned = true;
    if (format) {
        notice(c.enabled ? "Copied text to the desktop clipboard."
                         : "No desktop clipboard in terminal mode.");
        return;
    }
    Line m;
    m.number(clipboard.count).add(moving ? " ready to move" : " ready to copy");
    notice(m);
}
void Browser::transfer_prompt() {
    Line caption;
    caption
        .add(work.op == Op::Move      ? "Move "
             : work.op == Op::SymLink ? "Create a symbolic link for "
                                      : "Copy ")
        .number(work.count)
        .add(work.count == 1 ? " item?" : " items?");
    Text<32768> details("Destination\n");
    details.add(work.destination).add("\n\nFrom\n");
    for (unsigned i = 0; i < work.count; ++i) {
        if (details.used > 28000) {
            details.add("... more items\n");
            break;
        }
        details.add(printable_path(work.items[i].path)).ch('\n');
    }
    show(Dialog::Transfer, caption, details);
}
void Browser::receive() {
    if (!awaiting_paste) return;
    awaiting_paste = false;
    if (worker || dialog != Dialog::None || paste_target.view() != path()) return;
    auto list_text = exchange.received.view();
    auto reject = [&]() {
        work.count = 0;
        notice("Paste refused. Use a list of available local file URIs.");
    };
    work.bound = work.contents_only = false;
    work.op = Op::Copy;
    work.conflict = Conflict::Ask;
    work.confirmed.conflicts = 0;
    work.parameter = 0;
    work.count = 0;
    if (list_text.starts_with("cut\n") || list_text.starts_with("copy\n")) {
        if (field(list_text, '\n') == "cut") work.op = Op::Move;
    }
    while (!list_text.empty()) {
        auto uri = field(list_text, '\n');
        if (uri.ends_with('\r')) uri.remove_suffix(1);
        if (uri.empty() || uri.starts_with('#')) continue;
        if (!uri.starts_with("file://") || uri.find_first_of("?#\r") != View::npos ||
            work.count >= batch_limit)
            return reject();
        auto src = argument("/", uri, true);
        if (src.empty() || !work.items[work.count].capture(src)) return reject();
        ++work.count;
    }
    if (!work.count) return reject();
    work.destination = paste_target;
    transfer_prompt();
}
void Browser::pointer(Event event, int hit) {
    if (!down) return;
    bool release = (event.key & 65535) == Release;
    int origin = down;
    if (release) down = 0;
    if (event.x != from_x || event.y != from_y) dragging = true;
    if (origin >= pin_hit && origin < pin_hit + int(state.pinned)) {
        if (!release) return;
        unsigned from = unsigned(origin - pin_hit);
        if (hit == origin && !dragging)
            jump(state.bookmarks[from]);
        else if (hit >= pin_hit && hit < pin_hit + int(state.pinned)) {
            unsigned to = unsigned(hit - pin_hit);
            while (from < to) {
                state.swap_pins(from, from + 1);
                ++from;
            }
            while (from > to) {
                state.swap_pins(from, from - 1);
                --from;
            }
            schedule();
        }
        dragging = false;
        return;
    }
    if (band) {
        auto &l = list();
        l.clear();
        for (int row = max(0, min(from_y, event.y)); row <= min(screen.h - 1, max(from_y, event.y));
             ++row)
            for (int x = max(0, min(from_x, event.x)); x <= min(screen.w - 1, max(from_x, event.x));
                 ++x) {
                int item = screen.grid[row][x].hit - row_hit - int(tab().active) * side_stride;
                if (item >= 0 && unsigned(item) < l.size) l.item(unsigned(item)).marked = true;
            }
        if (release) {
            band = dragging = false;
            status.reset();
        }
        return;
    }
    if (!dragging) {
        if (!release || hit != origin) return;
        if (deferred) list().move(int(list().cursor), false);
        if (!(event.key & (control | shift)) &&
            (state.single_click || (last_hit == hit && now() - last_click < 400))) {
            last_click = 0;
            activate();
        } else {
            last_hit = hit;
            last_click = now();
        }
        return;
    }
    last_click = 0;
    bool moving = event.key & shift, linking = moving && (event.key & control);
    auto op = linking ? Op::SymLink : moving ? Op::Move : Op::Copy;
    Path target;
    Info archive{};
    if (hit >= crumb_hit) {
        unsigned id = unsigned(hit - crumb_hit);
        if (id / crumb_side <= unsigned(tab().split))
            target.assign(part(tab().panes[id / crumb_side].history.path(), 0, id % crumb_side));
    } else if (hit >= row_hit && hit != origin) {
        unsigned n = unsigned(hit - row_hit), side = n / side_stride;
        n %= side_stride;
        if (side <= unsigned(tab().split) && n < lists[side].size && folder(lists[side].item(n).id))
            target = lists[side].full(n);
        else if (!moving && side <= unsigned(tab().split) && n < lists[side].size &&
                 regular(lists[side].item(n).id) && lists[side].name(n).ends_with(".zip")) {
            archive = lists[side].item(n).id;
            target = lists[side].full(n);
            op = Op::Append;
        }
    } else if (hit >= pane_hit && hit <= pane_hit + int(tab().split))
        target.assign(tab().panes[hit - pane_hit].history.path());
    else if (hit >= tab_hit && hit < tab_hit + int(state.count))
        target.assign(state.tabs[hit - tab_hit].pane().history.path());
    else if (hit >= volume_hit && hit < volume_hit + int(volumes.count))
        target = volumes.rows[hit - volume_hit].root;
    else if (hit >= pin_hit && hit < pin_hit + int(state.pinned))
        target = state.bookmarks[hit - pin_hit];
    else if (hit >= place_hit && hit < place_hit + 6)
        target = special[hit - place_hit];
    if (!release) {
        Line message(linking ? "Link to " : moving ? "Move to " : "Copy to ");
        message.add(part(target, 0, 460));
        notice(target.empty() ? "Drop on a folder, tab or place. Shift moves. Ctrl+Shift links."
                              : message.view());
        return;
    }
    dragging = false;
    status.reset();
    if (worker || target.empty() || !gather(work, op)) return;
    if (linking && work.count != 1) {
        notice("Select one item to link.");
        return;
    }
    work.destination = linking ? join(target, base(work.items[0].path)) : target;
    if (work.destination.empty()) {
        notice("Destination is too long.");
        return;
    }
    if (op == Op::Append) {
        if (work.count != 1) {
            notice("Drop one file or folder into the ZIP at a time.");
            return;
        }
        work.bound = true;
        work.directory = archive;
        Text<32768> detail("Copy ");
        detail.add(printable_path(work.items[0].path))
            .add("\nInto ")
            .add(printable_path(target))
            .add("\nAn existing member with the same name stops the copy.");
        show(Dialog::Transfer, "Add to ZIP?", detail);
        return;
    }
    transfer_prompt();
}
} // namespace files
