// SPDX-License-Identifier: GPL-3.0-or-later
#include "compressed.hpp"

namespace files {
namespace {
// XZ blocks use LZMA2 with up to three preprocessing filters. Read the index
// first so each block gets exact input and output bounds before decoding.
struct Input {
    const Byte *data;
    size_t left;
    bool good = true;
    Byte get() {
        if (!left) {
            good = false;
            return 0;
        }
        --left;
        return *data++;
    }
    unsigned big16() {
        unsigned high = get();
        return high * 256 + get();
    }
    U64 number() {
        U64 result = 0;
        for (unsigned shift = 0; shift <= 56; shift += 7) {
            auto b = get();
            if (shift && !b) good = false;
            result |= U64(b & 127) << shift;
            if (!(b & 128)) return result;
        }
        good = false;
        return 0;
    }
    bool padding() {
        while (left)
            if (get()) return false;
        return good;
    }
};

using Chance = U16;
struct Range {
    Input input;
    U32 span = ~0u, code{};
    bool open() {
        if (input.get()) return false;
        for (unsigned i = 0; i < 4; ++i) code = (code << 8) | input.get();
        return input.good && code < span;
    }
    void normalise() {
        if (span < (1u << 24)) {
            span <<= 8;
            code = (code << 8) | input.get();
        }
    }
    unsigned bit(Chance &p) {
        U32 cut = (span >> 11) * p;
        unsigned result = code >= cut;
        if (result) {
            code -= cut;
            span -= cut;
            p -= p >> 5;
        } else {
            span = cut;
            p += U16((2048 - p) >> 5);
        }
        normalise();
        return result;
    }
    unsigned direct(unsigned width) {
        unsigned value = 0;
        while (width--) {
            span >>= 1;
            unsigned b = code >= span;
            if (b) code -= span;
            value = (value << 1) | b;
            normalise();
        }
        return value;
    }
    unsigned tree(Chance *p, unsigned width) {
        unsigned n = 1;
        for (unsigned i = 0; i < width; ++i) n = n * 2 + bit(p[n]);
        return n - (1u << width);
    }
    unsigned reverse(Chance *p, unsigned width) {
        unsigned n = 1, result = 0;
        for (unsigned i = 0; i < width; ++i) {
            unsigned b = bit(p[n]);
            n = n * 2 + b;
            result |= b << i;
        }
        return result;
    }
};

template <size_t N> void initialise(Chance (&entries)[N]) {
    for (auto &p : entries) p = 1024;
}
struct Lengths {
    Chance low[16][8], middle[16][8], high[256], choice[2];
    void reset() {
        for (auto &row : low) initialise(row);
        for (auto &row : middle) initialise(row);
        initialise(high);
        initialise(choice);
    }
    unsigned decode(Range &r, unsigned position) {
        if (!r.bit(choice[0])) return r.tree(low[position], 3) + 2;
        if (!r.bit(choice[1])) return r.tree(middle[position], 3) + 10;
        return r.tree(high, 8) + 18;
    }
};

struct Dictionary {
    Byte *out;
    size_t capacity, bound;
    const Channel &channel;
    size_t used{}, origin{};
    unsigned lc{}, lp{}, pb{}, state{}, distance[4]{};
    Chance match[12][16], repeat[12], first[12], second[12], third[12], longer[12][16];
    Chance slots[4][64], special[10][32], align[16], literal[16][768];
    Lengths normal_length, repeat_length;
    Dictionary(Byte *target, size_t limit, size_t window, const Channel &job)
        : out(target), capacity(limit), bound(window), channel(job) {}
    void reset() {
        state = 0;
        for (auto &d : distance) d = 1;
        for (auto &row : match) initialise(row);
        for (auto &row : longer) initialise(row);
        for (auto &row : slots) initialise(row);
        for (auto &row : special) initialise(row);
        for (unsigned i = 0; i < (1u << (lc + lp)); ++i) initialise(literal[i]);
        initialise(align);
        initialise(repeat);
        initialise(first);
        initialise(second);
        initialise(third);
        normal_length.reset();
        repeat_length.reset();
    }
    bool properties(Byte value) {
        lc = value % 9;
        lp = (value / 9) % 5;
        pb = value / 45;
        return pb <= 4 && lc + lp <= 4;
    }
    bool byte(Range &r, unsigned pos) {
        unsigned previous = pos ? out[used - 1] : 0;
        unsigned context = ((pos & ((1u << lp) - 1)) << lc) + (previous >> (8 - lc));
        auto *p = literal[context];
        unsigned n = 1;
        if (state >= 7) {
            if (distance[0] > pos) return false;
            Byte predicted = out[used - distance[0]];
            while (n < 256) {
                unsigned expected = predicted >> 7;
                predicted <<= 1;
                unsigned b = r.bit(p[256 + 256 * expected + n]);
                n = 2 * n + b;
                if (b != expected) break;
            }
        }
        while (n < 256) n = n * 2 + r.bit(p[n]);
        out[used++] = Byte(n);
        state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
        return true;
    }
    unsigned new_distance(Range &r, unsigned length) {
        unsigned slot = r.tree(slots[min(3u, length - 2)], 6);
        if (slot < 4) return slot + 1;
        unsigned width = (slot >> 1) - 1;
        unsigned value = (2u + (slot & 1u)) << width;
        if (slot < 14)
            value += r.reverse(special[slot - 4], width);
        else {
            value += r.direct(width - 4) << 4;
            value += r.reverse(align, 4);
        }
        return value + 1;
    }
    bool chunk(Input input, size_t end, bool marker = false) {
        Range r{input};
        if (!r.open()) return false;
        unsigned steps = 0;
        while (used < end || marker) {
            if (!r.input.good || (!(steps++ & 8191) && channel.cancelled())) return false;
            unsigned pos = unsigned(used - origin);
            unsigned slot = pos & ((1u << pb) - 1);
            if (!r.bit(match[state][slot])) {
                if (used == end || !byte(r, pos)) return false;
                continue;
            }
            unsigned length;
            if (!r.bit(repeat[state])) {
                length = normal_length.decode(r, slot);
                state = state < 7 ? 7 : 10;
                for (unsigned i = 3; i; --i) distance[i] = distance[i - 1];
                distance[0] = new_distance(r, length);
                // ZIP method 14 can signal the end with the reserved distance.
                // The indicated length and the range stream must also agree.
                if (marker && !distance[0])
                    return length == 2 && used == end && r.input.good && !r.input.left && !r.code;
            } else {
                unsigned index = 0;
                if (r.bit(first[state]))
                    index = !r.bit(second[state]) ? 1 : 2 + r.bit(third[state]);
                if (!index && !r.bit(longer[state][slot])) {
                    length = 1;
                    state = state < 7 ? 9 : 11;
                } else {
                    unsigned d = distance[index];
                    while (index) {
                        distance[index] = distance[index - 1];
                        --index;
                    }
                    distance[0] = d;
                    length = repeat_length.decode(r, slot);
                    state = state < 7 ? 8 : 11;
                }
            }
            unsigned back = distance[0];
            if (!back || back > pos || back > bound || length > end - used) return false;
            while (length--) {
                out[used] = out[used - back];
                ++used;
            }
        }
        return r.input.good && !r.input.left && !r.code;
    }
    bool decode(Input source) {
        bool need_dictionary = true, need_properties = true, need_state = true;
        while (source.left) {
            if (channel.cancelled()) return false;
            unsigned control = source.get();
            if (!control) return !source.left && used == capacity;
            if (control == 1 || control >= 224) {
                origin = used;
                need_state = true;
                need_dictionary = false;
                need_properties = true;
            }
            if (need_dictionary || (control > 2 && control < 128)) return false;
            size_t size = source.big16() + 1;
            if (control >= 128) size += (control & 31) << 16;
            if (!source.good || size > capacity - used) return false;
            if (control <= 2) {
                if (size > source.left) return false;
                __builtin_memcpy(out + used, source.data, size);
                source.data += size;
                source.left -= size;
                // LZMA2 control 2 copies bytes without disturbing a live
                // probability model. A new dictionary still needs properties.
                used += size;
                continue;
            }
            size_t packed = source.big16() + 1;
            if (control >= 192) {
                if (!properties(source.get())) return false;
                need_properties = false;
            }
            if (need_properties || !source.good || packed > source.left) return false;
            if (control >= 160) {
                reset();
                need_state = false;
            }
            if (need_state || !chunk({source.data, packed}, used + size)) return false;
            source.data += packed;
            source.left -= packed;
        }
        return false;
    }
};

template <class T, T polynomial> struct Crc {
    T table[256]{};
    constexpr Crc() {
        for (unsigned i = 0; i < 256; ++i) {
            T c = i;
            for (unsigned k = 0; k < 8; ++k) c = (c >> 1) ^ ((c & 1) ? polynomial : 0);
            table[i] = c;
        }
    }
    bool verify(const Byte *data, size_t n, const Byte *expected, const Channel &channel) const {
        T value = ~T(0);
        for (size_t i = 0; i < n; ++i) {
            if (!(i & 65535) && channel.cancelled()) return false;
            value = (value >> 8) ^ table[Byte(value ^ data[i])];
        }
        value = ~value;
        for (size_t i = 0; i < sizeof(T); ++i)
            if (expected[i] != Byte(value >> (8 * i))) return false;
        return true;
    }
};
constexpr Crc<U32, 0xedb88320u> crc32{};
constexpr Crc<U64, 0xc96c5795d7870f42ULL> crc64{};

bool read_block(const Byte *data, size_t size, unsigned check, Byte *out, size_t length,
                const Channel &channel) {
    size_t header = (unsigned(data[0]) + 1) * 4;
    if (header < 8 || header + check >= size ||
        !crc32.verify(data, header - 4, data + header - 4, channel))
        return false;
    const size_t packed = size - header - check;
    Input fields{data + 1, header - 5};
    unsigned flags = fields.get();
    if ((flags & 60) || ((flags & 64) && fields.number() != packed) ||
        ((flags & 128) && fields.number() != length))
        return false;
    StreamFilter filters[3]{};
    unsigned count = flags & 3;
    for (unsigned i = 0; i < count; ++i) {
        auto id = fields.number(), n = fields.number();
        if (!fields.good || n > fields.left || !filters[i].configure(id, fields.data, n))
            return false;
        fields.data += n;
        fields.left -= n;
    }
    if (fields.number() != 33 || fields.number() != 1) return false;
    unsigned property = fields.get();
    if (property > 40 || !fields.padding()) return false;
    size_t bound =
        property == 40 ? size_t(0xffffffffu) : size_t(2 + (property & 1)) << (11 + property / 2);
    Dictionary decoder(out, length, bound, channel);
    if (!decoder.decode({data + header, packed})) return false;
    while (count)
        if (!filters[--count].apply(out, length, channel)) return false;
    const Byte *trailer = data + header + packed;
    for (size_t padding = (4 - (packed & 3)) & 3; padding; --padding)
        if (*trailer++) return false;
    if (check == 8) return crc64.verify(out, length, trailer, channel);
    return !check || crc32.verify(out, length, trailer, channel);
}
} // namespace

bool unpack_zip_lzma(const Byte *source, size_t bytes, Byte *out, size_t length, bool marker,
                     const Channel &channel) {
    if (bytes < 14 || source[2] != 5 || source[3]) return false;
    size_t bound = 0;
    for (unsigned i = 9; i > 5; --i) bound = bound * 256 + source[i - 1];
    Dictionary decoder(out, length, max(size_t(4096), bound), channel);
    if (!decoder.properties(source[4])) return false;
    decoder.reset();
    return decoder.chunk({source + 9, bytes - 9}, length, marker);
}

bool unpack_raw_lzma(const Byte *source, size_t bytes, Byte *out, size_t length, const Byte *props,
                     size_t count, const Channel &channel) {
    if (count == 1) {
        unsigned property = props[0];
        if (property > 40) return false;
        size_t bound =
            property == 40 ? 0xffffffffu : size_t(2 + (property & 1)) << (11 + property / 2);
        Dictionary decoder(out, length, bound, channel);
        return decoder.decode({source, bytes});
    }
    if (count != 5) return false;
    size_t bound = 0;
    for (unsigned i = 5; i > 1; --i) bound = bound * 256 + props[i - 1];
    for (bool marker : {false, true}) {
        Dictionary decoder(out, length, max<size_t>(bound, 4096), channel);
        if (!decoder.properties(props[0])) return false;
        decoder.reset();
        if (decoder.chunk({source, bytes}, length, marker)) return true;
        if (channel.cancelled()) return false;
    }
    return false;
}
bool unpack_xz(const Byte *source, size_t bytes, Byte *out, size_t capacity, size_t &used,
               const Channel &channel) {
    used = 0;
    if (bytes % 4) return false;
    while (bytes >= 32 && !source[bytes - 1] && !source[bytes - 2] && !source[bytes - 3] &&
           !source[bytes - 4])
        bytes -= 4;
    if (bytes < 32 ||
        __builtin_memcmp(source,
                         "\xfd"
                         "7zXZ\0",
                         6) ||
        source[6] || !crc32.verify(source + 6, 2, source + 8, channel))
        return false;
    const auto *footer = source + bytes - 12;
    if (footer[10] != 'Y' || footer[11] != 'Z' || footer[8] || footer[9] != source[7] ||
        !crc32.verify(footer + 4, 6, footer, channel))
        return false;
    if (source[7] != 0 && source[7] != 1 && source[7] != 4) return false;
    unsigned check = source[7] == 4 ? 8 : 4 * source[7];
    size_t backwards = 0;
    for (unsigned i = 8; i > 4; --i) backwards = (backwards << 8) | footer[i - 1];
    size_t index_size = (backwards + 1) * 4;
    if (index_size < 8 || index_size > bytes - 24) return false;
    const Byte *index_start = footer - index_size;
    if (!crc32.verify(index_start, index_size - 4, footer - 4, channel)) return false;
    Input index{index_start, index_size - 4};
    if (index.get()) return false;
    U64 count = index.number();
    if (!index.good || !count || count > 50000) return false;
    const Byte *block = source + 12;
    for (U64 i = 0; i < count; ++i) {
        size_t size = index.number();
        size_t length = index.number();
        size_t padded = (size + 3) & ~size_t(3);
        if (!index.good || size < 8 || padded > size_t(index_start - block) ||
            length > capacity - used || channel.cancelled() ||
            !read_block(block, size, check, out + used, length, channel))
            return false;
        block += padded;
        used += length;
    }
    return block == index_start && index.left < 4 && index.padding();
}
} // namespace files
