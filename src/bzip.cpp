// SPDX-License-Identifier: GPL-3.0-or-later
#include "compressed.hpp"

namespace files {
namespace {
struct BitInput {
    const Byte *next, *end;
    U64 buffer{};
    unsigned available{};
    bool good = true;
    U32 get(unsigned width) {
        while (available < width) {
            if (next == end) {
                good = false;
                return 0;
            }
            buffer = (buffer << 8) | *next++;
            available += 8;
        }
        available -= width;
        return U32((buffer >> available) & ((U64(1) << width) - 1));
    }
};

// Canonical code intervals by length. The transmitted table describes
// symbols in alphabet order, with lengths encoded relative to the last.
struct Prefix {
    unsigned start[21]{}, offset[21]{}, count[21]{}, symbols[258]{};
    bool read(BitInput &in, unsigned n) {
        unsigned width = in.get(5);
        Byte lengths[258]{};
        for (unsigned i = 0; i < n; ++i) {
            for (;;) {
                if (!width || width > 20) return false;
                if (!in.get(1)) break;
                if (in.get(1))
                    --width;
                else
                    ++width;
            }
            lengths[i] = Byte(width);
            ++count[width];
        }
        unsigned at = 0;
        for (unsigned k = 1; k <= 20; ++k) {
            offset[k] = at;
            start[k] = (start[k - 1] + count[k - 1]) << 1;
            if (start[k] + count[k] > (1u << k)) return false;
            for (unsigned i = 0; i < n; ++i)
                if (lengths[i] == k) symbols[at++] = i;
        }
        return in.good && at == n;
    }
    unsigned decode(BitInput &in) const {
        unsigned code = 0;
        for (unsigned k = 1; k <= 20; ++k) {
            code = code * 2 + in.get(1);
            if (code - start[k] < count[k]) return symbols[offset[k] + code - start[k]];
        }
        in.good = false;
        return 0;
    }
};
Byte front(Byte *list, unsigned n) {
    Byte value = list[n];
    while (n) {
        list[n] = list[n - 1];
        --n;
    }
    list[0] = value;
    return value;
}
struct Checks {
    U32 values[256]{};
    constexpr Checks() {
        for (unsigned i = 0; i < 256; ++i) {
            U32 value = i << 24;
            for (unsigned j = 0; j < 8; ++j)
                value = (value << 1) ^ ((value >> 31) ? 0x04c11db7u : 0);
            values[i] = value;
        }
    }
};
constexpr Checks checks{};

struct BlockReader {
    BitInput in;
    U32 *rows;
    unsigned limit;
    Byte *out;
    size_t capacity;
    size_t &used;
    const Channel &channel;
    bool block(U32 expected) {
        if (in.get(1)) return false; // historic randomised blocks
        unsigned original = in.get(24);
        unsigned ranges = in.get(16), alphabet = 0;
        Byte letters[256]{};
        for (unsigned i = 0; i < 16; ++i)
            if (ranges & (0x8000u >> i)) {
                unsigned mask = in.get(16);
                for (unsigned j = 0; j < 16; ++j)
                    if (mask & (0x8000u >> j)) letters[alphabet++] = Byte(i * 16 + j);
            }
        unsigned groups = in.get(3), selectors = in.get(15);
        Byte order[6]{0, 1, 2, 3, 4, 5}, choice[18002]{};
        if (!alphabet || groups < 2 || groups > 6 || !selectors || selectors > sizeof choice)
            return false;
        for (unsigned i = 0; i < selectors; ++i) {
            unsigned k = 0;
            while (in.get(1))
                if (++k >= groups) return false;
            choice[i] = front(order, k);
        }
        Prefix table[6]{};
        for (unsigned k = 0; k < groups; ++k)
            if (!table[k].read(in, alphabet + 2)) return false;

        // Two run symbols encode a variable-length repetition of the
        // first element of the move-to-front alphabet.
        unsigned weight = 1, count = 0, hist[256]{};
        for (unsigned i = 0;; ++i) {
            if (i / 50 >= selectors || (!(i & 16383) && channel.cancelled())) return false;
            unsigned token = table[choice[i / 50]].decode(in);
            if (!in.good) return false;
            if (token == alphabet + 1) break;
            unsigned repeat = 1;
            if (token < 2) {
                repeat = (token + 1) * weight;
                weight *= 2;
            } else {
                front(letters, token - 1);
                weight = 1;
            }
            if (repeat > limit - count) return false;
            hist[letters[0]] += repeat;
            while (repeat--) rows[count++] = letters[0];
        }
        if (original >= count) return false;
        unsigned position = 0;
        for (auto &n : hist) {
            unsigned occurrences = n;
            n = position;
            position += occurrences;
        }
        // Stable inverse Burrows-Wheeler permutation. Preserve the byte in
        // the low bits and store the next row in the remaining 24 bits.
        for (unsigned i = 0; i < count; ++i) rows[hist[Byte(rows[i])]++] |= i << 8;
        unsigned cursor = original, run = 0;
        Byte previous = 0;
        U32 crc = ~0u;
        for (unsigned i = 0; i < count; ++i) {
            if (!(i & 4095) && channel.cancelled()) return false;
            cursor = rows[cursor] >> 8;
            Byte letter = Byte(rows[cursor]);
            unsigned repeat = 1;
            if (run == 4) {
                repeat = letter;
                letter = previous;
                run = 0;
            } else {
                run = previous == letter ? run + 1 : 1;
                previous = letter;
            }
            if (repeat > capacity - used) return false;
            while (repeat--) {
                out[used++] = letter;
                crc = (crc << 8) ^ checks.values[Byte((crc >> 24) ^ letter)];
            }
        }
        return run != 4 && ~crc == expected;
    }
    bool stream() {
        U32 compound = 0;
        for (;;) {
            unsigned head = in.get(24), tail = in.get(24);
            U32 crc = in.get(32);
            if (!in.good || channel.cancelled()) return false;
            if (head == 0x177245 && tail == 0x385090)
                return crc == compound && in.next == in.end && !in.get(in.available);
            if (head != 0x314159 || tail != 0x265359 || !block(crc)) return false;
            compound = ((compound << 1) | (compound >> 31)) ^ crc;
        }
    }
};
} // namespace

bool unpack_bzip(const Byte *source, size_t bytes, Byte *out, size_t capacity, size_t &used,
                 const Channel &channel) {
    used = 0;
    if (bytes < 14 || __builtin_memcmp(source, "BZh", 3) || source[3] < '1' || source[3] > '9')
        return false;
    unsigned limit = unsigned(source[3] - '0') * 100000;
    os::Map workspace(limit * sizeof(U32));
    if (!workspace.p) return false;
    BlockReader reader{{source + 4, source + bytes},
                       reinterpret_cast<U32 *>(workspace.p),
                       limit,
                       out,
                       capacity,
                       used,
                       channel};
    return reader.stream();
}
} // namespace files
