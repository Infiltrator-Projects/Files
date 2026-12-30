// SPDX-License-Identifier: GPL-3.0-or-later
#include "compressed.hpp"
namespace files {
namespace {
// RFC 8878. Entropy descriptions are little-endian forward bit strings.
// Literal and sequence payloads start at the high marker in the last byte.
unsigned log2_floor(U32 x) { return 31u - unsigned(__builtin_clz(x)); }
struct Bytes {
    const Byte *p;
    size_t left;
    bool ok = true;
    const Byte *take(size_t n) {
        if (!ok || n > left) {
            ok = false;
            return nullptr;
        }
        auto data = p;
        p += n;
        left -= n;
        return data;
    }
    U64 read(unsigned n) {
        auto data = take(n);
        U64 result = 0;
        if (data)
            while (n) result = (result << 8) | data[--n];
        return result;
    }
};
struct Bits {
    const Byte *p;
    size_t limit, at{};
    bool ok = true;
    U32 extract(size_t start, unsigned n) const {
        if (!n) return 0;
        U64 data = 0;
        for (unsigned j = 0; j < (n + (start & 7) + 7) / 8; ++j)
            data |= U64(p[start / 8 + j]) << (8 * j);
        return U32((data >> (start & 7)) & ((U64(1) << n) - 1));
    }
    unsigned forward(unsigned n) {
        if (n > 31 || n > limit - at) {
            ok = false;
            return 0;
        }
        auto v = extract(at, n);
        at += n;
        return v;
    }
    bool reverse() {
        if (!limit || !p[limit / 8 - 1]) return false;
        at = limit - 8 + log2_floor(p[limit / 8 - 1]);
        return true;
    }
    U32 pop(unsigned n) {
        if (n > 31 || n > at) {
            ok = false;
            return 0;
        }
        at -= n;
        return extract(at, n);
    }
};
struct Table {
    struct State {
        unsigned value, bits, base;
    };
    State items[512]{};
    unsigned log{};
    bool ready{};
    bool build(const int *freq, unsigned count, unsigned accuracy) {
        if (accuracy > 9 || !accuracy || !count || count > 256) return false;
        unsigned size = 1u << accuracy, low = size, step = size / 2 + size / 8 + 3, at = 0;
        unsigned next[256]{}, sum = 0;
        for (unsigned i = 0; i < count; ++i) {
            if (freq[i] < -1) return false;
            if (freq[i] < 0) {
                if (!low) return false;
                items[--low].value = i;
                next[i] = 1;
            } else
                next[i] = freq[i];
            sum += next[i];
        }
        if (sum != size) return false;
        for (unsigned i = 0; i < count; ++i)
            for (int n = 0; n < freq[i]; ++n) {
                items[at].value = i;
                do at = (at + step) & (size - 1);
                while (at >= low);
            }
        if (at) return false;
        for (unsigned i = 0; i < size; ++i) {
            auto &entry = items[i];
            unsigned base = next[entry.value]++;
            if (!base || base >= 2 * size) return false;
            entry.bits = accuracy - log2_floor(base);
            entry.base = (base << entry.bits) - size;
        }
        log = accuracy;
        ready = true;
        return true;
    }
    bool description(Bytes &input, unsigned count, unsigned maximum) {
        Bits bits{input.p, input.left * 8};
        unsigned accuracy = bits.forward(4) + 5;
        if (accuracy > maximum) return false;
        unsigned remain = (1u << accuracy) + 1, used = 0;
        int frequencies[256]{};
        while (remain > 1 && bits.ok && used < count) {
            auto width = log2_floor(remain);
            unsigned half = 1u << width, cutoff = 2 * half - 1 - remain;
            unsigned value = bits.forward(width);
            if (value >= cutoff && bits.forward(1)) value += half - cutoff;
            if (value > remain) return false;
            frequencies[used++] = int(value) - 1;
            remain -= value ? value - 1 : 1;
            if (value == 1) {
                unsigned repeat;
                do {
                    repeat = bits.forward(2);
                    if (repeat > count - used) return false;
                    used += repeat;
                } while (repeat == 3);
            }
        }
        return bits.ok && remain == 1 && input.take((bits.at + 7) / 8) &&
               build(frequencies, used, accuracy);
    }
    bool prepare(Bytes &in, unsigned mode, const int *defaults, unsigned count, unsigned accuracy,
                 unsigned max_count, unsigned max_accuracy) {
        if (mode == 0) return build(defaults, count, accuracy);
        if (mode == 2) return description(in, max_count, max_accuracy);
        if (mode == 3) return ready;
        auto symbol = in.read(1);
        if (!in.ok || symbol >= max_count) return false;
        items[0] = {unsigned(symbol), 0, 0};
        log = 0;
        ready = true;
        return true;
    }
};
struct Huffman {
    struct Code {
        Byte symbol, bits;
    } codes[2048]{};
    unsigned width{};
    bool tree(Bytes &in) {
        Byte weights[256]{};
        unsigned n = 0;
        auto header = in.read(1);
        if (header >= 128) {
            n = header - 127;
            auto p = in.take((n + 1) / 2);
            if (!p) return false;
            for (unsigned i = 0; i < n; ++i) weights[i] = (p[i / 2] >> ((i % 2) ? 0 : 4)) & 15;
        } else {
            auto p = in.take(header);
            if (!p) return false;
            Bytes encoded{p, size_t(header)};
            Table fse;
            if (!fse.description(encoded, 12, 6)) return false;
            Bits stream{encoded.p, encoded.left * 8};
            if (!stream.reverse()) return false;
            unsigned states[]{stream.pop(fse.log), stream.pop(fse.log)};
            if (!stream.ok) return false;
            for (unsigned turn = 0;; turn ^= 1) {
                if (n >= 255) return false;
                auto &state = states[turn];
                auto item = fse.items[state];
                weights[n++] = item.value;
                if (stream.at < item.bits) {
                    if (n >= 255) return false;
                    weights[n++] = fse.items[states[1 - turn]].value;
                    break;
                }
                state = item.base + stream.pop(item.bits);
            }
        }
        unsigned sum = 0;
        for (unsigned i = 0; i < n; ++i) {
            auto weight = weights[i];
            if (weight > 11) return false;
            if (weight) sum += 1u << (weight - 1);
        }
        if (!sum || sum >= 2048) return false;
        width = log2_floor(sum) + 1;
        auto missing = (1u << width) - sum;
        if (missing & (missing - 1)) return false;
        weights[n++] = log2_floor(missing) + 1;
        unsigned slot = 0;
        for (unsigned weight = 1; weight <= width; ++weight)
            for (unsigned i = 0; i < n; ++i)
                if (weights[i] == weight)
                    for (unsigned k = 0; k < (1u << (weight - 1)); ++k)
                        codes[slot++] = {Byte(i), Byte(width + 1 - weight)};
        return slot == (1u << width);
    }
    bool decode(const Byte *data, size_t bytes, Byte *out, unsigned length) const {
        Bits stream{data, bytes * 8};
        if (!width || !stream.reverse()) return false;
        while (length--) {
            unsigned n = min<size_t>(stream.at, width);
            auto item = codes[stream.extract(stream.at - n, n) << (width - n)];
            if (!item.bits || item.bits > stream.at) return false;
            stream.at -= item.bits;
            *out++ = item.symbol;
        }
        return !stream.at;
    }
};
constexpr int literal_freq[] = {4, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1,  1,  2,  2,
                                2, 2, 2, 2, 2, 2, 2, 3, 2, 1, 1, 1, 1, 1, -1, -1, -1, -1};
constexpr int match_freq[] = {1, 4, 3, 2, 2, 2, 2, 2, 2, 1, 1,  1,  1,  1,  1,  1,  1, 1,
                              1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  1,  1,  1,  1,  1,  1, 1,
                              1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1};
constexpr int offset_freq[] = {1, 1, 1, 1, 1, 1, 2, 2, 2, 1,  1,  1,  1,  1, 1,
                               1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1};
constexpr unsigned ll_bits[] = {1, 1, 1, 1, 2, 2, 3, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
constexpr unsigned ml_bits[] = {1, 1, 1, 1,  2,  2,  3,  3,  4,  4, 5,
                                7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
unsigned length_code(Bits &stream, unsigned code, bool match) {
    unsigned start = match ? 32 : 16;
    if (code < start) return code + (match ? 3 : 0);
    auto extra = match ? ml_bits : ll_bits;
    unsigned base = match ? 35 : 16;
    for (unsigned i = 0; i < code - start; ++i) base += 1u << extra[i];
    return base + stream.pop(extra[code - start]);
}
struct Frame {
    Table literals{}, offsets{}, matches{};
    Huffman huffman{};
    unsigned previous[3]{1, 4, 8};
    Byte raw[131072];
    unsigned available{};
    bool literal_block(Bytes &in) {
        unsigned first = in.read(1), kind = first & 3, form = (first >> 2) & 3;
        if (kind < 2) {
            unsigned size =
                (form & 1) ? (first >> 4) + unsigned(in.read(form == 1 ? 1 : 2) << 4) : first >> 3;
            if (!in.ok || size > sizeof raw) return false;
            available = size;
            if (!kind) {
                auto p = in.take(size);
                if (!p) return false;
                __builtin_memcpy(raw, p, size);
            } else
                __builtin_memset(raw, in.read(1), size);
            return in.ok;
        }
        unsigned bits = form < 2 ? 10 : form == 2 ? 14 : 18;
        U64 sizes = (first >> 4) | (in.read((bits * 2 - 4) / 8) << 4);
        available = sizes & ((1u << bits) - 1);
        auto length = sizes >> bits;
        auto p = in.take(length);
        if (!p || available > sizeof raw) return false;
        Bytes payload{p, length};
        if (kind == 2 && !huffman.tree(payload)) return false;
        if (!form) return huffman.decode(payload.p, payload.left, raw, available);
        unsigned group = (available + 3) / 4;
        if (payload.left < 6 || 3 * group > available) return false;
        unsigned lengths[3]{};
        for (auto &size : lengths) size = payload.read(2);
        for (unsigned i = 0; i < 4; ++i) {
            size_t n = i == 3 ? payload.left : lengths[i];
            auto start = payload.take(n);
            if (!start ||
                !huffman.decode(start, n, raw + i * group, i == 3 ? available - 3 * group : group))
                return false;
        }
        return true;
    }
    bool compressed(Bytes in, Byte *out, size_t &pos, size_t capacity, size_t window) {
        if (!literal_block(in)) return false;
        unsigned count = in.read(1);
        if (count == 255)
            count = 0x7f00 + in.read(2);
        else if (count > 127)
            count = ((count - 128) << 8) + in.read(1);
        unsigned at = 0;
        if (count) {
            unsigned modes = in.read(1);
            if (!in.ok || (modes & 3) ||
                !literals.prepare(in, modes >> 6, literal_freq, 36, 6, 36, 9) ||
                !offsets.prepare(in, (modes >> 4) & 3, offset_freq, 29, 5, 32, 8) ||
                !matches.prepare(in, (modes >> 2) & 3, match_freq, 53, 6, 53, 9))
                return false;
            Bits bits{in.p, in.left * 8};
            if (!bits.reverse()) return false;
            unsigned ll = bits.pop(literals.log), of = bits.pop(offsets.log),
                     ml = bits.pop(matches.log);
            while (count--) {
                auto l = literals.items[ll], o = offsets.items[of], m = matches.items[ml];
                U64 offset = (U64(1) << o.value) + bits.pop(o.value);
                unsigned length = length_code(bits, m.value, true);
                unsigned copy = length_code(bits, l.value, false);
                if (!bits.ok || copy > available - at || copy > capacity - pos) return false;
                __builtin_memcpy(out + pos, raw + at, copy);
                pos += copy;
                at += copy;
                unsigned index = 2;
                if (offset > 3)
                    offset -= 3;
                else {
                    index = unsigned(offset) - 1 + (!copy);
                    offset = index == 3 ? previous[0] - 1 : previous[index];
                }
                if (!offset || offset > pos || offset > window || length > capacity - pos)
                    return false;
                if (index >= 2) previous[2] = previous[1];
                if (index) previous[1] = previous[0];
                previous[0] = offset;
                while (length--) {
                    out[pos] = out[pos - offset];
                    ++pos;
                }
                if (count) {
                    ll = l.base + bits.pop(l.bits);
                    ml = m.base + bits.pop(m.bits);
                    of = o.base + bits.pop(o.bits);
                }
            }
            if (bits.at || !bits.ok) return false;
        } else if (in.left || !in.ok)
            return false;
        if (available - at > capacity - pos) return false;
        __builtin_memcpy(out + pos, raw + at, available - at);
        pos += available - at;
        return true;
    }
};
// Zstandard stores the low 32 bits of the XXH64 content checksum.
U32 content_checksum(const Byte *data, size_t size) {
    constexpr U64 a = 11400714785074694791ULL, b = 14029467366897019727ULL,
                  c = 1609587929392839161ULL, d = 9650029242287828579ULL,
                  e = 2870177450012600261ULL;
    auto rotate = [](U64 x, unsigned n) { return (x << n) | (x >> (64 - n)); };
    auto mix = [&](U64 x, U64 word) { return rotate(x + word * b, 31) * a; };
    Bytes input{data, size};
    U64 h = e;
    if (size >= 32) {
        U64 lanes[]{a + b, b, 0, 0 - a};
        while (input.left >= 32)
            for (auto &lane : lanes) lane = mix(lane, input.read(8));
        h = rotate(lanes[0], 1) + rotate(lanes[1], 7) + rotate(lanes[2], 12) + rotate(lanes[3], 18);
        for (auto lane : lanes) h = (h ^ mix(0, lane)) * a + d;
    }
    h += size;
    while (input.left >= 8) h = rotate(h ^ mix(0, input.read(8)), 27) * a + d;
    if (input.left >= 4) h = rotate(h ^ (input.read(4) * a), 23) * b + c;
    while (input.left) h = rotate(h ^ (input.read(1) * e), 11) * a;
    h = (h ^ (h >> 33)) * b;
    h = (h ^ (h >> 29)) * c;
    return U32(h ^ (h >> 32));
}
} // namespace
bool unpack_zstd(const Byte *input, size_t bytes, Byte *out, size_t capacity, size_t &used,
                 const Channel &job) {
    Bytes in{input, bytes};
    bool decoded = false;
    used = 0;
    while (in.left) {
        auto magic = in.read(4);
        if ((magic & ~15u) == 0x184d2a50) {
            if (!in.take(in.read(4))) return false;
            continue;
        }
        if (magic != 0xfd2fb528) return false;
        unsigned flags = in.read(1);
        if (flags & 8) return false;
        bool single = flags & 32;
        U64 window = 0;
        if (!single) {
            auto spec = in.read(1);
            auto base = U64(1) << (10 + (spec >> 3));
            window = base + (base / 8) * (spec & 7);
        }
        constexpr unsigned dictionary[]{0, 1, 2, 4};
        if (in.read(dictionary[flags & 3])) return false;
        unsigned mode = flags >> 6, field = mode ? (1u << mode) : unsigned(single);
        U64 expected = in.read(field) + (mode == 1 ? 256 : 0);
        if (!in.ok || expected > capacity - used) return false;
        if (single) window = expected;
        size_t max_block = min<U64>(131072, window);
        size_t written = 0, limit = field ? expected : capacity - used;
        Frame decoder;
        bool last = false;
        while (!last) {
            if (job.cancelled()) return false;
            unsigned header = in.read(3), kind = (header >> 1) & 3, n = header >> 3;
            last = header & 1;
            if (!in.ok || kind == 3 || n > max_block) return false;
            auto p = in.take(kind == 1 ? 1 : n);
            if (!p) return false;
            if (kind == 2) {
                if (!decoder.compressed({p, n}, out + used, written,
                                        min(limit, written + max_block), window))
                    return false;
            } else {
                if (n > limit - written) return false;
                if (kind == 1)
                    __builtin_memset(out + used + written, *p, n);
                else
                    __builtin_memcpy(out + used + written, p, n);
                written += n;
            }
        }
        if (field && written != expected) return false;
        if ((flags & 4) && in.read(4) != content_checksum(out + used, written)) return false;
        if (!in.ok) return false;
        used += written;
        decoded = true;
    }
    return decoded;
}
} // namespace files
