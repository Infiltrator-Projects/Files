// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace graphics {
struct Bitmap {
    const std::uint8_t *pixels;
    std::size_t bytes;
    int width, height, stride, channels;
};

// Destination storage belongs to the caller. The allocator receives the
// fitted width, height and byte count for a tightly packed RGBA image.
using Storage = std::uint8_t *(*)(void *, int, int, std::size_t);
using Advance = int (*)(void *, std::uint32_t);

extern "C" {
bool BitMapScale(const Bitmap *, int maxWidth, int maxHeight, Storage, void *);
// Return a byte boundary, even when the next Unicode character is multibyte.
// Passing no advance function measures in character cells.
std::size_t TextFit(const char *utf8, std::size_t bytes, int width, Advance, void *);
}
} // namespace graphics
