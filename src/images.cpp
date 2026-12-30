// SPDX-License-Identifier: GPL-3.0-or-later
#include "raster_formats.hpp"
#include "providers.hpp"
#include <linux/filter.h>
#include <linux/seccomp.h>
namespace files {
using namespace os;
namespace {
unsigned le(const Byte *p) {
    return p[0] | (U32(p[1]) << 8) | (U32(p[2]) << 16) | (U32(p[3]) << 24);
}
unsigned be(const Byte *p) { return __builtin_bswap32(le(p)); }
unsigned distance(int x) { return unsigned(x < 0 ? -x : x); }
Byte predictor(unsigned mode, int a, int b, int c) {
    if (mode == 0) return 0;
    if (mode == 1) return Byte(a);
    if (mode == 2) return Byte(b);
    if (mode == 3) return Byte((a + b) / 2);
    auto da = distance(b - c), db = distance(a - c), dc = distance(a + b - 2 * c);
    return Byte(da <= db && da <= dc ? a : db <= dc ? b : c);
}
struct Decoded : ImagePlane {
    const Byte *palette{}, *alpha{};
    size_t colours{}, transparency{};
    bool bmp(const Byte *p, size_t n) {
        return n >= 54 && p[0] == 'B' && p[1] == 'M' && le(p + 10) >= 14 &&
               dib(p + 14, n - 14, le(p + 10) - 14, false);
    }
    bool icon(const Byte *p, size_t n) {
        if (n < 22 || (le(p) != 65536 && le(p) != 131072)) return false;
        unsigned total = p[4] + 256u * p[5];
        if (!total || total > 256 || 6 + 16 * total > n) return false;
        size_t offset = 0, size = 0, score = 0;
        for (unsigned i = 0; i < total; ++i) {
            auto entry = p + 6 + i * 16;
            size_t pos = le(entry + 12), bytes = le(entry + 8);
            if (pos < 6 + 16 * total || pos > n || bytes > n - pos || bytes < 8) return false;
            size_t rank =
                (entry[0] ? entry[0] : 256) * (entry[1] ? entry[1] : 256) * 256 + entry[6];
            if (rank > score) {
                offset = pos;
                size = bytes;
                score = rank;
            }
        }
        return p[offset] == 137 ? png(p + offset, size) : dib(p + offset, size, 0, true);
    }
    // GIF sub-blocks are a continuous least-significant-bit-first LZW stream.
    // Decode the first frame only and expand interlaced rows into canvas order.
    bool gif(const Byte *p, size_t n) {
        if (n < 26 || (__builtin_memcmp(p, "GIF87a", 6) && __builtin_memcmp(p, "GIF89a", 6)))
            return false;
        auto word = [&](size_t pos) { return unsigned(p[pos]) + (unsigned(p[pos + 1]) << 8); };
        width = word(6);
        height = word(8);
        if (!limits()) return false;
        size_t at = 13;
        auto table = [&](Byte packed) {
            if (!(packed & 128)) return true;
            colours = 2u << (packed & 7);
            if (3 * colours > n - at) return false;
            palette = p + at;
            at += 3 * colours;
            return true;
        };
        if (!table(p[10])) return false;
        unsigned transparent = 256;
        while (at < n && p[at] == 33) {
            if (n - at < 3) return false;
            unsigned tag = p[at + 1];
            at += 2;
            if (tag == 249) {
                if (n - at < 6 || p[at] != 4 || p[at + 5]) return false;
                transparent = p[at + 1] & 1 ? p[at + 4] : 256;
            }
            for (;;) {
                if (at == n) return false;
                auto len = p[at++];
                if (!len) break;
                if (len > n - at) return false;
                at += len;
            }
        }
        if (n - at < 11 || p[at] != 44) return false;
        unsigned left = word(at + 1), top = word(at + 3), w = word(at + 5), h = word(at + 7);
        Byte packed = p[at + 9];
        at += 10;
        if (!w || !h || w + left > width || h + top > height || !table(packed) || !palette ||
            at == n)
            return false;
        unsigned min_bits = p[at++];
        if (min_bits < 2 || min_bits > 8) return false;
        unsigned clear = 1u << min_bits, stop = clear + 1, code_bits = min_bits + 1,
                 next = stop + 1, prior = 4096;
        U16 prefix[4096]{};
        Byte suffix[4096]{}, stack[4097]{};
        unsigned bits = 0, acc = 0, remaining = 0, produced = 0, row = 0, pass = 0;
        components = 4;
        stride = components * width;
        kind = 6;
        if (!decoded.get(height * stride)) return false;
        data = decoded.p;
        Byte first{};
        for (;;) {
            while (bits < code_bits) {
                if (!remaining) {
                    if (at == n || !(remaining = p[at++]) || remaining > n - at) return false;
                }
                acc |= unsigned(p[at++]) << bits;
                --remaining;
                bits += 8;
            }
            unsigned code = acc & ((1u << code_bits) - 1);
            acc >>= code_bits;
            bits -= code_bits;
            if (code == stop)
                return produced == w * h && at + remaining < n && p[at + remaining] == 0;
            if (code == clear) {
                next = stop + 1;
                prior = 4096;
                code_bits = min_bits + 1;
                continue;
            }
            if (code > next || (code == next && prior == 4096)) return false;
            unsigned index = code, length = 0;
            if (index == next) {
                stack[length++] = first;
                index = prior;
            }
            while (index >= clear) {
                if (index >= next || length >= 4096) return false;
                stack[length++] = suffix[index];
                index = prefix[index];
            }
            first = Byte(index);
            stack[length++] = first;
            while (length) {
                auto colour = stack[--length];
                if (colour >= colours || row >= h || produced >= w * h) return false;
                Byte *pixel = decoded.p + (row + top) * stride + (left + produced % w) * 4;
                __builtin_memcpy(pixel, palette + 3 * colour, 3);
                pixel[3] = colour == transparent ? 0 : 255;
                if (!(++produced % w)) {
                    if (!(packed & 64))
                        ++row;
                    else {
                        constexpr unsigned start[]{0, 4, 2, 1}, step[]{8, 8, 4, 2};
                        row += step[pass];
                        while (row >= h && pass < 3) row = start[++pass];
                    }
                }
            }
            if (prior != 4096 && next < 4096) {
                prefix[next] = U16(prior);
                suffix[next++] = first;
                if (next == (1u << code_bits) && code_bits < 12) ++code_bits;
            }
            prior = code;
        }
    }
    bool png(const Byte *p, size_t n) {
        if (n < 57 || __builtin_memcmp(p, "\x89PNG\r\n\x1a\n", 8)) return false;
        Map stream(n);
        if (!stream.p) return false;
        size_t size = 0, offset = 8;
        bool end = false, closed = false, interlaced = false;
        unsigned depth = 0;
        while (n - offset >= 12) {
            size_t bytes = be(p + offset);
            if (bytes > n - offset - 12) return false;
            auto tag = p + offset + 4, chunk = tag + 4;
            if (crc32_bytes(tag, bytes + 4) != be(chunk + bytes)) return false;
            View name(reinterpret_cast<const char *>(tag), 4);
            if (offset == 8) {
                if (name != "IHDR" || bytes != 13 || chunk[10] || chunk[11] || chunk[12] > 1)
                    return false;
                width = be(chunk);
                height = be(chunk + 4);
                kind = chunk[9];
                depth = chunk[8];
                interlaced = chunk[12];
                if (depth != 8 && !(depth == 16 && kind != 3) &&
                    !((kind == 0 || kind == 3) && (depth == 1 || depth == 2 || depth == 4)))
                    return false;
                components = kind == 0 || kind == 3 ? 1
                             : kind == 2            ? 3
                             : kind == 4            ? 2
                             : kind == 6            ? 4
                                                    : 0;
                if (!limits() || !components) return false;
            } else if (name == "IDAT") {
                if (closed) return false;
                __builtin_memcpy(stream.p + size, chunk, bytes);
                size += bytes;
            } else if (name == "IEND") {
                if (bytes || offset + 12 != n) return false;
                end = true;
                break;
            } else if (name == "PLTE") {
                if (palette || size || !bytes || bytes % 3 || bytes > 768) return false;
                palette = chunk;
                colours = bytes / 3;
            } else if (name == "tRNS") {
                if (alpha || size ||
                    (kind == 3   ? bytes > colours
                     : kind == 0 ? bytes != 2
                     : kind == 2 ? bytes != 6
                                 : true))
                    return false;
                alpha = chunk;
                transparency = bytes;
            } else if (!(tag[0] & 32))
                return false;
            if (size && name != "IDAT") closed = true;
            offset += bytes + 12;
        }
        if (!end || !size || (kind == 3 && (!palette || colours > (1u << depth)))) return false;
        constexpr unsigned x0[]{0, 4, 0, 2, 0, 1, 0, 0}, y0[]{0, 0, 4, 0, 2, 0, 1, 0};
        constexpr unsigned dx[]{8, 8, 4, 4, 2, 2, 1, 1}, dy[]{8, 8, 8, 4, 4, 2, 2, 1};
        size_t raw = 0;
        auto total = interlaced ? 7u : 8u;
        auto begin = interlaced ? 0u : 7u;
        auto pass_size = [](size_t span, unsigned start, unsigned step) {
            return start >= span ? 0 : (span - start + step - 1) / step;
        };
        for (unsigned i = begin; i < total; ++i) {
            auto w = pass_size(width, x0[i], dx[i]), h = pass_size(height, y0[i], dy[i]);
            if (w) raw += h * (1 + (w * components * depth + 7) / 8);
        }
        Map scanlines(raw);
        if (!scanlines.p || !inflate_zlib(stream.p, size, scanlines.p, raw)) return false;
        const auto channels = components;
        bool keyed = alpha && (kind == 0 || kind == 2);
        if (keyed) {
            ++components;
            kind = kind == 0 ? 4 : 6;
        }
        stride = width * components;
        if (!decoded.get(height * stride)) return false;
        data = decoded.p;
        auto step = (channels * depth + 7) / 8;
        size_t pos = 0;
        for (unsigned i = begin; i < total; ++i) {
            auto w = pass_size(width, x0[i], dx[i]);
            if (!w) continue;
            size_t line = (w * channels * depth + 7) / 8;
            for (size_t y = y0[i]; y < height; y += dy[i]) {
                auto mode = scanlines.p[pos++];
                if (mode > 4) return false;
                auto row = scanlines.p + pos;
                pos += line;
                auto above = y == y0[i] ? nullptr : row - line - 1;
                for (size_t j = 0; j < line; ++j)
                    row[j] += predictor(mode, j >= step ? row[j - step] : 0, above ? above[j] : 0,
                                        above && j >= step ? above[j - step] : 0);
                for (size_t pixel = 0; pixel < w; ++pixel) {
                    auto dest = decoded.p + y * stride + (x0[i] + pixel * dx[i]) * components;
                    bool match = keyed;
                    for (size_t c = 0; c < channels; ++c) {
                        size_t bit = (pixel * channels + c) * depth;
                        auto src = row + bit / 8;
                        unsigned value =
                            depth == 16 ? unsigned(src[0]) * 256 + src[1]
                                        : (src[0] >> (8 - depth - bit % 8)) & ((1u << depth) - 1);
                        if (kind == 3 && value >= colours) return false;
                        if (match && value != unsigned(alpha[2 * c]) * 256 + alpha[2 * c + 1])
                            match = false;
                        dest[c] = Byte(kind == 3 ? value : value * 255 / ((1u << depth) - 1));
                    }
                    if (keyed) dest[channels] = match ? 0 : 255;
                }
            }
        }
        return pos == raw;
    }
    U32 colour(size_t x, size_t y) const {
        auto p = data + stride * y + x * components;
        unsigned a = 255;
        if (kind == 3) {
            if (*p < transparency) a = alpha[*p];
            p = palette + 3 * *p;
        } else if (kind == 4 || kind == 6)
            a = p[components - 1];
        else if (alpha && !alpha[0] && alpha[1] == p[0] &&
                 (kind == 0 || (!alpha[2] && !alpha[4] && alpha[3] == p[1] && alpha[5] == p[2])))
            a = 0;
        auto blend = [&](unsigned c) { return (c * a + 208 * (255 - a) + 127) / 255; };
        bool grey = kind == 0 || kind == 4;
        return (blend(p[0]) << 16) | (blend(p[grey ? 0 : 1]) << 8) | blend(p[grey ? 0 : 2]);
    }
};
// After the immutable input snapshot is read, a decoder can allocate private
// memory and exit. It has no filesystem, network or process control calls.
bool isolate() {
    sock_filter filter[] = {BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
                            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_mmap, 4, 0),
                            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_munmap, 3, 0),
                            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_exit_group, 2, 0),
                            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_exit, 1, 0),
                            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
                            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
    sock_fprog program{static_cast<unsigned short>(sizeof filter / sizeof *filter), filter};
    return !sys(__NR_close_range, 0, ~0U, 0) && !sys(__NR_prctl, 38, 1, 0, 0, 0) &&
           !sys(__NR_prctl, 22, SECCOMP_MODE_FILTER, &program, 0, 0);
}
// AVI 1.0, a baseline Motion JPEG stream. Require a declared video
// stream and an exact stream-number match. Never scan payloads for magic.
struct Avi {
    const Byte *frame{};
    size_t length{};
    unsigned streams{}, chunks{}, stream = 100;
    bool walk(const Byte *data, size_t n, View group, unsigned depth) {
        if (depth > 5) return false;
        while (n) {
            if (n < 8 || ++chunks > 65536) return false;
            View id(reinterpret_cast<const char *>(data), 4);
            size_t size = le(data + 4), padded = size + (size & 1);
            if (padded > n - 8) return false;
            auto payload = data + 8;
            if (id == "LIST") {
                if (size < 4) return false;
                View type(reinterpret_cast<const char *>(payload), 4);
                bool valid = (group == "AVI " && (type == "hdrl" || type == "movi")) ||
                             (group == "hdrl" && type == "strl") ||
                             (group == "movi" && type == "rec ");
                if (valid && !walk(payload + 4, size - 4, type, depth + 1)) return false;
            } else if (id == "strh" && group == "strl") {
                if (size < 56 || streams >= 100) return false;
                View kind(reinterpret_cast<const char *>(payload), 8);
                if ((kind == "vidsMJPG" || kind == "vidsmjpg") && stream == 100) stream = streams;
                ++streams;
            } else if ((group == "movi" || group == "rec ") && stream < 100 && !frame &&
                       size >= 4 && id[0] == char('0' + stream / 10) &&
                       id[1] == char('0' + stream % 10) &&
                       (id.ends_with("dc") || id.ends_with("db"))) {
                frame = payload;
                length = size;
            }
            data += 8 + padded;
            n -= 8 + padded;
        }
        return true;
    }
    bool render(Map &movie, Raster &output) {
        auto p = movie.p;
        return movie.size >= 12 && !__builtin_memcmp(p, "RIFF", 4) && le(p + 4) == movie.size - 8 &&
               !__builtin_memcmp(p + 8, "AVI ", 4) && walk(p + 12, movie.size - 12, "AVI ", 0) &&
               frame && jpeg_thumbnail(frame, length, output);
    }
};
bool same_version(const Info &a, const Info &b) {
    return stable(a, b) && a.st_ctime == b.st_ctime && a.st_ctime_nsec == b.st_ctime_nsec;
}
} // namespace
bool image_name(View path) { return preview_provider(path) != Decoder::None; }
namespace {
// Extract only the first cursor frame. The RIFF length excludes each pad byte.
bool cursor_frame(View list, View &frame, bool frames = false) {
    while (!list.empty()) {
        if (list.size() < 8) return false;
        size_t n = le(reinterpret_cast<const Byte *>(list.data() + 4));
        if (n + (n & 1) > list.size() - 8) return false;
        auto body = part(list, 8, n);
        if (frames && list.starts_with("icon") && frame.empty()) frame = body;
        if (!frames && list.starts_with("LIST") && body.starts_with("fram") &&
            !cursor_frame(part(body, 4), frame, true))
            return false;
        list.remove_prefix(8 + n + (n & 1));
    }
    return true;
}
struct ClassicIcon {
    View channels, mask;
    unsigned side{};
    bool decode(ImagePlane &image) const {
        size_t area = side * side;
        if (!side || channels.empty() || (!mask.empty() && mask.size() != area)) return false;
        image.width = image.height = side;
        if (!image.allocate(4)) return false;
        auto rgb = channels;
        auto out = image.decoded.p;
        if (side == 128 && rgb.size() != 4 * area) {
            if (!rgb.starts_with(View("\0\0\0\0", 4))) return false;
            rgb.remove_prefix(4);
        }
        if (rgb.size() == 4 * area) {
            for (size_t i = 0; i < area; ++i)
                for (unsigned c = 0; c < 3; ++c) out[4 * i + c] = Byte(rgb[4 * i + 1 + c]);
        } else {
            // Compressed icons have three separate runs of channel data.
            for (unsigned c = 0; c < 3; ++c) {
                size_t i = 0;
                while (i < area) {
                    if (rgb.empty()) return false;
                    unsigned code = Byte(rgb[0]);
                    rgb.remove_prefix(1);
                    unsigned count = code < 128 ? code + 1 : code - 125;
                    unsigned consumed = code < 128 ? count : 1;
                    if (count > area - i || consumed > rgb.size()) return false;
                    for (unsigned j = 0; j < count; ++j)
                        out[4 * (i++) + c] = Byte(rgb[code < 128 ? j : 0]);
                    rgb.remove_prefix(consumed);
                }
            }
            if (!rgb.empty()) return false;
        }
        for (size_t i = 0; i < area; ++i) out[4 * i + 3] = mask.empty() ? 255 : Byte(mask[i]);
        return true;
    }
};
bool embedded(View s, Decoder type, View &frame, ClassicIcon &classic) {
    if (s.size() < 12) return false;
    auto bytes = [](View v) { return reinterpret_cast<const Byte *>(v.data()); };
    if (type == Decoder::Ani) {
        return s.starts_with("RIFF") && le(bytes(s) + 4) == s.size() - 8 &&
               part(s, 8, 4) == "ACON" && cursor_frame(part(s, 12), frame) && frame.size() >= 22;
    }
    bool mac = type == Decoder::Icns;
    if (mac) {
        if (!s.starts_with("icns") || be(bytes(s) + 4) != s.size()) return false;
        s.remove_prefix(8);
    }
    U64 score = 0;
    ClassicIcon sizes[] = {{{}, {}, 16}, {{}, {}, 32}, {{}, {}, 48}, {{}, {}, 128}};
    while (!s.empty()) {
        if (s.size() < 8) return false;
        size_t n = be(bytes(s) + (mac ? 4 : 0));
        if (!n && !mac) n = s.size();
        if (n < 8 || n > s.size()) return false;
        auto tag = part(s, mac ? 0 : 4, 4), body = part(s, 8, n - 8);
        if (mac) {
            for (unsigned i = 0; i < 4; ++i) {
                auto key = View("slht")[i];
                if (tag[0] == 'i' && tag[1] == key && tag.ends_with("32")) sizes[i].channels = body;
                if (tag[0] == key && tag.ends_with("8mk")) sizes[i].mask = body;
            }
        }
        if (mac && tag.starts_with("ic") && body.size() >= 33 &&
            body.starts_with("\x89PNG\r\n\032\n")) {
            auto w = be(bytes(body) + 16), h = be(bytes(body) + 20);
            U64 area = U64(w) * h;
            if (w == h && w <= 16384 && area <= 16000000 && area > score) {
                frame = body;
                score = area;
            }
        }
        if (!mac && tag == "idat" && frame.empty() &&
            (body.starts_with("\x89PNG\r\n\032\n") || body.starts_with("\xff\xd8")))
            frame = body;
        s.remove_prefix(n);
    }
    if (mac)
        for (auto &option : sizes)
            if (!option.channels.empty() && option.side * option.side > score) {
                classic = option;
                frame = {};
                score = option.side * option.side;
            }
    return !frame.empty() || classic.side;
}
} // namespace
bool Raster::decode(const Byte *bytes, size_t length, Decoder decoder) {
    if (!bytes || length > 32 * 1024 * 1024) return false;
    View source(reinterpret_cast<const char *>(bytes), length);
    Decoded in;
    ClassicIcon classic;
    if (decoder == Decoder::Ani || decoder == Decoder::Qtif || decoder == Decoder::Icns) {
        View frame;
        if (!embedded(source, decoder, frame, classic)) return false;
        bytes = reinterpret_cast<const Byte *>(frame.data());
        length = frame.size();
        decoder = decoder == Decoder::Ani ? Decoder::Icon : Decoder::None;
    }
    if (decoder == Decoder::Svg) {
        Map xml;
        if (source.starts_with("\037\213")) {
            if (!inflate_gzip(bytes, length, xml, 32 * 1024 * 1024)) return false;
            source = View(reinterpret_cast<const char *>(xml.p), xml.size);
        }
        return svg_thumbnail(source, *this);
    }
    if (classic.side) {
        if (!classic.decode(in)) return false;
    } else if (decoder == Decoder::Xpm) {
        if (!in.xpm(source)) return false;
    } else if (decoder == Decoder::Xbm) {
        if (!in.xbm(source)) return false;
    } else if (decoder == Decoder::Icon) {
        if (!in.icon(bytes, length)) return false;
    } else if (decoder == Decoder::Tga) {
        if (!in.tga(bytes, length)) return false;
    } else if (length >= 2 && bytes[0] == 255 && bytes[1] == 216) {
        return jpeg_thumbnail(bytes, length, *this);
    } else if (!in.bmp(bytes, length) && !in.gif(bytes, length) && !in.png(bytes, length) &&
               !in.icon(bytes, length) && !in.pnm(bytes, length) && !in.tiff(bytes, length))
        return false;
    if (in.width * max_h >= in.height * max_w) {
        width = max_w;
        height = max(1u, unsigned(in.height * max_w / in.width));
    } else {
        height = max_h;
        width = max(1u, unsigned(in.width * max_h / in.height));
    }
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x) {
            pixels[y * width + x] = in.colour((2 * x + 1) * in.width / (width * 2),
                                              (2 * y + 1) * in.height / (height * 2));
        }
    return true;
}
const Raster *Images::lookup(const Source &file) {
    if (!regular(file.id) || file.id.st_size < 7 || file.id.st_size > 32 * 1024 * 1024)
        return nullptr;
    auto provider = preview_provider(file.path);
    if (provider == Decoder::None) return nullptr;
    if (file.id.st_size > 16 * 1024 * 1024 &&
        (provider == Decoder::Office || provider == Decoder::OpenDocument ||
         provider == Decoder::Motion || provider == Decoder::Pdf))
        return nullptr;
    if (!items) {
        if (!data.get(slots * sizeof(Item))) return nullptr;
        items = ::new (data.p) Item[slots];
    }
    unsigned oldest = 0;
    for (unsigned i = 0; i < slots; ++i) {
        if (items[i].stamp && items[i].codec == Byte(provider) &&
            same_version(items[i].id, file.id)) {
            items[i].stamp = frame;
            return items[i].valid ? &items[i].picture : nullptr;
        }
        if (items[i].stamp < items[oldest].stamp) oldest = i;
    }
    if (pid || items[oldest].stamp == frame || !reap_readers() || !pending.allocate(sizeof(Raster)))
        return nullptr;
    auto &out = *::new (pending.data) Raster{};
    cursor = oldest;
    auto &entry = items[cursor];
    entry.stamp = frame;
    entry.id = file.id;
    entry.codec = Byte(provider);
    entry.valid = false;
    started = now();
    pid = sys(__NR_fork);
    if (pid < 0)
        pid = 0;
    else if (!pid) {
        auto f = os::open(file.path);
        Info before{}, after{};
        Map contents(size_t(file.id.st_size));
        if (!f || !inspect(f.n, before) || !same_version(before, file.id) || !contents.p ||
            !pread(f.n, contents.p, contents.size, 0) || !inspect(f.n, after) ||
            !same_version(before, after) || !isolate())
            quit(1);
        if (contents.size < 22 && provider != Decoder::Pnm && provider != Decoder::Tga) quit(1);
        if (provider == Decoder::Pdf) quit(pdf_thumbnail(contents, out) ? 0 : 1);
        if (provider == Decoder::Motion) quit(Avi{}.render(contents, out) ? 0 : 1);
        if (provider == Decoder::OpenDocument || provider == Decoder::Office) {
            Map image;
            bool office = provider == Decoder::Office;
            if (!document_cover(contents, image, office)) quit(1);
            if (office ? (image.p[0] != 255 || image.p[1] != 216)
                       : (image.p[0] != 137 || image.p[1] != 'P'))
                quit(1);
            quit(out.decode(image.p, image.size - 1) ? 0 : 1);
        }
        auto bytes = contents.p;
        if ((provider == Decoder::Pnm && bytes[0] != 'P') ||
            (provider == Decoder::Tiff && (bytes[0] != 'I' && bytes[0] != 'M')) ||
            (provider == Decoder::Icon && le(bytes) != 65536 && le(bytes) != 131072) ||
            (provider == Decoder::Gif && (bytes[0] != 'G' || bytes[1] != 'I')) ||
            (provider == Decoder::Bitmap && (bytes[0] != 'B' || bytes[1] != 'M')) ||
            (provider == Decoder::Jpeg && (bytes[0] != 0xff || bytes[1] != 0xd8)) ||
            (provider == Decoder::Png && (bytes[0] != 0x89 || bytes[1] != 'P')))
            quit(1);
        quit(out.decode(contents.p, contents.size, provider) ? 0 : 1);
    }
    return nullptr;
}
bool Images::collect() {
    if (!pid) return false;
    int status = 0;
    auto rc = sys(__NR_wait4, pid, &status, 1, 0);
    if (rc == 0) {
        if (now() - started >= 3000) {
            stop();
            return true;
        }
        return false;
    }
    if (rc == -EINTR) return false;
    auto &src = *reinterpret_cast<Raster *>(pending.data);
    if (rc == pid && !status && src.width && src.height && src.width <= Raster::max_w &&
        src.height <= Raster::max_h) {
        items[cursor].picture = src;
        items[cursor].valid = true;
    }
    pid = 0;
    pending.release();
    return true;
}
void Images::stop() {
    if (pid) {
        retire_reader(pid);
        pid = 0;
    }
    pending.release();
}
} // namespace files
