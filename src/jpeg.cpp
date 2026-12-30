// SPDX-License-Identifier: GPL-3.0-or-later
#include "images.hpp"
namespace files {
namespace {
// Sequential images use one MCU. Progressive scans refine quantised blocks
// held in a bounded private map before sharing the same inverse transform.
// A source pixel is sampled only if it contributes to the bounded preview.
constexpr int basis[8][8] = {{5793, 8035, 7568, 6811, 5793, 4551, 3135, 1598},
                             {5793, 6811, 3135, -1598, -5793, -8035, -7568, -4551},
                             {5793, 4551, -3135, -8035, -5793, 1598, 7568, 6811},
                             {5793, 1598, -7568, -4551, 5793, 6811, -3135, -8035},
                             {5793, -1598, -7568, 4551, 5793, -6811, -3135, 8035},
                             {5793, -4551, -3135, 8035, -5793, -1598, 7568, -6811},
                             {5793, -6811, 3135, 1598, -5793, 8035, -7568, 4551},
                             {5793, -8035, 7568, -6811, 5793, -4551, 3135, -1598}};
constexpr Byte positions[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                                12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                                35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                                58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
unsigned big(const Byte *p) { return p[0] * 256u + p[1]; }
Byte clip(long value) { return Byte(min(255L, max(0L, value))); }
struct Stream {
    const Byte *p, *end;
    unsigned byte{}, left{};
    bool bit(unsigned &out) {
        if (!left) {
            if (p == end) return false;
            byte = *p++;
            if (byte == 255 && (p == end || *p++ != 0)) return false;
            left = 8;
        }
        out = (byte >> --left) & 1;
        return true;
    }
    bool signed_bits(unsigned n, int &value) {
        value = 0;
        for (unsigned i = 0; i < n; ++i) {
            unsigned b;
            if (!bit(b)) return false;
            value = value * 2 + int(b);
        }
        if (n && value < (1 << (n - 1))) value -= (1 << n) - 1;
        return true;
    }
    int marker() {
        left = 0;
        if (p == end || *p != 255) return -1;
        while (p != end && *p == 255) ++p;
        return p == end ? -1 : int(*p++);
    }
};
struct Huffman {
    const Byte *lengths{};
    bool symbol(Stream &s, unsigned &out) const {
        if (!lengths) return false;
        unsigned code = 0, first = 0, offset = 0;
        for (unsigned i = 0; i < 16; ++i) {
            unsigned b;
            if (!s.bit(b)) return false;
            code = 2 * code + b;
            auto count = lengths[i];
            if (code >= first && code - first < count) {
                out = lengths[16 + offset + code - first];
                return true;
            }
            offset += count;
            first = (first + count) * 2;
        }
        return false;
    }
};
struct Component {
    unsigned id{}, h{}, v{}, q{};
    int last{};
    Huffman dc{}, ac{};
    Byte plane[1024]{};
    unsigned across{};
    int *coefficients{};
    Byte precision[64]{};
    bool block(Stream &stream, const Byte *steps, unsigned x0, unsigned y0) {
        unsigned category;
        int diff;
        if (!steps || !dc.symbol(stream, category) || category > 11 ||
            !stream.signed_bits(category, diff))
            return false;
        last += diff;
        if (last < -2048 || last > 2047) return false;
        int values[64]{};
        values[0] = last * steps[0];
        unsigned next = 1;
        while (next < 64) {
            unsigned pair;
            if (!ac.symbol(stream, pair)) return false;
            if (!pair) break;
            if (pair == 0xf0) {
                next += 16;
                if (next > 64) return false;
                continue;
            }
            auto n = pair & 15;
            next += pair >> 4;
            int sample;
            if (!n || n > 10 || next >= 64 || !stream.signed_bits(n, sample)) return false;
            values[positions[next]] = sample * steps[next];
            ++next;
        }
        return transform(values, next, x0, y0);
    }
    bool transform(const int *values, unsigned next, unsigned x0, unsigned y0) {
        long rows[8][8]{};
        if (next > 1) {
            for (unsigned y = 0; y < 8; y++)
                for (unsigned k = 0; k < 8; k++)
                    if (int val = values[8 * y + k])
                        for (unsigned x = 0; x < 8; x++) rows[y][x] += long(val) * basis[x][k];
        }
        for (unsigned y = 0; y < 8; y++)
            for (unsigned x = 0; x < 8; x++) {
                long val = 0;
                if (next == 1)
                    val = (values[0] + 4) >> 3;
                else {
                    for (unsigned k = 0; k < 8; k++) val += rows[k][x] * basis[y][k];
                    val = (val + (1L << 27)) >> 28;
                }
                plane[(y0 + y) * 32 + x0 + x] = clip(128 + val);
            }
        return true;
    }
};
struct JpegDecoder {
    Stream stream;
    Component planes[3]{};
    Huffman codes[2][4]{};
    const Byte *steps[4]{};
    unsigned w{}, h{}, count{}, mx{}, my{}, restart{};
    os::Map memory{};
    bool progressive{};
    unsigned runs{}, passes{};
    bool frame(const Byte *d, size_t n) {
        if (count || n < 6 || d[0] != 8 || (d[5] != 1 && d[5] != 3) || n != 6 + 3u * d[5])
            return false;
        count = d[5];
        w = big(d + 3);
        h = big(d + 1);
        if (!w || !h || w > 16384 || h > 16384 || w * h > 16000000) return false;
        unsigned units = 0;
        for (unsigned i = 0; i < count; i++) {
            auto &c = planes[i];
            c.id = d[6 + 3 * i];
            c.h = d[7 + 3 * i] >> 4;
            c.v = d[7 + 3 * i] & 15;
            c.q = d[8 + 3 * i];
            if (c.q >= 4 || !c.h || !c.v || c.h > 4 || c.v > 4 || (count == 3 && c.id != i + 1))
                return false;
            if (count == 1) c.h = c.v = 1;
            units += c.h * c.v;
            mx = max(mx, c.h);
            my = max(my, c.v);
        }
        if (units > 10) return false;
        if (progressive) {
            size_t across = (w + 8 * mx - 1) / (8 * mx), down = (h + 8 * my - 1) / (8 * my);
            size_t bytes = across * down * units * 64 * sizeof(int);
            if (bytes > 200 * 1024 * 1024 || !memory.get(bytes)) return false;
            auto begin = reinterpret_cast<int *>(memory.p);
            for (unsigned i = 0; i < count; ++i) {
                auto &c = planes[i];
                c.coefficients = begin;
                c.across = across * c.h;
                begin += c.across * down * c.v * 64;
            }
        }
        return true;
    }
    bool progressive_block(Component &c, int *block, unsigned lo, unsigned hi, unsigned high,
                           unsigned low) {
        unsigned bit{};
        int scale = 1 << low;
        if (!lo) {
            if (high) {
                if (!stream.bit(bit)) return false;
                block[0] |= int(bit) * scale;
            } else {
                unsigned size{};
                int delta{};
                if (!c.dc.symbol(stream, size) || size > 11 || !stream.signed_bits(size, delta))
                    return false;
                c.last += delta;
                if (c.last < -2048 || c.last > 2047) return false;
                block[0] = c.last * scale;
            }
            return true;
        }
        auto correct = [&](int &coefficient) {
            if (!stream.bit(bit)) return false;
            if (bit && !(coefficient & scale)) coefficient += coefficient < 0 ? -scale : scale;
            return true;
        };
        unsigned k = lo;
        while (!runs && k <= hi) {
            unsigned pair{};
            if (!c.ac.symbol(stream, pair)) return false;
            unsigned zeros = pair >> 4, size = pair & 15;
            int value{};
            if (size) {
                if (size > (high ? 1u : 10u) || !stream.signed_bits(size, value)) return false;
                value *= scale;
            } else if (zeros != 15) {
                runs = 1;
                for (unsigned i = 0; i < zeros; ++i) {
                    if (!stream.bit(bit)) return false;
                    runs = runs * 2 + bit;
                }
                break;
            }
            while (k <= hi) {
                if (block[k]) {
                    if (!high || !correct(block[k])) return false;
                } else if (!zeros)
                    break;
                else
                    --zeros;
                ++k;
            }
            if (k > hi) return false;
            block[k++] = value;
        }
        if (runs) {
            if (high)
                for (; k <= hi; ++k)
                    if (block[k] && !correct(block[k])) return false;
            --runs;
        }
        return true;
    }
    bool pass(const Byte *header, size_t n) {
        if (++passes > 512 || !count || n < 6 || !header[0] || header[0] > count ||
            n != 4u + header[0] * 2u)
            return false;
        unsigned components = header[0], lo = header[n - 3], hi = header[n - 2],
                 high = header[n - 1] >> 4, low = header[n - 1] & 15;
        if (lo > hi || hi > 63 || (!lo && hi) || (lo && components != 1) || low > 13 ||
            (high && high != low + 1))
            return false;
        Component *selected[3]{};
        for (unsigned i = 0; i < components; ++i) {
            unsigned id = header[1 + 2 * i], pair = header[2 + 2 * i];
            for (unsigned j = 0; j < count; ++j)
                if (planes[j].id == id) selected[i] = &planes[j];
            if (!selected[i] || pair & 0xcc) return false;
            auto &c = *selected[i];
            if (!steps[c.q] || (lo && !c.precision[0])) return false;
            c.dc = codes[0][pair >> 4];
            c.ac = codes[1][pair & 15];
            c.last = 0;
            for (unsigned k = lo; k <= hi; ++k) {
                if (c.precision[k] != (high ? high + 1 : 0)) return false;
                c.precision[k] = low + 1;
            }
        }
        bool single = components == 1;
        unsigned nx = (w * (single ? selected[0]->h : 1) + 8 * mx - 1) / (8 * mx);
        unsigned ny = (h * (single ? selected[0]->v : 1) + 8 * my - 1) / (8 * my);
        unsigned units = 0, rst = 0;
        runs = 0;
        for (unsigned y = 0; y < ny; ++y)
            for (unsigned x = 0; x < nx; ++x) {
                if (restart && units == restart) {
                    if (runs || stream.marker() != int(0xd0 + (rst++ & 7))) return false;
                    for (auto &c : planes) c.last = 0;
                    units = 0;
                }
                ++units;
                for (unsigned i = 0; i < components; ++i) {
                    auto &c = *selected[i];
                    unsigned dx = single ? 1 : c.h, dy = single ? 1 : c.v;
                    for (unsigned j = 0; j < dy; ++j)
                        for (unsigned k = 0; k < dx; ++k) {
                            auto block =
                                c.coefficients + 64 * ((y * dy + j) * c.across + x * dx + k);
                            if (!progressive_block(c, block, lo, hi, high, low)) return false;
                        }
                }
            }
        return !runs;
    }
    bool scan(const Byte *d, size_t n, Raster &out) {
        if (!count || n != 4 + count * 2 || d[0] != count || d[n - 3] || d[n - 2] != 63 || d[n - 1])
            return false;
        for (unsigned i = 0; i < count; i++) {
            auto &c = planes[i];
            auto pair = d[2 + i * 2];
            if (d[1 + 2 * i] != c.id || (pair & 0xcc)) return false;
            c.dc = codes[0][pair >> 4];
            c.ac = codes[1][pair & 15];
        }
        return render(out);
    }
    bool render(Raster &out) {
        if (w * Raster::max_h >= h * Raster::max_w) {
            out.width = Raster::max_w;
            out.height = max(1u, h * Raster::max_w / w);
        } else {
            out.height = Raster::max_h;
            out.width = max(1u, w * Raster::max_h / h);
        }
        auto source = [](unsigned i, unsigned dimension, unsigned limit) {
            return (2 * i + 1) * dimension / (2 * limit);
        };
        unsigned blocks = 0, reset = 0, top = 0;
        for (unsigned y = 0; y < h; y += 8 * my) {
            unsigned bottom = top;
            while (bottom < out.height && source(bottom, h, out.height) < y + 8 * my) ++bottom;
            unsigned left = 0;
            for (unsigned x = 0; x < w; x += 8 * mx) {
                if (!progressive && restart && blocks == restart) {
                    if (stream.marker() != int(0xd0 + (reset++ & 7))) return false;
                    for (auto &c : planes) c.last = 0;
                    blocks = 0;
                }
                ++blocks;
                for (unsigned i = 0; i < count; ++i) {
                    auto &c = planes[i];
                    for (unsigned j = 0; j < c.v; j++)
                        for (unsigned k = 0; k < c.h; k++)
                            if (progressive) {
                                if (!c.precision[0] || !steps[c.q]) return false;
                                auto p =
                                    c.coefficients + 64 * ((y / (my * 8) * c.v + j) * c.across +
                                                           x / (mx * 8) * c.h + k);
                                int values[64]{};
                                for (unsigned a = 0; a < 64; ++a) {
                                    if (p[a] < -4096 || p[a] > 4095) return false;
                                    values[positions[a]] = p[a] * steps[c.q][a];
                                }
                                c.transform(values, 64, 8 * k, 8 * j);
                            } else if (!c.block(stream, steps[c.q], 8 * k, 8 * j))
                                return false;
                }
                while (left < out.width && source(left, w, out.width) < x + 8 * mx) {
                    auto u = source(left, w, out.width) - x;
                    for (unsigned row = top; row < bottom; row++) {
                        auto v = source(row, h, out.height) - y;
                        auto at = [&](const Component &c) {
                            return int(c.plane[32 * (v * c.v / my) + u * c.h / mx]);
                        };
                        int l = at(planes[0]);
                        int cb = count == 3 ? at(planes[1]) - 128 : 0;
                        int cr = count == 3 ? at(planes[2]) - 128 : 0;
                        auto r = clip(l + ((91881 * cr + 32768) >> 16));
                        auto g = clip(l - ((22554 * cb + 46802 * cr + 32768) >> 16));
                        auto b = clip(l + ((116130 * cb + 32768) >> 16));
                        out.pixels[row * out.width + left] = (U32(r) << 16) | (U32(g) << 8) | b;
                    }
                    ++left;
                }
            }
            top = bottom;
        }
        return progressive || stream.marker() == 0xd9;
    }
    bool decode(Raster &out) {
        if (stream.marker() != 0xd8) return false;
        while (stream.p < stream.end) {
            int marker = stream.marker();
            if (marker == 0xd9) return progressive && passes && render(out);
            if (marker < 0 || stream.end - stream.p < 2) return false;
            size_t length = big(stream.p);
            if (length < 2 || length > size_t(stream.end - stream.p)) return false;
            auto d = stream.p + 2;
            size_t n = length - 2;
            stream.p += length;
            if (marker == 0xc0 || marker == 0xc2) {
                progressive = marker == 0xc2;
                if (!frame(d, n)) return false;
            } else if (marker == 0xdb) {
                while (n) {
                    if (n < 65 || *d >= 4) return false;
                    for (unsigned i = 1; i <= 64; i++)
                        if (!d[i]) return false;
                    steps[*d] = d + 1;
                    d += 65;
                    n -= 65;
                }
            } else if (marker == 0xc4) {
                while (n) {
                    if (n < 17 || (*d & 0xec)) return false;
                    unsigned size = 0, remaining = 1;
                    for (unsigned i = 1; i <= 16; i++) {
                        remaining *= 2;
                        if (d[i] >= remaining) return false;
                        remaining -= d[i];
                        size += d[i];
                    }
                    if (!size || size > 256 || size + 17 > n) return false;
                    codes[*d >> 4][*d & 15].lengths = d + 1;
                    d += size + 17;
                    n -= size + 17;
                }
            } else if (marker == 0xdd && n == 2)
                restart = big(d);
            else if (marker == 0xda) {
                if (!progressive) return scan(d, n, out);
                if (!pass(d, n)) return false;
            } else if (marker != 0xfe && (marker < 0xe0 || marker > 0xef))
                return false;
        }
        return false;
    }
};
} // namespace
bool jpeg_thumbnail(const Byte *bytes, size_t length, Raster &out) {
    if (!bytes || length < 4 || length > 32 * 1024 * 1024) return false;
    JpegDecoder decoder{{bytes, bytes + length}};
    return decoder.decode(out);
}
} // namespace files
