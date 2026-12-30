// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"

namespace files {
// Read only into caller-owned scratch space. The TAR reader sees data
// only once the complete compressed stream has passed its integrity checks.
// 7z and XZ use the same reversible, size-preserving transforms.
struct StreamFilter {
    unsigned kind{};
    U32 origin{};
    bool configure(U64 id, const Byte *props, size_t size);
    bool apply(Byte *data, size_t n, const Channel &job) const;
};
bool unpack_deflate(const Byte *input, size_t size, Byte *output, size_t length,
                    const Channel &job);
bool unpack_bzip(const Byte *source, size_t bytes, Byte *out, size_t capacity, size_t &used,
                 const Channel &channel);
bool unpack_zip_lzma(const Byte *source, size_t bytes, Byte *out, size_t length, bool marker,
                     const Channel &channel);
bool unpack_raw_lzma(const Byte *source, size_t bytes, Byte *out, size_t length,
                     const Byte *properties, size_t count, const Channel &channel);
bool unpack_ppmd(const Byte *input, size_t bytes, Byte *out, size_t length, const Byte *properties,
                 const Channel &job);
bool unpack_lz4(const Byte *input, size_t bytes, Byte *out, size_t capacity, size_t &used,
                const Channel &job);
bool unpack_zstd(const Byte *input, size_t bytes, Byte *out, size_t capacity, size_t &used,
                 const Channel &job);
bool unpack_xz(const Byte *source, size_t bytes, Byte *out, size_t capacity, size_t &used,
               const Channel &channel);
} // namespace files
