// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"

namespace files {
// Read only into caller-owned scratch space. The TAR reader sees data
// only once the complete compressed stream has passed its integrity checks.
bool unpack_bzip(const Byte *source, size_t bytes, Byte *out, size_t capacity, size_t &used,
                 const Channel &channel);
bool unpack_zip_lzma(const Byte *source, size_t bytes, Byte *out, size_t length, bool marker,
                     const Channel &channel);
bool unpack_raw_lzma(const Byte *source, size_t bytes, Byte *out, size_t length,
                     const Byte *properties, size_t count, const Channel &channel);
bool unpack_zstd(const Byte *input, size_t bytes, Byte *out, size_t capacity, size_t &used,
                 const Channel &job);
bool unpack_xz(const Byte *source, size_t bytes, Byte *out, size_t capacity, size_t &used,
               const Channel &channel);
} // namespace files
