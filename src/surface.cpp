// SPDX-License-Identifier: GPL-3.0-or-later
#include "surface.hpp"
#include <asm/termbits.h>
#include <asm/ioctls.h>
namespace files {
using P = Paint;
using namespace os;
U32 Surface::ink(P p) const {
    switch (p) {
    case P::Muted:
    case P::Hint:
        return theme->muted_rgb;
    case P::Accent:
    case P::Focus:
        return theme->neutral_accent_rgb;
    case P::Bar:
        return theme->button_foreground_rgb;
    case P::Tab:
    case P::Heading:
        return theme->title_rgb;
    case P::Selected:
        return theme->selection_foreground_rgb;
    case P::Warning:
        return theme->fault_rgb;
    case P::Mark:
        return theme->success_rgb;
    default:
        return theme->text_rgb;
    }
}
U32 Surface::paper(P p) const {
    switch (p) {
    case P::Panel:
    case P::Heading:
    case P::Hint:
    case P::Accent:
        return theme->card_rgb;
    case P::Bar:
        return theme->button_background_rgb;
    case P::Selected:
    case P::Mark:
        return theme->selection_background_rgb;
    case P::Field:
    case P::Focus:
        return theme->surface_rgb;
    default:
        return theme->background_rgb;
    }
}
void Surface::draw(int x, int y, View v, P p, int hit, int width) {
    if (y < 0 || y >= h) return;
    int stop = min(w, x + width);
    for (size_t i = 0; i < v.size() && x < stop; ++i) {
        unsigned cp = Byte(v[i]);
        if (cp >= 128) {
            unsigned extra = cp >= 240 ? 3 : cp >= 224 ? 2 : 1;
            if (i + extra < v.size() && infiltratr_utf8_validate(v.data() + i, extra + 1)) {
                cp &= (1U << (6 - extra)) - 1;
                while (extra--)
                    cp = cp * 64 + (Byte(v[++i]) & 63);
            } else
                cp = '?';
        }
        if (cp < 32 || (cp >= 127 && cp < 160) || cp > 65535 || (cp >= 0x202a && cp <= 0x202e))
            cp = '?';
        if (x >= 0) grid[y][x] = {U16(cp), p, hit};
        ++x;
    }
}
namespace {
template <size_t N> void glyph(Text<N> &out, U16 ch) {
    if (ch < 128)
        out.ch(char(ch));
    else if (ch < 2048)
        out.ch(char(192 | (ch >> 6))).ch(char(128 | (ch & 63)));
    else
        out.ch(char(224 | (ch >> 12))).ch(char(128 | ((ch >> 6) & 63))).ch(char(128 | (ch & 63)));
}
void dimensions(Surface &s) {
    struct {
        U16 rows, cols, x, y;
    } d{};
    if (sys(__NR_ioctl, 1, TIOCGWINSZ, &d) == 0 && d.rows && d.cols) s.resize(d.cols, d.rows);
}
} // namespace
void Surface::dump() const {
    for (int y = 0; y < h; y++) {
        Text<2048> line;
        for (int x = 0; x < w; ++x)
            glyph(line, grid[y][x].ch);
        while (line.used && line.data[line.used - 1] == ' ')
            line.trim(line.used - 1);
        line.ch('\n');
        print(line);
    }
}
bool Display::terminal_init() {
    termios raw{};
    static_assert(sizeof(raw) <= sizeof saved);
    if (sys(__NR_ioctl, 0, TCGETS, &raw)) return false;
    __builtin_memcpy(saved, &raw, sizeof raw);
    raw.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
    raw.c_iflag &= ~(ICRNL | IXON);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (sys(__NR_ioctl, 0, TCSETS, &raw)) return false;
    tty = true;
    if (!linear) print("\033[?1049h\033[?25l\033[?7l\033[?1000h\033[?1006h");
    return true;
}
Display::~Display() {
    if (tty) {
        if (!linear) print("\033[0m\033[?1006l\033[?1000l\033[?7h\033[?25h\033[?1049l");
        sys(__NR_ioctl, 0, TCSETS, saved);
    }
}
void Display::terminal_render(const Surface &s) {
    for (int y = 0; y < s.h; ++y) {
        Text<16384> line;
        line.add("\033[").number(y + 1).add(";1H");
        int last = -1;
        for (int x = 0; x < s.w; ++x) {
            auto cell = s.grid[y][x];
            if (int(cell.paint) != last) {
                last = int(cell.paint);
                auto rgb = [&](U32 c) {
                    line.number((c >> 16) & 255)
                        .ch(';')
                        .number((c >> 8) & 255)
                        .ch(';')
                        .number(c & 255);
                };
                line.add("\033[38;2;");
                rgb(s.ink(cell.paint));
                line.add(";48;2;");
                rgb(s.paper(cell.paint));
                line.ch('m');
            }
            glyph(line, cell.ch);
        }
        print(line);
    }
}
Event Display::terminal_event(int timeout) {
    Poll event{0, 1, 0};
    if (wait(&event, 1, timeout) < 1) return {};
    char c = 0;
    if (read(0, &c, 1) != 1) return {Close};
    if (c != 27) {
        if (c == 127) return {Back};
        if (c == '\r' || c == '\t') return {int(c)};
        if (c > 0 && c < 27) return {control | ('a' + c - 1)};
        return {Byte(c)};
    }
    Text<48> sequence;
    while (wait(&event, 1, 12) > 0 && sequence.used < 40 && read(0, &c, 1) == 1) {
        sequence.ch(c);
        if (sequence.used == 1 && (c == '[' || c == 'O')) continue;
        if (c >= '@' && c <= '~') break;
    }
    View v = sequence;
    if (v.empty()) return {Esc};
    if (v.size() == 1) return {alt | int(Byte(v[0]))};
    if (v.starts_with("[<") && v.back() == 'M') {
        View rest = part(v, 2, v.size() - 3);
        U64 b, x, y;
        if (parse(field(rest, ';'), b) && parse(field(rest, ';'), x) && parse(rest, y) &&
            x < 4096 && y < 4096)
            return {b == 64   ? WheelUp
                    : b == 65 ? WheelDown
                              : Click,
                    int(x) - 1, int(y) - 1, int(b & 3) + 1};
    }
    int mods = v.find(";3") != v.npos   ? alt
               : v.find(";5") != v.npos ? control
               : v.find(";2") != v.npos ? shift
                                        : 0;
    switch (v.back()) {
    case 'A':
        return {Up | mods};
    case 'B':
        return {Down | mods};
    case 'C':
        return {Right | mods};
    case 'D':
        return {Left | mods};
    case 'H':
        return {Home};
    case 'F':
        return {End};
    case 'P':
        return {F1};
    case 'Q':
        return {F2};
    case 'R':
        return {F3};
    case 'S':
        return {F4};
    case '~': {
        View n = part(v, 1, v.size() - 2);
        U64 k;
        if (parse(field(n, ';'), k) && k <= 24) {
            constexpr int codes[] = {0,  Home, Insert, DeleteKey, End, PgUp, PgDown, Home, End,
                                     0,  0,    F1,     F2,        F3,  F4,   F5,     0,    F6,
                                     F7, F8,   F9,     F10,       0,   F11,  F12};
            return {codes[k] | mods};
        }
    }
    }
    return {};
}
void terminal_size(Surface &s) { dimensions(s); }
} // namespace files
