// SPDX-License-Identifier: GPL-3.0-or-later
#include "images.hpp"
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
struct Decoded {
    size_t width{}, height{}, stride{}, components{};
    unsigned kind{};
    const Byte *data{}, *palette{}, *alpha{};
    size_t colours{}, transparency{};
    bool bitmap{}, reverse{};
    Map decoded;
    bool limits() const {
        return width && height && width <= 16384 && height <= 16384 && width * height <= 16000000;
    }
    bool bmp(const Byte *p, size_t n) {
        if (n < 54 || p[0] != 'B' || p[1] != 'M' || le(p + 14) < 40 || le(p + 30) != 0 ||
            p[26] != 1 || p[27] || p[29] || (p[28] != 24 && p[28] != 32))
            return false;
        size_t start = le(p + 10);
        width = le(p + 18);
        auto h = le(p + 22);
        reverse = !(h >> 31);
        height = reverse ? h : 0u - h;
        components = p[28] / 8;
        if (!limits() || start > n || start < 14ULL + le(p + 14)) return false;
        stride = (width * components + 3) & ~size_t(3);
        data = p + start;
        bitmap = true;
        return height * stride <= n - start;
    }
    bool png(const Byte *p, size_t n) {
        if (n < 57 || __builtin_memcmp(p, "\x89PNG\r\n\x1a\n", 8)) return false;
        Map stream(n);
        if (!stream.p) return false;
        size_t size = 0, offset = 8;
        bool end = false, closed = false;
        while (n - offset >= 12) {
            size_t bytes = be(p + offset);
            if (bytes > n - offset - 12) return false;
            auto tag = p + offset + 4, chunk = tag + 4;
            if (crc32_bytes(tag, bytes + 4) != be(chunk + bytes)) return false;
            View name(reinterpret_cast<const char *>(tag), 4);
            if (offset == 8) {
                if (name != "IHDR" || bytes != 13 || chunk[8] != 8 || chunk[10] || chunk[11] ||
                    chunk[12])
                    return false;
                width = be(chunk);
                height = be(chunk + 4);
                kind = chunk[9];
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
        stride = width * components + 1;
        if (!end || !size || (kind == 3 && !palette) || !decoded.get(stride * height) ||
            !inflate_zlib(stream.p, size, decoded.p, decoded.size))
            return false;
        data = decoded.p + 1;
        for (size_t y = 0; y < height; ++y) {
            auto row = decoded.p + stride * y;
            auto mode = *row;
            if (mode > 4) return false;
            for (size_t x = 1; x < stride; ++x) {
                auto at = row + x;
                int left = x > components ? *(at - components) : 0;
                int top = y ? *(at - stride) : 0;
                int diagonal = y && x > components ? *(at - stride - components) : 0;
                *at = Byte(*at + predictor(mode, left, top, diagonal));
                if (kind == 3 && *at >= colours) return false;
            }
        }
        return true;
    }
    U32 colour(size_t x, size_t y) const {
        auto p = data + stride * (reverse ? height - y - 1 : y) + x * components;
        if (bitmap) return U32(p[0]) | (U32(p[1]) << 8) | (U32(p[2]) << 16);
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
bool Raster::decode(const Byte *bytes, size_t length) {
    if (bytes && length >= 2 && bytes[0] == 255 && bytes[1] == 216)
        return jpeg_thumbnail(bytes, length, *this);
    Decoded in;
    if (!bytes || length > 16 * 1024 * 1024 || (!in.bmp(bytes, length) && !in.png(bytes, length)))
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
    if (!regular(file.id) || file.id.st_size < 54 || file.id.st_size > 16 * 1024 * 1024)
        return nullptr;
    auto provider = preview_provider(file.path);
    if (provider == Decoder::None) return nullptr;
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
        if ((provider == Decoder::Bitmap && (bytes[0] != 'B' || bytes[1] != 'M')) ||
            (provider == Decoder::Jpeg && (bytes[0] != 0xff || bytes[1] != 0xd8)) ||
            (provider == Decoder::Png && (bytes[0] != 0x89 || bytes[1] != 'P')))
            quit(1);
        quit(out.decode(contents.p, contents.size) ? 0 : 1);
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
