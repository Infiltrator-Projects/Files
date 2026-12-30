// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files {
// A bounded TrueType outline reader. No hint program is ever executed.
struct Face {
    os::Map bytes;
    View cmap, locations, glyphs;
    unsigned units{}, glyph_count{};
    bool wide{};
    bool load(View path);
    unsigned lookup(U16 code) const;
    View outline(unsigned index) const;
};
struct Typography {
    static constexpr int max_width = 32, max_height = 72;
    struct Glyph {
        U32 tag;
        Byte coverage[max_width * max_height];
    };
    Face regular, strong, brand;
    os::Map cache;
    unsigned scale = 100;
    int width{}, height{};
    bool open(View resources, int line_height);
    const Byte *mask(U16 code, unsigned role);
};
unsigned text_scale(View resources);
} // namespace files
