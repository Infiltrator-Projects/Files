// SPDX-License-Identifier: GPL-3.0-or-later
#include "wayland.hpp"
namespace files {
namespace {
// Read the expanded XKB text delivered by the compositor. No includes, actions,
// expressions or paths are evaluated. Only printable symbols become text.
View strip(View s) {
    auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}
U32 symbol(View key) {
    if (key.size() == 1 && key[0] >= ' ' && key[0] < 127) return U32(key[0]);
    if (key.starts_with('U') && key.size() >= 5 && key.size() <= 7) {
        U64 ch{};
        if (parse(part(key, 1), ch, 16) && ch >= 32 && ch <= 0x10ffff &&
            !(ch >= 0xd800 && ch <= 0xdfff))
            return U32(ch);
    }
    struct Symbol {
        View name;
        U32 code;
    };
    constexpr Symbol named[]{{"space", 32},
                             {"exclam", 33},
                             {"quotedbl", 34},
                             {"numbersign", 35},
                             {"dollar", 36},
                             {"percent", 37},
                             {"ampersand", 38},
                             {"apostrophe", 39},
                             {"parenleft", 40},
                             {"parenright", 41},
                             {"asterisk", 42},
                             {"plus", 43},
                             {"comma", 44},
                             {"minus", 45},
                             {"period", 46},
                             {"slash", 47},
                             {"colon", 58},
                             {"semicolon", 59},
                             {"less", 60},
                             {"equal", 61},
                             {"greater", 62},
                             {"question", 63},
                             {"at", 64},
                             {"bracketleft", 91},
                             {"backslash", 92},
                             {"bracketright", 93},
                             {"asciicircum", 94},
                             {"underscore", 95},
                             {"grave", 96},
                             {"braceleft", 123},
                             {"bar", 124},
                             {"braceright", 125},
                             {"asciitilde", 126},
                             {"sterling", 163},
                             {"yen", 165},
                             {"section", 167},
                             {"degree", 176},
                             {"EuroSign", 0x20ac},
                             {"ssharp", 223},
                             {"ydiaeresis", 255},
                             {"mu", 181},
                             {"notsign", 172},
                             {"exclamdown", 161},
                             {"questiondown", 191},
                             {"guillemotleft", 171},
                             {"guillemotright", 187}};
    for (auto entry : named)
        if (key == entry.name) return entry.code;
    constexpr View accents[]{
        "agrave", "aacute",   "acircumflex", "atilde",      "adiaeresis",  "aring",
        "ae",     "ccedilla", "egrave",      "eacute",      "ecircumflex", "ediaeresis",
        "igrave", "iacute",   "icircumflex", "idiaeresis",  "eth",         "ntilde",
        "ograve", "oacute",   "ocircumflex", "otilde",      "odiaeresis",  "",
        "oslash", "ugrave",   "uacute",      "ucircumflex", "udiaeresis",  "yacute",
        "thorn"};
    if (key.empty() || key.size() > 16) return 0;
    Text<17> normalized;
    for (auto ch : key) normalized.ch(lower(ch));
    for (unsigned n = 0; n < 31; ++n)
        if (normalized.view() == accents[n])
            return (key.front() >= 'A' && key.front() <= 'Z' ? 192u : 224u) + n;
    return 0;
}
} // namespace
void Wayland::keymap(View text) {
    __builtin_memset(symbols, 0, sizeof symbols);
    if (text.empty() || text.size() > (1u << 20)) return;
    View codes[256]{};
    auto start = text.find("xkb_keycodes"), end = text.find("xkb_symbols");
    if (start == text.npos || end == text.npos || end <= start) return;
    auto keys = part(text, start, end - start);
    unsigned count = 0;
    while (!keys.empty() && count++ < 4096) {
        auto row = strip(field(keys, ';'));
        if (!row.starts_with('<')) continue;
        auto token = field(row, '>');
        row = strip(row);
        U64 n{};
        if (row.starts_with('=') && token.size() <= 16 && parse(strip(part(row, 1)), n) && n >= 8 &&
            n < 264)
            codes[n - 8] = token;
    }
    auto lines = part(text, end);
    count = 0;
    while (!lines.empty() && count++ < 4096) {
        auto where = lines.find("key ");
        if (where == lines.npos) break;
        lines = strip(part(lines, where + 4));
        if (!lines.starts_with('<')) continue;
        auto body = field(lines, '}');
        auto id = field(body, '>');
        unsigned code = 0;
        while (code < 256 && codes[code] != id) ++code;
        if (code == 256) continue;
        unsigned g = 0;
        while (!body.empty() && g < 4) {
            field(body, '[');
            auto levels = strip(field(body, ']'));
            if (levels.starts_with("Group")) continue;
            for (unsigned level = 0; level < 4 && !levels.empty(); ++level)
                symbols[code][g][level] = symbol(strip(field(levels, ',')));
            ++g;
        }
    }
}
} // namespace files
