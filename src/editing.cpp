// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
namespace files {
namespace {
size_t next_code(View v, size_t i) {
    if (i >= v.size()) return v.size();
    unsigned c = Byte(v[i]);
    size_t n = c < 128 ? 1 : c < 224 ? 2 : c < 240 ? 3 : 4;
    if (i + n > v.size() || !valid_utf8(part(v, i, n))) return i + 1;
    return i + n;
}
size_t previous_code(View v, size_t i) {
    if (!i) return 0;
    size_t a = i - 1;
    while (a && i - a < 4 && (Byte(v[a]) & 192) == 128) --a;
    return next_code(v, a) == i ? a : i - 1;
}
} // namespace
Text<16384> printable_path(View v) {
    Text<16384> escaped;
    for (size_t i = 0; i < v.size();) {
        auto j = next_code(v, i);
        unsigned c = Byte(v[i]);
        if (j == i + 1) {
            if (c == '\\')
                escaped.add("\\\\");
            else if (c < 32 || c >= 127)
                escaped.add("\\x").number(c, 16, 2);
            else
                escaped.ch(char(c));
        } else {
            c &= (1u << (7 - (j - i))) - 1;
            for (size_t k = i + 1; k < j; ++k) c = 64 * c + (Byte(v[k]) & 63);
            if (c > 65535)
                escaped.add("\\U").number(c, 16, 8);
            else if (c <= 0x9f || c == 0xad || c == 0x61c || c == 0xfeff ||
                     (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e) ||
                     (c >= 0x2060 && c <= 0x206f) || c == 0x034f || c == 0x115f || c == 0x1160 ||
                     c == 0x180e || c == 0x2800 || c == 0x3164 || c == 0xffa0 || c == 0x00a0 ||
                     (c >= 0x2000 && c <= 0x200a) || (c >= 0xfe00 && c <= 0xfe0f) ||
                     (c >= 0xfff9 && c <= 0xfffb))
                escaped.add("\\u").number(c, 16, 4);
            else
                escaped.add(part(v, i, j - i));
        }
        i = j;
    }
    return escaped;
}
void Browser::edit_field(Event event) {
    composition.reset();
    int k = event.key;
    if (k == ctrl('a')) {
        anchor = 0;
        caret = input.used;
        return;
    }
    int key = k & ~shift;
    if (key == Left || key == Right || key == Home || key == End) {
        if (key == Home)
            caret = 0;
        else if (key == End)
            caret = input.used;
        else if (!(k & shift) && caret != anchor)
            caret = key == Left ? min(caret, anchor) : max(caret, anchor);
        else
            caret = key == Left ? previous_code(input, caret) : next_code(input, caret);
        if (!(k & shift)) anchor = caret;
        return;
    }
    size_t a = min(caret, anchor), b = max(caret, anchor);
    char bytes[4];
    size_t count = 0;
    if (k == ctrl('u')) {
        a = 0;
        b = input.used;
    } else if (k == Back) {
        if (a == b) a = previous_code(input, a);
    } else if (k == DeleteKey) {
        if (a == b) b = next_code(input, b);
    } else if (k == Typed) {
        if (!infiltratr_utf8_encode_codepoint(event.scalar, bytes, sizeof bytes, &count) ||
            !event.scalar)
            return;
    } else if (k >= 32 && k < 256) {
        bytes[0] = char(k);
        count = 1;
    } else
        return;
    if (input.used - (b - a) + count >= sizeof input.data) return;
    Path saved = input;
    input.trim(a);
    input.add(View(bytes, count)).add(part(saved, b));
    caret = anchor = a + count;
    if (dialog == Dialog::Filter || dialog == Dialog::Search) filter_deadline = os::now() + 250;
}
void Browser::paint_field(int x, int y, int width) {
    // The composing text is drawn at the insertion point without becoming
    // an operation name, a saved search, or accessible committed text.
    if (composition.empty()) return draw_field(x, y, width);
    auto a = min(caret, anchor), b = max(caret, anchor);
    Path committed = input;
    auto current = caret, mark = anchor;
    input.trim(a);
    input.add(composition).add(part(committed, b));
    if (input.good) {
        caret = a + composing_end;
        anchor = a + composing_begin;
        draw_field(x, y, width);
    }
    input = committed;
    caret = current;
    anchor = mark;
}
void Browser::draw_field(int x, int y, int width) {
    screen.bar(x, y, width, Paint::Field);
    if (x < 0 || y < 0 || y >= screen.h || width < 3 || x + width > screen.w) return;
    field_visible = true;
    field_x = x + 1;
    field_y = y;
    auto display = [&](size_t from, size_t to) {
        return printable_path(part(input, from, to - from));
    };
    auto cells = [](View value) {
        int count = 0;
        for (char c : value)
            if ((Byte(c) & 192) != 128) ++count;
        return count;
    };
    // Keep the complete escaped character at the insertion point visible.
    size_t first = caret;
    int before = caret < input.used ? cells(display(caret, next_code(input, caret))) : 1;
    while (first && before < width - 2) {
        size_t prior = previous_code(input, first);
        int n = cells(display(prior, first));
        if (before + n > width - 2) break;
        first = prior;
        before += n;
    }
    int column = x + 1;
    bool mixed = false;
    for (size_t i = first; i < input.used && column < x + width - 1;) {
        auto j = next_code(input, i);
        if (i == caret) field_x = column;
        auto shown = display(i, j);
        auto colour = i >= min(anchor, caret) && i < max(anchor, caret) ? Paint::Selected
                      : i == caret                                      ? Paint::Bar
                                                                        : Paint::Field;
        int span = cells(shown);
        if (column + span > x + width - 1) break;
        screen.draw(column, y, shown, colour, 0, span);
        mixed |= screen.grid[y][column].visual != 0;
        column += span;
        i = j;
    }
    if (mixed && screen.graphical && column > x + 1) {
        // Resolve the field as a unit. Selection and caret follow the
        // glyphs, while edit offsets continue to refer to original bytes.
        unsigned n = unsigned(column - x - 1);
        U16 logical[Surface::columns]{}, order[Surface::columns]{}, glyphs[Surface::columns]{};
        Paint colours[Surface::columns]{};
        auto row = &screen.grid[y][x + 1];
        for (unsigned i = 0; i < n; ++i) {
            logical[i] = row[i].ch;
            colours[i] = row[i].paint;
        }
        visual_run(logical, n, order, glyphs);
        for (unsigned i = 0; i < n; ++i) {
            row[i].visual = glyphs[i];
            row[i].paint = colours[order[i]];
        }
    }
    if (caret == input.used) {
        field_x = column;
        screen.draw(column, y, "_", Paint::Focus);
    }
}
} // namespace files
