// SPDX-License-Identifier: GPL-3.0-or-later
#include "compressed.hpp"
namespace files {
namespace {
U32 little(const Byte *p) { return U32(p[0]) | U32(p[1]) << 8 | U32(p[2]) << 16 | U32(p[3]) << 24; }
U32 rot(U32 x, unsigned n) { return (x << n) | (x >> (32 - n)); }
// The frame header, block and content checksums all use seed-zero XXH32.
U32 hash32(const Byte *p, size_t n) {
    constexpr U32 a = 2654435761u, b = 2246822519u, c = 3266489917u, d = 668265263u, e = 374761393u;
    U32 h = e;
    const U32 length = U32(n);
    if (n >= 16) {
        U32 lanes[]{a + b, b, 0, 0u - a};
        while (n >= 16) {
            for (auto &lane : lanes) {
                lane = rot(lane + little(p) * b, 13) * a;
                p += 4;
            }
            n -= 16;
        }
        h = rot(lanes[0], 1) + rot(lanes[1], 7) + rot(lanes[2], 12) + rot(lanes[3], 18);
    }
    h += length;
    while (n >= 4) {
        h = rot(h + little(p) * c, 17) * d;
        p += 4;
        n -= 4;
    }
    while (n--) h = rot(h + *p++ * e, 11) * a;
    h = (h ^ (h >> 15)) * b;
    h = (h ^ (h >> 13)) * c;
    return h ^ (h >> 16);
}
bool block(const Byte *p, size_t n, Byte *out, size_t begin, size_t end, size_t &at,
           const Channel &job) {
    const auto *stop = p + n;
    auto extend = [&](size_t &count) {
        if (count != 15) return true;
        while (p < stop) {
            unsigned extra = *p++;
            count += extra;
            if (extra != 255) return true;
        }
        return false;
    };
    while (p < stop) {
        if (job.cancelled()) return false;
        unsigned token = *p++;
        size_t literals = token >> 4, match = token & 15;
        if (!extend(literals) || literals > end - at || literals > size_t(stop - p)) return false;
        __builtin_memcpy(out + at, p, literals);
        p += literals;
        at += literals;
        if (p == stop) return true;
        if (stop - p < 2) return false;
        unsigned back = p[0] + 256 * p[1];
        p += 2;
        if (!back || back > at - begin || !extend(match) || match + 4 > end - at) return false;
        for (size_t i = 0; i < match + 4; ++i, ++at) out[at] = out[at - back];
    }
    return false;
}
} // namespace
bool unpack_lz4(const Byte *p, size_t n, Byte *out, size_t cap, size_t &used, const Channel &job) {
    used = 0;
    bool seen = false;
    const Byte *end = p + n;
    while (p != end) {
        if (job.cancelled() || end - p < 8) return false;
        U32 magic = little(p);
        p += 4;
        if ((magic & ~15u) == 0x184d2a50) {
            U32 skip = little(p);
            p += 4;
            if (skip > size_t(end - p)) return false;
            p += skip;
            continue;
        }
        if (magic != 0x184d2204) return false;
        auto header = p;
        unsigned flags = *p++, descriptor = *p++;
        if ((flags & 0xc3) != 0x40 || (descriptor & 0x8f) || descriptor < 0x40) return false;
        size_t max_block = size_t(1) << (8 + (descriptor >> 4) * 2);
        U64 expected = 0;
        if (flags & 8) {
            if (end - p < 9) return false;
            expected = little(p) | (U64(little(p + 4)) << 32);
            p += 8;
            if (expected > cap - used) return false;
        }
        if (*p != Byte(hash32(header, p - header) >> 8)) return false;
        ++p;
        auto base = used;
        auto bound = (flags & 8) ? base + size_t(expected) : cap;
        for (;;) {
            if (end - p < 4 || job.cancelled()) return false;
            U32 word = little(p);
            p += 4;
            if (!word) break;
            size_t bytes = word & 0x7fffffffu;
            if (bytes > max_block || bytes > size_t(end - p)) return false;
            const Byte *data = p;
            p += bytes;
            if (flags & 16) {
                if (end - p < 4 || little(p) != hash32(data, bytes)) return false;
                p += 4;
            }
            if (word >> 31) {
                if (bytes > bound - used) return false;
                __builtin_memcpy(out + used, data, bytes);
                used += bytes;
            } else if (!block(data, bytes, out, (flags & 32) ? used : base,
                              min(bound, used + max_block), used, job))
                return false;
        }
        if ((flags & 8) && used != bound) return false;
        if (flags & 4) {
            if (end - p < 4 || little(p) != hash32(out + base, used - base)) return false;
            p += 4;
        }
        seen = true;
    }
    return seen;
}
} // namespace files
