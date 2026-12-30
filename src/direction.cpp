// SPDX-License-Identifier: GPL-3.0-or-later
#include "surface.hpp"

namespace files {
namespace {
// Files displays each filename or label in a separate left-to-right field.
// Direction overrides and isolate controls are escaped by printable_path
// before this step. They cannot carry state to the next field.
enum class Direction : Byte { L, R, AL, AN, EN, Mark, ES, ET, CS, Neutral };
using D = Direction;
bool between(U16 c, unsigned lo, unsigned hi) { return c >= lo && c <= hi; }
D classify(U16 c) {
    if (between(c, '0', '9') || between(c, 0x6f0, 0x6f9) || between(c, 0xff10, 0xff19))
        return D::EN;
    if (between(c, 0x660, 0x669) || c == 0x66b || c == 0x66c) return D::AN;
    if (c == '+' || c == '-' || c == 0x2212) return D::ES;
    if (c == ',' || c == '.' || c == ':' || c == '/' || c == 0x60c) return D::CS;
    if (c == '$' || c == '#' || c == '%' || between(c, 0xa2, 0xa5) || between(c, 0x20a0, 0x20cf) ||
        c == 0x66a)
        return D::ET;
    if (between(c, 0x300, 0x36f) || between(c, 0x591, 0x5bd) || c == 0x5bf ||
        between(c, 0x5c1, 0x5c2) || between(c, 0x5c4, 0x5c5) || c == 0x5c7 ||
        between(c, 0x610, 0x61a) || between(c, 0x64b, 0x65f) || c == 0x670 ||
        between(c, 0x6d6, 0x6dc) || between(c, 0x6df, 0x6e4) || between(c, 0x6e7, 0x6e8) ||
        between(c, 0x6ea, 0x6ed) || between(c, 0x730, 0x74a) || between(c, 0x7a6, 0x7b0) ||
        between(c, 0x7eb, 0x7f3) || between(c, 0x8ca, 0x8e1) || between(c, 0x8e3, 0x8ff))
        return D::Mark;
    if (between(c, 0x590, 0x5ff) || between(c, 0x7c0, 0x85f) || between(c, 0xfb1d, 0xfb4f))
        return D::R;
    if (between(c, 0x600, 0x7bf) || between(c, 0x860, 0x8ff) || between(c, 0xfb50, 0xfdff) ||
        between(c, 0xfe70, 0xfefc))
        return D::AL;
    if (between(c, 'a', 'z') || between(c, 'A', 'Z') ||
        (c >= 0xc0 && !between(c, 0x2000, 0x303f) && !between(c, 0xfe10, 0xfe6f) &&
         !between(c, 0xff01, 0xff20) && !between(c, 0xff3b, 0xff40) && !between(c, 0xff5b, 0xff65)))
        return D::L;
    return D::Neutral;
}
constexpr U16 pairs[][2] = {{'(', ')'},       {'[', ']'},       {'{', '}'},       {0x2045, 0x2046},
                            {0x207d, 0x207e}, {0x208d, 0x208e}, {0x2308, 0x2309}, {0x230a, 0x230b},
                            {0x2329, 0x232a}, {0x3008, 0x3009}, {0x300a, 0x300b}, {0x300c, 0x300d},
                            {0x300e, 0x300f}, {0x3010, 0x3011}, {0xff08, 0xff09}, {0xff3b, 0xff3d},
                            {0xff5b, 0xff5d}};
U16 mate(U16 c, bool open) {
    for (auto &pair : pairs)
        if (pair[open ? 0 : 1] == c) return pair[open ? 1 : 0];
    return 0;
}
U16 canonical(U16 c) { return c == 0x2329 ? 0x3008 : c == 0x232a ? 0x3009 : c; }
U16 mirror(U16 c) {
    if (auto v = mate(c, true)) return v;
    if (auto v = mate(c, false)) return v;
    if (c == '<' || c == '>') return c == '<' ? '>' : '<';
    if (c == 0xab || c == 0xbb) return c == 0xab ? 0xbb : 0xab;
    return c;
}
D strong(D d) { return d == D::AN || d == D::EN ? D::R : d; }
// Basic Arabic presentation forms are consecutive in isolated, final,
// initial and medial order. A right-joining letter has only two forms.
struct Form {
    U16 base;
    unsigned count;
};
Form form(U16 c) {
    static constexpr Form arabic[] = {
        {0xfe80, 1}, {0xfe81, 2}, {0xfe83, 2}, {0xfe85, 2}, {0xfe87, 2}, {0xfe89, 4}, {0xfe8d, 2},
        {0xfe8f, 4}, {0xfe93, 2}, {0xfe95, 4}, {0xfe99, 4}, {0xfe9d, 4}, {0xfea1, 4}, {0xfea5, 4},
        {0xfea9, 2}, {0xfeab, 2}, {0xfead, 2}, {0xfeaf, 2}, {0xfeb1, 4}, {0xfeb5, 4}, {0xfeb9, 4},
        {0xfebd, 4}, {0xfec1, 4}, {0xfec5, 4}, {0xfec9, 4}, {0xfecd, 4}};
    static constexpr Form later[] = {{0xfed1, 4}, {0xfed5, 4}, {0xfed9, 4}, {0xfedd, 4},
                                     {0xfee1, 4}, {0xfee5, 4}, {0xfee9, 4}, {0xfeed, 2},
                                     {0xfeef, 2}, {0xfef1, 4}};
    if (between(c, 0x621, 0x63a)) return arabic[c - 0x621];
    if (between(c, 0x641, 0x64a)) return later[c - 0x641];
    switch (c) {
    case 0x67e:
        return {0xfb56, 4};
    case 0x686:
        return {0xfb7a, 4};
    case 0x698:
        return {0xfb8a, 2};
    case 0x6a9:
        return {0xfb8e, 4};
    case 0x6af:
        return {0xfb92, 4};
    case 0x6cc:
        return {0xfbfc, 4};
    default:
        return {c, c == 0x640 ? 4u : 0u};
    }
}
} // namespace

// Resolve weak and neutral characters, bracket pairs, implicit levels
// and visual order for one bounded field. Keep logical indexes separate.
void visual_run(const U16 *input, unsigned n, U16 *order, U16 *glyphs) {
    constexpr unsigned limit = Surface::columns;
    if (!n || n > limit) return;
    D type[limit]{};
    D last = D::L;
    for (unsigned i = 0; i < n; ++i) {
        order[i] = U16(i);
        auto t = classify(input[i]);
        if (t == D::Mark) t = i ? type[i - 1] : D::L;
        if (t == D::EN && last == D::AL) t = D::AN;
        if (t == D::L || t == D::R || t == D::AL) last = t;
        type[i] = t == D::AL ? D::R : t;
    }
    for (unsigned i = 1; i + 1 < n; ++i) {
        if (type[i - 1] != type[i + 1]) continue;
        if ((type[i] == D::ES && type[i - 1] == D::EN) ||
            (type[i] == D::CS && (type[i - 1] == D::EN || type[i - 1] == D::AN)))
            type[i] = type[i - 1];
    }
    for (unsigned i = 0; i < n;) {
        if (type[i] != D::ET) {
            ++i;
            continue;
        }
        auto a = i;
        while (i < n && type[i] == D::ET) ++i;
        if ((a && type[a - 1] == D::EN) || (i < n && type[i] == D::EN))
            for (; a < i; ++a) type[a] = D::EN;
    }
    last = D::L;
    for (unsigned i = 0; i < n; ++i) {
        auto &t = type[i];
        if (t == D::ES || t == D::ET || t == D::CS) t = D::Neutral;
        if (t == D::L || t == D::R) last = t;
        if (t == D::EN && last == D::L) t = D::L;
    }
    unsigned stack[63], top = 0, closing[limit]{};
    for (unsigned i = 0; i < n; ++i) {
        if (type[i] != D::Neutral) continue;
        auto c = canonical(input[i]);
        if (mate(c, true)) {
            if (top == 63) break;
            stack[top++] = i;
        } else if (auto opener = mate(c, false)) {
            for (unsigned j = top; j; --j)
                if (canonical(input[stack[j - 1]]) == opener) {
                    top = j - 1;
                    closing[stack[top]] = i;
                    break;
                }
        }
    }
    for (unsigned i = 0; i < n; ++i) {
        auto end = closing[i];
        if (!end) continue;
        D inside = D::Neutral;
        for (unsigned j = i + 1; j < end; ++j) {
            auto s = strong(type[j]);
            if (s == D::L) {
                inside = D::L;
                break;
            }
            if (s == D::R) inside = D::R;
        }
        if (inside == D::R) {
            inside = D::L;
            for (unsigned j = i; j; --j) {
                auto s = strong(type[j - 1]);
                if (s == D::L || s == D::R) {
                    inside = s;
                    break;
                }
            }
        }
        if (inside == D::Neutral) continue;
        for (auto pos : {i, end}) {
            type[pos] = inside;
            while (++pos < n && classify(input[pos]) == D::Mark) type[pos] = inside;
        }
    }
    for (unsigned i = 0; i < n;) {
        if (type[i] != D::Neutral) {
            ++i;
            continue;
        }
        auto a = i;
        while (i < n && type[i] == D::Neutral) ++i;
        auto resolved =
            (a && i < n && strong(type[a - 1]) == D::R && strong(type[i]) == D::R) ? D::R : D::L;
        for (; a < i; ++a) type[a] = resolved;
    }
    auto level = [&](unsigned i) { return type[i] == D::L ? 0 : type[i] == D::R ? 1 : 2; };
    bool odd = false;
    for (unsigned i = 0; i < n; ++i) odd |= level(i) == 1;
    if (odd)
        for (int threshold : {2, 1}) {
            for (unsigned i = 0; i < n;) {
                if (level(i) < threshold) {
                    ++i;
                    continue;
                }
                auto a = i;
                while (i < n && level(i) >= threshold) ++i;
                for (unsigned b = i - 1; a < b; ++a, --b) {
                    auto v = order[a];
                    order[a] = order[b];
                    order[b] = v;
                }
            }
        }
    if (!glyphs) return;
    for (unsigned i = 0; i < n; ++i) {
        unsigned k = order[i];
        U16 c = input[k];
        auto f = form(c);
        if (f.count && c != 0x640) {
            auto a = k, b = k + 1;
            while (a && classify(input[a - 1]) == D::Mark) --a;
            while (b < n && classify(input[b]) == D::Mark) ++b;
            bool prev = f.count >= 2 && a && form(input[a - 1]).count == 4;
            bool next = f.count == 4 && b < n && form(input[b]).count >= 2;
            c = U16(f.base + unsigned(prev) + 2u * unsigned(next));
        }
        glyphs[i] = level(k) == 1 ? mirror(c) : c;
    }
}
} // namespace files
