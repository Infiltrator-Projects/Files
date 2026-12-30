// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <infiltratr/arithmetic.h>
#include <infiltratr/core.h>
#include <infiltratr/posix.h>
#include <infiltratr/temporal.h>
#include <infiltratr/utf8.h>
#include <string_view>

namespace files {
using View = std::string_view;
using Byte = unsigned char;
using U64 = std::uint64_t;
using U32 = std::uint32_t;
using U16 = std::uint16_t;
template <class T> constexpr T min(T a, T b) { return a < b ? a : b; }
template <class T> constexpr T max(T a, T b) { return a > b ? a : b; }
constexpr View part(View text, size_t pos, size_t count = View::npos) {
    return pos >= text.size() ? View{} : View(text.data() + pos, min(count, text.size() - pos));
}
inline bool digit(char c) { return infiltratr_ascii_is_digit(Byte(c)); }
inline char lower(char c) { return char(infiltratr_ascii_to_lower(Byte(c))); }
inline int hex(char c) {
    return digit(c) ? c - '0' : lower(c) >= 'a' && lower(c) <= 'f' ? lower(c) - 'a' + 10 : -1;
}
inline bool parse(View s, U64 &out, unsigned base = 10) {
    U64 v = 0;
    if (s.empty() || base < 2 || base > 16) return false;
    for (char c : s) {
        unsigned d = unsigned(hex(c));
        if (d >= base || v > (~U64(0) - d) / base) return false;
        v = v * base + d;
    }
    out = v;
    return true;
}
// A failed append poisons the value. A truncated filename must never
// become a different valid filename at a system call boundary.
template <size_t N> struct Text {
    char data[N]{};
    size_t used{};
    bool good = true;
    constexpr Text() = default;
    constexpr explicit Text(View v) { add(v); }
    constexpr View view() const { return good ? View(data, used) : View{}; }
    constexpr const char *c() const { return good ? data : ""; }
    constexpr operator View() const { return view(); }
    constexpr bool empty() const { return !good || used == 0; }
    constexpr void reset() {
        used = 0;
        good = true;
        data[0] = 0;
    }
    constexpr void trim(size_t n) {
        used = min(used, n);
        data[used] = 0;
    }
    constexpr Text &add(View s) {
        size_t total{};
        if (!good || !infiltratr_size_add_checked(used, s.size(), &total) || total >= N) {
            good = false;
            return *this;
        }
        for (char ch : s) {
            if (!ch) {
                good = false;
                break;
            }
            data[used++] = ch;
        }
        data[used] = 0;
        return *this;
    }
    constexpr Text &ch(char c) { return add(View(&c, 1)); }
    constexpr Text &number(U64 n, unsigned base = 10, unsigned width = 0) {
        char tmp[64];
        unsigned j = 0;
        if (base < 2 || base > 16 || width > 64) {
            good = false;
            return *this;
        }
        do {
            tmp[j++] = "0123456789abcdef"[n % base];
            n /= base;
        } while (n || j < width);
        while (j) ch(tmp[--j]);
        return *this;
    }
    constexpr void backspace() {
        if (!used) return;
        size_t p = used - 1;
        while (p && (Byte(data[p]) & 0xc0) == 0x80) --p;
        trim(p);
    }
    constexpr Text &assign(View v) {
        reset();
        return add(v);
    }
};
using Path = Text<4096>;
Text<16384> printable_path(View v);
using Name = Text<256>;
using Line = Text<512>;
inline bool leaf(View n) {
    return !n.empty() && n != ".." && n != "." && n.size() < 256 && n.find('/') == n.npos &&
           n.find('\0') == n.npos;
}
inline View base(View s) { return part(s, s.rfind('/') + 1); }
inline View parent(View s) {
    auto j = s.rfind('/');
    return j == s.npos ? View(".") : part(s, 0, j ? j : 1);
}
inline bool beneath(View path, View root) {
    return path == root ||
           (!root.empty() && path.starts_with(root) && (root == "/" || path[root.size()] == '/'));
}
inline Path join(View folder, View name) {
    // Common joins fragments. Files separately rejects traversal and requires
    // one leaf so that a joined value is safe for a descriptor-relative call.
    Path result;
    if (folder.empty() || !leaf(name)) {
        result.good = false;
        return result;
    }
    Path left(folder);
    Name right(name);
    result.good = left.good && right.good &&
                  infiltratr_path_join(result.data, sizeof result.data, left.c(), right.c());
    if (result.good) result.used = folder.size() + (folder.back() != '/' ? 1 : 0) + name.size();
    return result;
}
inline Path resolve(View cwd, View input) {
    Path p(input.starts_with('/') ? View("/") : cwd);
    if (p.empty() || input.empty() || p.data[0] != '/') p.good = false;
    while (!input.empty() && p.good) {
        auto j = input.find('/');
        auto segment = part(input, 0, j);
        if (segment == "..")
            p.trim(parent(p).size());
        else if (segment != "." && !segment.empty())
            p = join(p, segment);
        if (j == input.npos) break;
        input.remove_prefix(j + 1);
    }
    return p;
}
inline Path argument(View cwd, View input, bool require_item = false) {
    // Navigation may resolve . and .., but they never identify a mutation target.
    auto finish = [&](View raw) {
        if (require_item) {
            while (raw.ends_with('/')) raw.remove_suffix(1);
            if (!leaf(base(raw))) return Path{};
        }
        return resolve(cwd, raw);
    };
    if (!input.starts_with("file://")) return finish(input);
    input.remove_prefix(7);
    if (input.starts_with("localhost/")) input.remove_prefix(9);
    Path decoded;
    if (!input.starts_with('/')) decoded.good = false;
    for (size_t i = 0; i < input.size(); i++) {
        if (input[i] != '%') {
            decoded.ch(input[i]);
            continue;
        }
        if (i + 2 >= input.size() || hex(input[i + 1]) < 0 || hex(input[i + 2]) < 0) {
            decoded.good = false;
            break;
        }
        char c = char(hex(input[i + 1]) * 16 + hex(input[i + 2]));
        if (c == '/') return Path{};
        decoded.ch(c);
        i += 2;
    }
    return finish(decoded);
}
inline bool valid_utf8(View s) { return infiltratr_utf8_validate(s.data(), s.size()); }
template <size_t N> void encode(Text<N> &out, View s) {
    for (char c : s) {
        if (Byte(c) < 32 || c == '%' || Byte(c) >= 127)
            out.ch('%').number(Byte(c), 16, 2);
        else
            out.ch(c);
    }
}
template <size_t N> bool decode(Text<N> &out, View s) {
    out.reset();
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '%') {
            out.ch(s[i]);
            continue;
        }
        if (i + 2 >= s.size() || hex(s[i + 1]) < 0 || hex(s[i + 2]) < 0) return false;
        out.ch(char(hex(s[i + 1]) * 16 + hex(s[i + 2])));
        i += 2;
    }
    return out.good;
}
inline View field(View &line, char sep = '\t') {
    size_t i = line.find(sep);
    View result = part(line, 0, i);
    line = i == line.npos ? View{} : part(line, i + 1);
    return result;
}
inline bool match(View text, View query, bool exact_case = false) {
    if (query.empty()) return true;
    auto eq = [&](char a, char b) { return exact_case ? a == b : lower(a) == lower(b); };
    for (size_t i = 0; i + query.size() <= text.size(); ++i) {
        size_t j = 0;
        while (j < query.size() && eq(text[i + j], query[j])) ++j;
        if (j == query.size()) return true;
    }
    return false;
}
inline int natural(View a, View b) {
    size_t x = 0, y = 0;
    while (x < a.size() && y < b.size()) {
        if (digit(a[x]) && digit(b[y])) {
            while (x < a.size() && a[x] == '0') ++x;
            while (y < b.size() && b[y] == '0') ++y;
            size_t u = x, v = y;
            while (x < a.size() && digit(a[x])) ++x;
            while (y < b.size() && digit(b[y])) ++y;
            if (x - u != y - v) return x - u < y - v ? -1 : 1;
            auto c = part(a, u, x - u).compare(part(b, v, y - v));
            if (c) return c;
        } else {
            int c = Byte(lower(a[x++])) - Byte(lower(b[y++]));
            if (c) return c;
        }
    }
    if (x < a.size() || y < b.size()) return x < a.size() ? 1 : -1;
    return a.compare(b);
}
inline Line timestamp(std::int64_t seconds) {
    if (seconds < -62135596800LL || seconds > 253402300799LL) return Line("-");
    std::int64_t days = seconds / 86400;
    auto phase = seconds % 86400;
    if (phase < 0) {
        --days;
        phase += 86400;
    }
    std::int32_t year, month, day;
    infiltratr_temporal_jdn_to_gregorian(2440588 + days, &year, &month, &day);
    Line out;
    out.number(year, 10, 4)
        .ch('-')
        .number(month, 10, 2)
        .ch('-')
        .number(day, 10, 2)
        .ch(' ')
        .number(phase / 3600, 10, 2)
        .ch(':')
        .number(phase / 60 % 60, 10, 2);
    return out;
}
} // namespace files
