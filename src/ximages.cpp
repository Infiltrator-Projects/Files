// SPDX-License-Identifier: GPL-3.0-or-later
#include "raster_formats.hpp"
namespace files {
namespace {
void skip(View &s) {
    while (!s.empty() && Byte(s.front()) <= 32) s.remove_prefix(1);
}
View token(View &s) {
    skip(s);
    size_t n = 0;
    while (n < s.size() && Byte(s[n]) > 32) ++n;
    auto word = part(s, 0, n);
    s.remove_prefix(n);
    return word;
}
struct Pixmap {
    View source;
    bool plain{};
    // Comments may contain quotes. Pixel rows may start and end in spaces.
    View line() {
        if (plain) {
            while (!source.empty()) {
                auto row = field(source, '\n');
                if (row.starts_with("!")) continue;
                if (row.ends_with("\r")) row.remove_suffix(1);
                return row;
            }
            return {};
        }
        while (!source.empty()) {
            if (source.starts_with("/*")) {
                auto end = source.find("*/", 2);
                if (end == View::npos) return {};
                source.remove_prefix(end + 2);
            } else if (source.starts_with("//"))
                field(source, '\n');
            else if (source.front() == '"') {
                source.remove_prefix(1);
                auto end = source.find('"');
                if (end == View::npos) return {};
                auto row = part(source, 0, end);
                source.remove_prefix(end + 1);
                return row;
            } else
                source.remove_prefix(1);
        }
        return {};
    }
};
struct Swatch {
    U64 id;
    U32 rgba;
    bool used;
};
U64 key(View word) {
    U64 id = 0;
    for (char c : word) id = id * 256 + Byte(c);
    return id;
}
bool attributes(View row, U32 &rgba) {
    unsigned priority = 0;
    View value;
    while (!row.empty()) {
        auto k = token(row);
        unsigned score = k == "c" ? 4 : k == "g" ? 3 : k == "g4" ? 2 : k == "m" ? 1 : 0;
        skip(row);
        View start = row;
        while (!row.empty()) {
            auto next = row;
            auto t = token(next);
            if (t == "m" || t == "c" || t == "g" || t == "g4" || t == "s") break;
            row = next;
            skip(row);
        }
        if (score > priority) {
            priority = score;
            value = part(start, 0, start.size() - row.size());
            while (!value.empty() && Byte(value.back()) <= 32) value.remove_suffix(1);
        }
    }
    return priority && image_colour(value, rgba, false);
}
} // namespace
bool image_colour(View value, U32 &rgba, bool css) {
    if (value.starts_with("#")) {
        value.remove_prefix(1);
        if (!value.size() || value.size() % 3 || value.size() > 12) return false;
        unsigned digits = value.size() / 3, range = (1u << (4 * digits)) - 1;
        rgba = 0xff;
        for (unsigned i = 0; i < 3; ++i) {
            U64 v;
            if (!parse(part(value, i * digits, digits), v, 16)) return false;
            rgba = rgba * 256 + U32((v * 255 + range / 2) / range);
        }
        return true;
    }
    Text<48> name;
    for (char c : value)
        if (Byte(c) > 32) name.ch(lower(c));
    auto s = name.view();
    if (s == "none" || s == "transparent") {
        rgba = 0;
        return true;
    }
    if ((s.starts_with("grey") || s.starts_with("gray")) && s.size() > 4) {
        U64 v;
        if (!parse(part(s, 4), v) || v > 100) return false;
        rgba = 0xff000000u + 0x10101u * U32((v * 255 + 50) / 100);
        return true;
    }
    struct Named {
        View name;
        U32 colour;
    };
    const Named known[] = {{"black", 0},
                           {"white", 0xffffff},
                           {"red", 0xff0000},
                           {"blue", 255},
                           {"green", css ? 0x8000u : 0xff00u},
                           {"lime", 0xff00},
                           {"yellow", 0xffff00},
                           {"cyan", 0xffff},
                           {"aqua", 0xffff},
                           {"magenta", 0xff00ff},
                           {"fuchsia", 0xff00ff},
                           {"grey", css ? 0x808080u : 0xbebebeu},
                           {"gray", css ? 0x808080u : 0xbebebeu},
                           {"navy", 0x80},
                           {"navyblue", 0x80},
                           {"silver", 0xc0c0c0},
                           {"lightgrey", 0xd3d3d3},
                           {"lightgray", 0xd3d3d3},
                           {"darkgrey", 0xa9a9a9},
                           {"darkgray", 0xa9a9a9},
                           {"orange", 0xffa500},
                           {"pink", 0xffc0cb},
                           {"brown", 0xa52a2a},
                           {"teal", 0x8080},
                           {"lightblue", 0xadd8e6},
                           {"darkblue", 0x8b},
                           {"darkgreen", 0x6400},
                           {"purple", css ? 0x800080u : 0xa020f0u},
                           {"olive", 0x808000},
                           {"maroon", css ? 0x800000u : 0xb03060u},
                           {"gold", 0xffd700}};
    for (auto item : known)
        if (item.name == s) {
            rgba = 0xff000000u | item.colour;
            return true;
        }
    return false;
}
bool ImagePlane::xpm(View s) {
    skip(s);
    Pixmap rows{s, s.starts_with("! XPM2")};
    if (!rows.plain && !s.starts_with("/* XPM")) return false;
    View header = rows.line();
    U64 w, h, colours, cpp;
    if (!parse(token(header), w) || !parse(token(header), h) || !parse(token(header), colours) ||
        !parse(token(header), cpp) || !colours || colours > 65536 || !cpp || cpp > 8)
        return false;
    width = w;
    height = h;
    if (!limits() || width * height * cpp > s.size() || !allocate(4)) return false;
    size_t slots = 2;
    while (slots < 2 * colours) slots *= 2;
    os::Map table(slots * sizeof(Swatch));
    if (!table.p) return false;
    auto items = ::new (table.p) Swatch[slots]{};
    auto find = [&](View word) -> Swatch * {
        U64 id = key(word);
        size_t pos = ((id * 11400714819323198485ull) >> 33) & (slots - 1);
        for (size_t step = 0; step < min(slots, size_t(128)); ++step) {
            auto &entry = items[(pos + step) & (slots - 1)];
            if (!entry.used || entry.id == id) return &entry;
        }
        return nullptr;
    };
    for (size_t i = 0; i < colours; ++i) {
        auto row = rows.line();
        if (row.size() <= cpp) return false;
        auto slot = find(part(row, 0, cpp));
        if (!slot || slot->used || !attributes(part(row, cpp), slot->rgba)) return false;
        slot->id = key(part(row, 0, cpp));
        slot->used = true;
    }
    Byte *out = decoded.p;
    for (size_t y = 0; y < height; ++y) {
        auto row = rows.line();
        if (row.size() != cpp * width) return false;
        for (size_t x = 0; x < width; ++x) {
            auto slot = find(part(row, x * cpp, cpp));
            if (!slot || !slot->used) return false;
            U32 v = slot->rgba;
            *out++ = Byte(v >> 16);
            *out++ = Byte(v >> 8);
            *out++ = Byte(v);
            *out++ = Byte(v >> 24);
        }
    }
    return true;
}
bool ImagePlane::xbm(View s) {
    auto brace = s.find('{');
    if (brace == View::npos || brace > 65536) return false;
    auto head = part(s, 0, brace);
    size_t bits = head.find("short") != View::npos ? 16 : 8;
    if (head.find("_bits") == View::npos) return false;
    while (!head.empty()) {
        auto row = field(head, '\n');
        if (token(row) != "#define") continue;
        auto name = token(row);
        U64 value;
        if (!parse(token(row), value)) continue;
        if (name.ends_with("_width")) width = value;
        if (name.ends_with("_height")) height = value;
    }
    if (!allocate(1)) return false;
    s.remove_prefix(brace + 1);
    for (size_t y = 0; y < height; ++y)
        for (size_t x = 0; x < width; x += bits) {
            skip(s);
            if ((x || y) && !s.starts_with(",")) return false;
            if (x || y) s.remove_prefix(1);
            skip(s);
            bool base16 = s.starts_with("0x") || s.starts_with("0X");
            if (base16) s.remove_prefix(2);
            size_t n = 0;
            while (n < s.size() && hex(s[n]) >= 0) ++n;
            U64 v;
            if (!parse(part(s, 0, n), v, base16 ? 16 : 10) || v >= (1u << bits)) return false;
            s.remove_prefix(n);
            for (size_t k = 0; k < bits && x + k < width; ++k)
                decoded.p[stride * y + x + k] = (v >> k) & 1 ? 0 : 255;
        }
    skip(s);
    if (s.starts_with(",")) s.remove_prefix(1);
    skip(s);
    return s.starts_with("}");
}
} // namespace files
