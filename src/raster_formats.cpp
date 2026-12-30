// SPDX-License-Identifier: GPL-3.0-or-later
#include "raster_formats.hpp"
namespace files {
namespace {
unsigned word(const Byte *p) { return p[0] + (unsigned(p[1]) << 8); }
U32 dword(const Byte *p) { return word(p) | (word(p + 2) << 16); }
bool whitespace(Byte c) { return c == ' ' || (c >= 9 && c <= 13); }
} // namespace
bool ImagePlane::allocate(size_t channels) {
    if (!limits() || !channels || channels > 4) return false;
    components = channels;
    kind = channels == 4 ? 6 : channels == 3 ? 2 : channels == 2 ? 4 : 0;
    stride = width * channels;
    if (!decoded.get(height * stride)) return false;
    data = decoded.p;
    return true;
}
bool ImagePlane::pnm(const Byte *p, size_t n) {
    if (n < 7 || *p != 'P' || p[1] < '1' || p[1] > '6' || !whitespace(p[2])) return false;
    unsigned type = p[1] - '0';
    size_t at = 2;
    auto number = [&](size_t &v) {
        for (;;) {
            while (at < n && whitespace(p[at])) ++at;
            if (at >= n) return false;
            if (p[at] != '#') break;
            while (at < n && p[at] != '\n' && p[at] != '\r') ++at;
        }
        v = 0;
        if (!digit(p[at])) return false;
        while (at < n && digit(p[at])) {
            v = v * 10 + p[at++] - '0';
            if (v > 65535) return false;
        }
        return at == n || whitespace(p[at]) || p[at] == '#';
    };
    bool mono = type == 1 || type == 4;
    size_t scale = 1;
    if (!number(width) || !number(height) || (!mono && !number(scale)) || !scale || at >= n ||
        !whitespace(p[at]) || !allocate(type % 3 == 0 ? 3 : 1))
        return false;
    if (type >= 4 && p[at++] == '\r' && at < n && p[at] == '\n') ++at;
    if (type == 4) {
        size_t row = (width + 7) / 8;
        if (row * height > n - at) return false;
        for (size_t y = 0; y < height; y++)
            for (size_t x = 0; x < width; x++)
                decoded.p[y * stride + x] = (p[at + y * row + x / 8] & (128 >> (x % 8))) ? 0 : 255;
        return true;
    }
    for (size_t i = 0; i < stride * height; i++) {
        size_t v{};
        if (type < 4) {
            if (!number(v)) return false;
        } else {
            if (n - at < (scale > 255 ? 2u : 1u)) return false;
            v = p[at++];
            if (scale > 255) v = v * 256 + p[at++];
        }
        if (v > scale) return false;
        decoded.p[i] = Byte(mono ? (v ? 0 : 255) : (255 * v + scale / 2) / scale);
    }
    return true;
}
bool ImagePlane::tga(const Byte *p, size_t n) {
    if (n < 18 || p[1] || (p[17] & 192)) return false;
    bool rle = p[2] == 10 || p[2] == 11, grey = p[2] == 3 || p[2] == 11;
    if (!rle && p[2] != 2 && p[2] != 3) return false;
    if (grey ? p[16] != 8 : (p[16] != 24 && p[16] != 32)) return false;
    width = word(p + 12);
    height = word(p + 14);
    size_t at = 18 + p[0], pos = 0;
    if (at > n || !allocate(p[16] / 8)) return false;
    while (pos < width * height) {
        if (at >= n) return false;
        unsigned packet = rle ? p[at++] : 0, run = (packet & 127) + 1;
        bool same = packet & 128;
        if (run > width * height - pos || n - at < components * (same ? 1 : run)) return false;
        for (unsigned j = 0; j < run; ++j, ++pos) {
            size_t x = pos % width, y = pos / width;
            if (p[17] & 16) x = width - 1 - x;
            if (!(p[17] & 32)) y = height - 1 - y;
            auto q = decoded.p + y * stride + x * components;
            q[0] = p[at + (grey ? 0 : 2)];
            if (!grey) {
                q[1] = p[at + 1];
                q[2] = p[at];
                if (components == 4) q[3] = (p[17] & 15) ? p[at + 3] : 255;
            }
            if (!same) at += components;
        }
        if (same) at += components;
    }
    return true;
}
// Windows DIB with a palette or raw pixels. Icon height includes the AND mask.
bool ImagePlane::dib(const Byte *p, size_t n, size_t offset, bool icon) {
    if (n < 40 || dword(p) < 40 || dword(p) > n || word(p + 12) != 1 || dword(p + 16)) return false;
    unsigned depth = word(p + 14);
    if (depth != 1 && depth != 4 && depth != 8 && depth != 24 && depth != 32) return false;
    width = dword(p + 4);
    U32 size_y = dword(p + 8);
    bool reversed = !(size_y >> 31);
    height = reversed ? size_y : 0u - size_y;
    if (icon) {
        if (height % 2) return false;
        height /= 2;
    }
    if (!limits()) return false;
    size_t count = depth <= 8 ? (dword(p + 32) ? dword(p + 32) : 1u << depth) : 0;
    if (count > 256 || 4 * count > n - dword(p)) return false;
    auto palette = p + dword(p);
    size_t start = dword(p) + 4 * count;
    if (icon) offset = start;
    size_t row = ((width * depth + 31) / 32) * 4, mask_row = ((width + 31) / 32) * 4;
    if (offset < start || offset > n || row * height > n - offset || !allocate(icon ? 4 : 3))
        return false;
    bool mask = icon && mask_row * height <= n - offset - row * height;
    if (icon && !mask && depth != 32) return false;
    bool has_alpha = false;
    if (icon && depth == 32) {
        for (size_t i = 3; i < row * height; i += 4) has_alpha |= p[offset + i] != 0;
    }
    for (size_t y = 0; y < height; ++y) {
        size_t line = reversed ? height - 1 - y : y;
        auto src = p + offset + line * row;
        for (size_t x = 0; x < width; x++) {
            auto pixel = src + x * depth / 8;
            if (depth <= 8) {
                unsigned index = (*pixel >> (8 - depth - x * depth % 8)) & ((1u << depth) - 1);
                if (index >= count) return false;
                pixel = palette + 4 * index;
            }
            auto q = decoded.p + y * stride + x * components;
            q[0] = pixel[2];
            q[1] = pixel[1];
            q[2] = pixel[0];
            if (icon)
                q[3] = has_alpha ? pixel[3]
                       : mask && (p[offset + row * height + line * mask_row + x / 8] &
                                  (128 >> (x % 8)))
                           ? 0
                           : 255;
        }
    }
    return true;
}
namespace {
bool packbits(const Byte *src, size_t len, Byte *out, size_t size) {
    while (len && size) {
        unsigned c = *src++;
        --len;
        if (c == 128) continue;
        size_t count = c < 128 ? c + 1 : 257 - c;
        size_t used = c < 128 ? count : 1;
        if (count > size || used > len) return false;
        if (c < 128)
            __builtin_memcpy(out, src, count);
        else
            __builtin_memset(out, *src, count);
        size -= count;
        out += count;
        len -= used;
        src += used;
    }
    return !size;
}
// TIFF stores codes most significant bit first and grows each dictionary
// one code earlier than GIF. Each strip has an independent dictionary.
bool lzw(const Byte *src, size_t len, Byte *out, size_t size) {
    unsigned bits = 9, next = 258, previous = 4096;
    U16 prefix[4096]{};
    Byte value[4096]{}, stack[4096]{}, first{};
    size_t at = 0;
    while (at + bits <= 8 * len) {
        unsigned code = 0;
        for (unsigned j = 0; j < bits; ++j, ++at)
            code = code * 2 + ((src[at / 8] >> (7 - at % 8)) & 1);
        if (code == 257) return !size;
        if (code == 256) {
            bits = 9;
            next = 258;
            previous = 4096;
            continue;
        }
        if (code > next || (code == next && previous == 4096)) return false;
        unsigned pos = 0, current = code;
        if (current == next) {
            stack[pos++] = first;
            current = previous;
        }
        while (current >= 258) {
            if (current >= next || pos >= 4095) return false;
            stack[pos++] = value[current];
            current = prefix[current];
        }
        if (current > 255 || pos >= size) return false;
        first = Byte(current);
        stack[pos++] = first;
        size -= pos;
        while (pos) *out++ = stack[--pos];
        if (previous < 4096 && next < 4096) {
            prefix[next] = U16(previous);
            value[next++] = first;
            if (bits < 12 && next + 1 == (1u << bits)) ++bits;
        }
        previous = code;
    }
    return !size;
}
} // namespace
bool ImagePlane::tiff(const Byte *p, size_t n) {
    if (n < 10 || (p[0] != 'I' && p[0] != 'M') || p[1] != p[0]) return false;
    bool big = p[0] == 'M';
    auto get16 = [&](const Byte *q) {
        return big ? unsigned(__builtin_bswap16(U16(word(q)))) : word(q);
    };
    auto get32 = [&](const Byte *q) { return big ? __builtin_bswap32(dword(q)) : dword(q); };
    size_t start = get32(p + 4);
    if (get16(p + 2) != 42 || start < 8 || start > n - 2) return false;
    unsigned cells = get16(p + start);
    if (!cells || cells > 4096 || 12 * cells > n - start - 2) return false;
    struct Field {
        const Byte *data{};
        unsigned count{}, step{};
    } fields[339]{};
    for (unsigned i = 0; i < cells; ++i) {
        auto q = p + start + 2 + 12 * i;
        unsigned key = get16(q), type = get16(q + 2), count = get32(q + 4);
        if (key >= 339 || (type != 3 && type != 4)) continue;
        size_t step = type == 3 ? 2 : 4;
        if (!count || count > n / step || fields[key].data) return false;
        size_t where = count * step <= 4 ? size_t(q + 8 - p) : get32(q + 8);
        if (where > n - count * step) return false;
        fields[key] = {p + where, count, unsigned(step)};
    }
    auto item = [&](unsigned k, unsigned idx = 0, U32 fallback = 0u) {
        auto f = fields[k];
        if (idx >= f.count) return fallback;
        auto q = f.data + idx * f.step;
        return f.step == 2 ? get16(q) : get32(q);
    };
    width = item(256);
    height = item(257);
    auto channels = item(277, 0, 1), photo = item(262), method = item(259, 0, 1),
         predict = item(317, 0, 1);
    auto rows = item(278, 0, U32(height));
    if (!limits() || !rows || item(284, 0, 1) != 1 || item(274, 0, 1) != 1 || predict > 2 ||
        !predict || photo > 2 || !channels || channels > 4 ||
        (photo == 2 ? channels < 3 : channels > 2) || fields[258].count != channels)
        return false;
    for (unsigned i = 0; i < channels; ++i)
        if (item(258, i) != 8) return false;
    size_t strips = (height + rows - 1) / rows;
    if (fields[273].count != strips || fields[279].count != strips || !allocate(channels))
        return false;
    for (unsigned i = 0; i < strips; ++i) {
        size_t offset = item(273, i), bytes = item(279, i), first = size_t(i) * rows;
        size_t total = min<size_t>(rows, height - first) * stride;
        if (offset >= n || !bytes || bytes > n - offset) return false;
        auto src = p + offset;
        auto dest = decoded.p + first * stride;
        switch (method) {
        case 1:
            if (bytes != total) return false;
            __builtin_memcpy(dest, src, total);
            break;
        case 5:
            if (!lzw(src, bytes, dest, total)) return false;
            break;
        case 8:
        case 32946:
            if (!inflate_zlib(src, bytes, dest, total)) return false;
            break;
        case 32773:
            if (!packbits(src, bytes, dest, total)) return false;
            break;
        default:
            return false;
        }
        if (predict == 2)
            for (size_t y = 0; y < total; y += stride)
                for (size_t j = channels; j < stride; ++j) dest[y + j] += dest[y + j - channels];
    }
    bool premultiplied = (channels == 2 || channels == 4) && item(338) == 1;
    if (!photo || premultiplied)
        for (size_t i = 0; i < height * stride; i += channels) {
            auto q = decoded.p + i;
            if (!photo) q[0] = 255 - q[0];
            if (premultiplied && q[channels - 1])
                for (unsigned j = 0; j < channels - 1; ++j)
                    q[j] = Byte(min(255u, (255u * q[j] + q[channels - 1] / 2) / q[channels - 1]));
        }
    return true;
}
} // namespace files
