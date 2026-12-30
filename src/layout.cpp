// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include <infiltratr/core.h>
namespace files {
using P = Paint;
Line summary(U64 bytes) {
    constexpr const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    constexpr InfiltratrScaleOptions rules = INFILTRATR_SCALE_OPTIONS_INIT;
    char display[64]{};
    return Line(
        infiltratr_format_scaled_quantity(bytes, units, 7, "", &rules, display, sizeof display)
            ? View(display)
            : tr("Unavailable"));
}
namespace {
View type_name(const os::Info &f, View name) {
    if (os::folder(f)) return "Folder";
    if (os::link(f)) return "Link";
    if (!os::regular(f)) return "Special";
    if (name.ends_with(".zip")) return "ZIP";
    if (name.ends_with(".pdf")) return "PDF";
    if (image_name(name)) return "Image";
    if (name.ends_with(".cpp") || name.ends_with(".hpp") || name.ends_with(".c")) return "Source";
    if (name.ends_with(".txt") || name.ends_with(".md")) return "Text";
    return "File";
}
} // namespace
void Browser::draw_list(unsigned side, int left, int width) {
    auto &l = lists[side];
    auto &p = tab().panes[side];
    auto &s = screen;
    bool active = side == tab().active;
    auto style = active ? P::Focus : P::Muted;
    for (int y = 6; y < s.h - 2; ++y) s.bar(left, y, width, P::Body, pane_hit + int(side));
    s.bar(left, 4, width, style, pane_hit + int(side));
    crumbs(side, left, width);
    if (!p.filter.empty() || p.recursive) {
        s.bar(left, 5, width, P::Hint);
        Line text(tr(p.recursive ? "Search   " : "Filter   "));
        text.add(p.filter);
        s.draw(left + 2, 5, text, P::Accent, Esc, width - 5);
    } else {
        s.bar(left, 5, width, P::Hint);
        s.draw(left + 2, 5, tr("Name"), P::Hint, ctrl('4'));
        if (p.mode == ViewMode::Details) fields(left, 5, width, nullptr, {}, P::Hint, 0);
    }
    // Reserve a provisional row until the final name is accepted. Cancelling
    // this editor never leaves an empty placeholder on the filesystem.
    bool draft = active && width >= 18 &&
                 (dialog == Dialog::Folder || dialog == Dialog::Empty ||
                  (dialog == Dialog::Rename && work.op == Op::Template));
    if (draft) {
        s.draw(left + 1, 6, dialog == Dialog::Folder ? "/ " : "+ ", P::Focus);
        paint_field(left + 4, 6, width - 5);
        inline_editor = true;
    }
    if (!l.size) {
        if (draft) return;
        View msg = l.loading          ? tr("Reading folder...")
                   : l.error          ? tr(describe(l.error))
                   : p.filter.empty() ? tr("This folder is empty")
                                      : tr("No matches");
        s.draw(left + 3, 8, msg, l.error ? P::Warning : P::Muted, pane_hit + int(side), width - 5);
        return;
    }
    bool gallery = p.mode == ViewMode::Gallery;
    bool tiles = p.mode == ViewMode::Icons || gallery;
    int scale = int(state.thumbnail) - 1;
    int cols = p.mode == ViewMode::Details ? 1
                                           : max(1, width / (gallery ? 38 + scale * 10
                                                             : tiles ? 22 + scale * 6
                                                                     : 32));
    int lines = tiles ? min(s.h - 8 - int(draft),
                            (gallery ? 8 + scale * 3 : 3 + scale) + int(state.density))
                      : int(state.density);
    int rows = max(1, (s.h - 9 - int(draft)) / lines);
    if (active) {
        page = rows * cols;
        columns = cols;
    }
    int row = int(l.cursor) / cols;
    int top = int(l.first) / cols;
    if (row < top)
        top = row;
    else if (row >= top + rows)
        top = row - rows + 1;
    l.first = unsigned(top * cols);
    for (int j = 0; j < rows * cols; j++) {
        unsigned i = l.first + unsigned(j);
        if (i >= l.size) break;
        int x = left + (j % cols) * (width / cols), y = 6 + int(draft) + (j / cols) * lines,
            w = width / cols;
        auto &e = l.item(i);
        auto &f = e.id;
        View name = l.name(i);
        bool selected = l.cursor == i;
        P paint = e.marked ? P::Mark : selected ? (active ? P::Selected : P::Field) : P::Body;
        int hit = row_hit + int(side) * side_stride + int(i);
        for (int k = 0; k < lines; k++) s.bar(x, y + k, w, paint, hit);
        auto kind = e.broken ? View("Broken") : e.mount ? View("Mount") : type_name(f, name);
        if ((e.broken || name.starts_with('.') || e.mount ||
             (!os::regular(f) && !os::folder(f) && !os::link(f))) &&
            !selected && !e.marked)
            paint = e.broken ? P::Warning : e.mount ? P::Accent : P::Muted;
        if (!state.options.extensions && !os::folder(f)) {
            auto dot = name.rfind('.');
            if (dot != name.npos && dot > name.rfind('/') + 1) name = part(name, 0, dot);
        }
        auto safe_name = printable_path(name);
        name = safe_name.view();
        bool rename = active && dialog == Dialog::Rename && work.op == Op::Rename &&
                      work.count == 1 && os::same(f, work.items[0].id) &&
                      l.full(i).view() == work.items[0].path.view();
        if (tiles) {
            s.draw(x + 2, y + 1,
                   os::folder(f) ? tr("[ Folder ]")
                   : os::link(f) ? tr("[ Link ]")
                                 : tr(kind),
                   selected || e.marked ? paint : P::Accent, hit, w - 4);
            if (rename && w >= 14) {
                paint_field(x + 1, y + lines - 2, w - 2);
                inline_editor = true;
            } else
                s.draw(x + 2, y + lines - 2, name, paint, hit, w - 4);
            if (dialog == Dialog::None && os::regular(f) && s.graphical) {
                auto entry = l.full(i);
                if (image_allowed(entry)) {
                    if (auto r = images.lookup({entry, f})) {
                        s.bar(x + 1, y + 1, w - 2, paint, hit);
                        s.picture(x + 2, y, w - 4, lines - 2, r);
                    }
                }
            }
        } else {
            s.draw(x + 1, y,
                   e.marked                                              ? "+ "
                   : selected && active                                  ? "> "
                   : e.mount                                             ? "# "
                   : base(name).starts_with('.')                         ? ". "
                   : (!os::folder(f) && !os::regular(f) && !os::link(f)) ? "* "
                   : os::folder(f)                                       ? "/ "
                   : e.broken                                            ? "! "
                   : os::link(f)                                         ? "@ "
                                                                         : "  ",
                   paint, hit);
            auto dim = (selected || e.marked) ? paint : P::Muted;
            int visible_width =
                p.mode == ViewMode::Details ? fields(x, y, w, &e, kind, dim, hit) : w;
            if (rename && w >= 18) {
                paint_field(x + 4, y, w - 5);
                inline_editor = true;
            } else
                s.draw(x + 4, y, name, paint, hit, visible_width - 5);
        }
    }
}
void Browser::draw_dialog() {
    auto &s = screen;
    int w = min(104, s.w - 6), x = (s.w - w) / 2;
    bool choices = dialog == Dialog::Menu || dialog == Dialog::Bookmark ||
                   dialog == Dialog::OpenWith || dialog == Dialog::FormatChoices;
    bool edit = dialog >= Dialog::PathEntry && dialog <= Dialog::Soft;
    edit |= dialog == Dialog::CopyTo || dialog == Dialog::MoveTo ||
            (dialog >= Dialog::Label && !choices && dialog != Dialog::BatchConfirm);
    bool confirm = dialog == Dialog::Erase || dialog == Dialog::Trash || dialog == Dialog::Transfer;
    int h = edit ? 7
                 : min(s.h - 4, confirm ? 12
                                : (dialog == Dialog::Menu || dialog == Dialog::Bookmark ||
                                   dialog == Dialog::FormatChoices)
                                    ? int(action_count) + 5
                                    : 32);
    int y = (dialog == Dialog::Filter || dialog == Dialog::Search) ? 0 : (s.h - h) / 2;
    for (int i = 0; i < h; i++) s.bar(x, y + i, w, i ? P::Panel : P::Bar);
    s.draw(x + 2, y, title, P::Bar, 0, w - 9);
    s.draw(x + w - 5, y, "[x]", P::Bar, Esc);
    if (dialog == Dialog::Preview && !preview_image.path.empty()) {
        auto r = images.lookup(preview_image);
        if (r)
            s.picture(x + 2, y + 1, w - 4, h - 2, r);
        else
            s.draw(x + 3, y + 2,
                   images.pid ? "Preparing image..." : tr("Unsupported, changed or damaged image."),
                   P::Panel);
    } else if (dialog == Dialog::Password) {
        s.draw(x + 3, y + 3, password.used ? tr("[ Password entered ]") : tr("[ Hidden input ]"),
               P::Heading);
    } else if (edit) {
        paint_field(x + 2, y + 3, w - 4);
    } else {
        auto content = body.view();
        if (choices) scroll = max(0, int(menu_pos) - (h - 5));
        int row = 0;
        while (!content.empty()) {
            View v = field(content, '\n');
            do {
                if (row >= scroll && row < scroll + h - 4) {
                    int col = y + 2 + row - scroll;
                    int hit = choices ? menu_hit + row : 0;
                    auto style = hit && int(menu_pos) == row ? P::Selected : P::Panel;
                    s.bar(x + 1, col, w - 2, style, hit);
                    s.draw(x + 3, col, v, style, hit, w - 6);
                }
                ++row;
                v = choices ? View{} : part(v, size_t(w - 6));
            } while (!v.empty());
        }
        if (scroll >= row && row) {
            scroll = max(0, row - 2);
            redraw = true;
        }
    }
    s.draw(x + 2, y + h - 1, tr("Esc  Close"), P::Hint, Esc);
    if (edit || confirm || choices || dialog == Dialog::BatchConfirm)
        s.draw(x + w - 21, y + h - 1, confirm ? tr(" Enter  Confirm ") : tr(" Enter  Apply "),
               confirm ? P::Warning : P::Bar, Enter);
}
void Browser::paint() {
    redraw = false;
    last_paint = os::now();
    auto &s = screen;
    s.used = 0;
    inline_editor = field_visible = false;
    ++images.frame;
    s.theme = infiltratr_theme_resolve(InfiltratrThemeMode(state.appearance), system_policy.dark);
    for (int i = 0; i < s.h; i++) s.bar(0, i, s.w, P::Body);
    if (s.w < 36 || s.h < 13) {
        s.draw(1, 1, tr("Enlarge the window to use Files"), P::Warning);
        return;
    }
    s.bar(0, 0, s.w, P::Panel);
    if (s.native_wayland) {
        s.draw(s.w - 8, 0, "  []", P::Panel);
        s.draw(s.w - 3, 0, " X ", P::Warning);
    }
    s.bar(0, 1, s.w, P::Panel);
    s.bar(0, 2, s.w, P::Panel);
    if (s.w < 60) {
        s.draw(1, 1, " < ", P::Panel, meta(Left));
        s.draw(5, 1, " > ", P::Panel, meta(Right));
        s.draw(9, 1, " ^ ", P::Panel, Back);
    } else {
        s.draw(2, 1, tr("FILES"), P::Heading);
        s.draw(11, 1, tr("< Back"), P::Panel, meta(Left));
        s.draw(20, 1, tr("Forward >"), P::Panel, meta(Right));
        s.draw(32, 1, tr("Up"), P::Panel, Back);
    }
    if (s.w >= 80) {
        s.draw(s.w - 43, 1, tr("+ Folder"), P::Panel, F7);
        s.draw(s.w - 31, 1, tr("Find"), P::Panel, F4);
    }
    s.draw(s.w - 21, 1, tab().split ? tr("Join") : tr("Split"), P::Panel, F9);
    s.draw(s.w - 12, 1, tr(" Actions "), P::Bar, F12);
    {
        int tabwidth = max(10, min(27, (s.w - 7) / int(state.count)));
        int x = 1;
        unsigned first = state.active >= unsigned((s.w - 7) / tabwidth)
                             ? state.active - unsigned((s.w - 7) / tabwidth) + 1
                             : 0;
        for (unsigned i = first; i < state.count && x + tabwidth <= s.w - 4; i++) {
            auto u = state.tabs[i].pane().history.path();
            auto style = i == state.active ? P::Selected : P::Panel;
            s.bar(x, 3, tabwidth - 1, style, tab_hit + int(i));
            s.draw(x + 2, 3, u == "/" ? tr("Computer") : printable_path(base(u)).view(), style,
                   tab_hit + int(i), tabwidth - 4);
            x += tabwidth;
        }
        s.draw(s.w - 4, 3, " + ", P::Panel, ctrl('t'));
    }
    int margin = state.sidebar && s.w >= 85 ? min(int(state.width), s.w / 3) : 0;
    if (margin) {
        for (int i = 4; i < s.h - 2; i++) s.bar(0, i, margin, P::Panel);
        s.draw(2, 4, tr("PLACES"), P::Hint);
        int row = 5 - side_scroll;
        auto heading_row = [&](View caption) {
            ++row;
            if (row >= 5 && row < s.h - 4) s.draw(2, row, caption, P::Hint);
            ++row;
        };
        auto place = [&](View label, View target, int hit) {
            if (row < 5 || row >= s.h - 4) {
                ++row;
                return;
            }
            auto style = path() == target ? P::Selected : P::Panel;
            s.bar(1, row, margin - 2, style, hit);
            s.draw(3, row, printable_path(label), style, hit, margin - 5);
            row++;
        };
        for (int i = 0; i < 7; i++)
            if (visible[i]) place(tr(places[i]), special[i], place_hit + i);
        bool heading = false;
        for (unsigned i = 0; i < volumes.count; i++) {
            auto &v = volumes.rows[i];
            if (v.root.view() == "/" || v.root.view() == special[5].view()) continue;
            if (!heading) {
                heading_row(tr("MOUNTED"));
                heading = true;
            }
            Line label;
            if (v.read_only) label.add("RO ");
            if (v.remote)
                label.add(tr("Net "));
            else if (v.removable)
                label.add(tr("Rem "));
            label.add(v.label);
            place(label, v.root, volume_hit + int(i));
        }
        if (state.pinned) {
            heading_row(tr("BOOKMARKS"));
            for (unsigned i = 0; i < state.pinned; i++)
                place(!state.labels[i].empty()           ? state.labels[i].view()
                      : state.bookmarks[i].view() == "/" ? tr("Computer")
                                                         : base(state.bookmarks[i]),
                      state.bookmarks[i], pin_hit + int(i));
        }
        if (state.recents) {
            heading_row(tr("RECENT"));
            for (unsigned i = 0; i < state.recents; i++)
                place(state.recent[i].view() == "/" ? tr("Computer") : base(state.recent[i]),
                      state.recent[i], recent_hit + int(i));
        }
        side_end = max(0, row + side_scroll - (s.h - 4));
        if (side_scroll > side_end) {
            side_scroll = side_end;
            redraw = true;
        }
        if (side_scroll) s.draw(margin - 4, 4, " ^ ", P::Hint, WheelUp);
        if (side_scroll < side_end) s.draw(margin - 4, s.h - 4, " v ", P::Hint, WheelDown);
    }
    int right = s.w;
    // Paint the selected preview first so a gallery of visible thumbnails
    // cannot keep the current item waiting. Metadata comes from enumeration.
    if (state.preview_pane && s.h >= 18 && s.w - margin >= (tab().split ? 110 : 75)) {
        int width = min(48, (s.w - margin) / (tab().split ? 4 : 3));
        right -= width;
        int left = right + 2;
        for (int i = 4; i < s.h - 2; ++i) s.bar(right, i, width, P::Panel);
        s.draw(left, 4, tr("PREVIEW"), P::Hint);
        s.draw(s.w - 5, 4, "[x]", P::Bar, meta('p'));
        auto &selection = list();
        if (selection.size) {
            auto n = selection.cursor;
            auto entry = selection.full(n);
            const auto &id = selection.item(n).id;
            s.draw(left, 6, printable_path(base(entry)), P::Heading, 0, width - 4);
            s.draw(left, 7, tr(type_name(id, entry)), P::Panel, 0, width - 4);
            s.draw(left, 8, presentation.show(long(id.st_mtime)), P::Muted, 0, width - 4);
            if (os::regular(id)) {
                s.draw(left, 9, summary(id.st_size), P::Panel, 0, width - 4);
                if (dialog == Dialog::None && image_allowed(entry)) {
                    if (auto image = images.lookup({entry, id}))
                        s.picture(left, 11, width - 4, s.h - 15, image);
                }
            }
            s.draw(left, s.h - 4, tr("F3 Quick look"), P::Accent, F3, width - 4);
        }
    }
    if (tab().split && right - margin < 54)
        draw_list(tab().active, margin, right - margin);
    else if (tab().split) {
        int width = (right - margin) / 2;
        draw_list(0, margin, width - 1);
        draw_list(1, margin + width, right - margin - width);
    } else
        draw_list(0, margin, right - margin);
    s.bar(0, s.h - 2, s.w, P::Panel);
    auto &l = list();
    Line details;
    if (worker && !platform_action.empty()) {
        details.add(tr("Waiting for desktop authorisation    ")).add(tr(platform_action));
    } else if (worker) {
        if (__atomic_load_n(&channel->scheduled, __ATOMIC_ACQUIRE))
            details.add(tr("Waiting for storage   "));
        if (waiting) details.number(waiting).add(tr(" waiting    "));
        auto planned = __atomic_load_n(&channel->planned, __ATOMIC_ACQUIRE);
        details.add(tr(inspecting ? View("Inspecting") : verbs[unsigned(work.op)]))
            .add("    ")
            .number(__atomic_load_n(&channel->completed, __ATOMIC_ACQUIRE))
            .ch('/')
            .number(planned ? planned : work.count)
            .add("    ")
            .add(progress_report(*channel))
            .add(__atomic_load_n(&channel->paused, __ATOMIC_ACQUIRE)
                     ? tr("    Paused   Space resumes")
                 : __atomic_load_n(&channel->flushing, __ATOMIC_ACQUIRE)
                     ? tr("    Flushing to disk")
                     : tr("    Space pauses   Esc cancels"));
    } else if (!status.empty())
        details.add(part(status, 0, 500));
    else if (l.loading)
        details.add(tr("Loading...    ")).number(l.size);
    else {
        details.number(l.size).add(l.size == 1 ? tr(" item") : tr(" items"));
        if (auto marked = l.marked()) details.add("    ").number(marked).add(tr(" selected"));
        if (l.partial) details.add(tr("    Partial listing"));
    }
    s.draw(2, s.h - 2, details, l.partial ? P::Warning : P::Panel, 0, s.w - (s.w < 74 ? 12 : 44));
    if (s.w >= 74) {
        s.draw(s.w - 39, s.h - 2, tr("Details"), P::Panel, ctrl('1'));
        s.draw(s.w - 28, s.h - 2, tr("Icons"), P::Panel, ctrl('2'));
        s.draw(s.w - 19, s.h - 2, tr("Compact"), P::Panel, ctrl('3'));
    }
    s.draw(s.w - 9, s.h - 2,
           state.appearance == 1   ? tr("Day")
           : state.appearance == 2 ? tr("Night")
                                   : tr("System"),
           P::Accent, F10);
    s.bar(0, s.h - 1, s.w, P::Field);
    s.draw(2, s.h - 1,
           tr("F1 Help    F2 Rename    F3 Preview    F4 Search    F6 Move    F8 "
              "Trash    F12 Actions"),
           P::Field, 0, s.w - 4);
    if (inline_editor) {
        s.bar(0, s.h - 1, s.w, P::Field);
        s.draw(2, s.h - 1, title, P::Focus, 0, s.w - 32);
        s.draw(s.w - 28, s.h - 1, tr(" Esc Cancel "), P::Hint, Esc);
        s.draw(s.w - 14, s.h - 1, tr(" Enter Apply "), P::Bar, Enter);
    } else if (dialog != Dialog::None)
        draw_dialog();
    else {
        // Give small toolbar controls at least three character cells where free.
        for (int y = 0; y < s.h - 1; y++)
            for (int x = 0; x < s.w;) {
                auto &first_cell = s.grid[y][x];
                int hit = first_cell.hit, end = x + 1;
                while (end < s.w && s.grid[y][end].hit == hit) end++;
                if (hit && end - x < 3) {
                    int left = x;
                    while (end - left < 3 && left > 0 && !s.grid[y][left - 1].hit &&
                           s.grid[y][left - 1].ch == ' ')
                        s.grid[y][--left].hit = hit;
                    while (end - left < 3 && end < s.w && !s.grid[y][end].hit &&
                           s.grid[y][end].ch == ' ')
                        s.grid[y][end++].hit = hit;
                }
                x = end;
            }
        if (key_focus) {
            bool seen = false;
            for (int y = 0; y < s.h; y++)
                for (int x = 0; x < s.w; x++)
                    if (s.grid[y][x].hit == key_focus) {
                        s.grid[y][x].paint = P::Selected;
                        if (!seen) {
                            s.bar(0, s.h - 1, s.w, P::Selected);
                            s.draw(2, s.h - 1,
                                   tr("Enter activates    Tab moves    Esc returns to the list"),
                                   P::Selected, 0, s.w - 4);
                        }
                        seen = true;
                    }
            if (!seen) key_focus = 0;
        }
    }
}
} // namespace files
