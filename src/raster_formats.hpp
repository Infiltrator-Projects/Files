// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "images.hpp"
namespace files {
bool svg_thumbnail(View source, Raster &out);
bool image_colour(View value, U32 &rgba, bool css);
struct ImagePlane {
    size_t width{}, height{}, stride{}, components{};
    unsigned kind{};
    const Byte *data{};
    os::Map decoded;
    bool limits() const {
        return width && height && width <= 16384 && height <= 16384 && width * height <= 16000000;
    }
    bool allocate(size_t channels);
    bool xpm(View s);
    bool xbm(View s);
    bool pnm(const Byte *p, size_t n);
    bool tga(const Byte *p, size_t n);
    bool tiff(const Byte *p, size_t n);
    bool dib(const Byte *p, size_t n, size_t offset, bool icon);
};
} // namespace files
