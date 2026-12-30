// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "catalogue.hpp"
#include "providers.hpp"
namespace files {
U32 crc32_bytes(const Byte *bytes, size_t length);
bool inflate_gzip(const Byte *bytes, size_t n, os::Map &out, size_t limit);
bool inflate_zlib(const Byte *bytes, size_t length, Byte *output, size_t bytes_out);
struct Raster {
    static constexpr unsigned max_w = 192, max_h = 144;
    unsigned width{}, height{};
    U32 pixels[max_w * max_h]{};
    bool decode(const Byte *bytes, size_t length, Decoder decoder = Decoder::None);
};
bool jpeg_thumbnail(const Byte *bytes, size_t length, Raster &out);
bool document_cover(os::Map &contents, os::Map &picture, bool office);
bool pdf_thumbnail(os::Map &bytes, Raster &out);
bool image_name(View path);
struct Images {
    struct Item {
        os::Info id{};
        U64 stamp{};
        bool valid{};
        Byte codec{};
        Raster picture;
    };
    static constexpr unsigned slots = 64;
    os::Map data;
    Item *items{};
    Shared pending;
    long pid{};
    unsigned cursor{};
    U64 started{}, frame = 1;
    const Raster *lookup(const Source &file);
    bool collect();
    void stop();
    ~Images() { stop(); }
};
} // namespace files
