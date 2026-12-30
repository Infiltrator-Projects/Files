// SPDX-License-Identifier: GPL-3.0-or-later
#include "compressed.hpp"
namespace files {
namespace {
U32 word(const Byte *p, bool big = false) {
    U32 v = 0;
    for (unsigned i = 0; i < 4; ++i) v = (v << 8) | p[big ? i : 3 - i];
    return v;
}
void store(Byte *p, U32 v, bool big = false) {
    for (unsigned i = 0; i < 4; ++i, v >>= 8) p[big ? 3 - i : i] = Byte(v);
}
U32 extend(U32 value, unsigned bits) {
    U32 sign = 1u << (bits - 1);
    return ((value & (2 * sign - 1)) ^ sign) - sign;
}
// x86 BCJ limits translated offsets to signed 25-bit displacements.
// Track overlapping branch candidates whose sign bytes must remain unambiguous.
bool x86(Byte *p, size_t n, U32 origin, const Channel &job) {
    auto sign_byte = [](Byte b) { return b == 0 || b == 255; };
    unsigned pending = 0;
    for (size_t i = 0; i + 5 <= n; ++i) {
        if (!(i & 0xffff) && job.cancelled()) return false;
        if ((p[i] & 0xfe) != 0xe8) {
            pending = (pending << 1) & 7;
            continue;
        }
        unsigned overlap = pending == 1 ? 1 : pending == 2 ? 2 : pending == 4 ? 3 : 0;
        if (!sign_byte(p[i + 4]) || (pending && (!overlap || sign_byte(p[i + 4 - overlap])))) {
            pending = ((pending << 1) | 1) & 7;
            continue;
        }
        U32 address = origin + U32(i) + 5;
        U32 relative = word(p + i + 1) - address;
        if (overlap && sign_byte(Byte(relative >> (24 - 8 * overlap))))
            relative = (relative ^ (0xffffffffu >> (8 * overlap))) - address;
        store(p + i + 1, extend(relative, 25));
        pending = 0;
        i += 4;
    }
    return !job.cancelled();
}
// IA-64 bundles contain a five-bit template and three 41-bit slots.
void bundle(Byte *p, U32 at) {
    unsigned t = p[0] & 31;
    constexpr unsigned slots[] = {0, 0, 0, 0, 0, 0, 0, 0, 4, 6, 0, 7, 4, 0, 4, 0};
    unsigned mask = slots[t / 2];
    for (unsigned i = 0; i < 3; ++i) {
        if (!(mask & (1u << i))) continue;
        unsigned pos = 5 + 41 * i, shift = pos % 8;
        Byte *q = p + pos / 8;
        U64 window{};
        for (unsigned j = 0; j < 6; ++j) window |= U64(q[j]) << (8 * j);
        U64 slot = window >> shift;
        if (((slot >> 37) & 15) != 5 || ((slot >> 9) & 7)) continue;
        U32 addr = (U32(slot >> 13) & 0xfffff) | ((U32(slot >> 36) & 1) << 20);
        addr -= at >> 4;
        U64 field = (U64(0xfffff) << 13) | (1ULL << 36);
        window &= ~(field << shift);
        window |= ((U64(addr & 0xfffff) << 13) | (U64((addr >> 20) & 1) << 36)) << shift;
        for (unsigned j = 0; j < 6; ++j) q[j] = Byte(window >> (8 * j));
    }
}
} // namespace
bool StreamFilter::configure(U64 id, const Byte *props, size_t size) {
    if (id < 3 || id > 10) return false;
    kind = unsigned(id);
    if (kind == 3) {
        if (size != 1) return false;
        origin = 1u + props[0];
        return true;
    }
    if (size && size != 4) return false;
    origin = size ? word(props) : 0;
    unsigned alignment = kind == 4 ? 1 : kind == 6 ? 16 : kind == 8 ? 2 : 4;
    return !(origin % alignment);
}
bool StreamFilter::apply(Byte *data, size_t n, const Channel &job) const {
    if (kind == 3) {
        for (size_t i = origin; i < n; ++i) {
            if (!(i & 0xffff) && job.cancelled()) return false;
            data[i] = Byte(data[i] + data[i - origin]);
        }
        return !job.cancelled();
    }
    if (kind == 4) return x86(data, n, origin, job);
    unsigned step = kind == 6 ? 16 : kind == 8 ? 2 : 4;
    for (size_t i = 0; i + (kind == 6 ? 16 : 4) <= n; i += step) {
        if (!(i & 0xffff) && job.cancelled()) return false;
        Byte *p = data + i;
        U32 at = origin + U32(i);
        switch (kind) {
        case 5: { // PowerPC
            U32 w = word(p, true);
            if ((w & 0xfc000003u) == 0x48000001u)
                store(p, 0x48000001u | ((w - at) & 0x03fffffc), true);
            break;
        }
        case 6:
            bundle(p, at);
            break;
        case 7: // ARM
            if (p[3] == 0xeb) store(p, 0xeb000000u | ((word(p) - ((at + 8) >> 2)) & 0xffffff));
            break;
        case 8: // Thumb
            if ((p[1] & 248) == 240 && (p[3] & 248) == 248) {
                U32 w = ((word(p) & 2047) << 11) | ((word(p) >> 16) & 2047);
                w -= (at + 4) >> 1;
                store(p, 0xf800f000u | ((w & 2047) << 16) | ((w >> 11) & 2047));
                i += 2;
            }
            break;
        case 9: { // SPARC
            U32 w = word(p, true);
            if ((w >> 22) == 0x100 || (w >> 22) == 0x1ff)
                store(p, 0x40000000u | (extend(w - (at >> 2), 23) & 0x3fffffffu), true);
            break;
        }
        case 10: { // AArch64 BL and ADRP
            U32 w = word(p);
            if ((w >> 26) == 0x25)
                store(p, 0x94000000u | ((w - (at >> 2)) & 0x03ffffff));
            else if ((w & 0x9f000000u) == 0x90000000u) {
                U32 page = ((w >> 29) & 3) | ((w >> 3) & 0x1ffffc);
                if (!((page + 0x20000) & 0x1c0000)) {
                    page = extend(page - (at >> 12), 18);
                    store(p, (w & 0x9f00001fu) | ((page & 3) << 29) | ((page & 0x1ffffc) << 3));
                }
            }
            break;
        }
        default:
            return false;
        }
    }
    return !job.cancelled();
}
} // namespace files
