// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.hpp"

namespace files {
using namespace os;
namespace {
constexpr U64 max_file = 256ULL << 20, max_archive = 1ULL << 30, max_index = 16ULL << 20;
constexpr unsigned max_entries = 50000;
constexpr U16 u16(const Byte *s) {
    return U16(s[0] | (s[1] << 8));
}
constexpr U32 u32(const Byte *s) {
    return U32(u16(s)) | (U32(u16(s + 2)) << 16);
}
void put(Byte *p, U32 n, int bytes = 4) {
    for (int i = 0; i < bytes; i++, n >>= 8)
        p[i] = Byte(n);
}
constexpr U32 crc_value(U32 v) {
    for (int n = 0; n < 8; n++)
        v = (v >> 1) ^ ((v & 1) ? 0xedb88320U : 0);
    return v;
}
struct Table {
    U32 entries[256];
    constexpr Table() {
        for (unsigned i = 0; i < 256; i++)
            entries[i] = crc_value(i);
    }
};
constexpr Table crc{};
U32 checksum(const Byte *p, size_t n) {
    U32 v = ~0U;
    while (n--)
        v = crc.entries[Byte(*p++ ^ v)] ^ (v >> 8);
    return ~v;
}
struct Bits {
    const Byte *p;
    size_t count, bit{};
    bool good = true;
    unsigned read(unsigned n) {
        if (!good || bit + n > count * 8) {
            good = false;
            return 0;
        }
        unsigned value = 0;
        for (unsigned k = 0; k < n; k++, bit++)
            value |= ((p[bit / 8] >> (bit % 8)) & 1U) << k;
        return value;
    }
};
struct Code {
    unsigned first[16]{}, start[16]{}, count[16]{}, symbols[288]{};
    bool init(const unsigned *widths, unsigned n) {
        for (unsigned i = 0; i < n; ++i) {
            if (widths[i] > 15) return false;
            if (widths[i]) ++count[widths[i]];
        }
        unsigned offset[16]{};
        for (int j = 1; j <= 15; ++j) {
            first[j] = (first[j - 1] + count[j - 1]) * 2;
            if (first[j] + count[j] > (1U << j)) return false;
            offset[j] = start[j] = start[j - 1] + count[j - 1];
        }
        for (unsigned i = 0; i < n; i++)
            if (widths[i]) symbols[offset[widths[i]]++] = i;
        return true;
    }
    unsigned next(Bits &stream) const {
        unsigned value = 0;
        for (int i = 1; i <= 15; i++) {
            value = value * 2 + stream.read(1);
            if (value >= first[i] && value - first[i] < count[i])
                return symbols[start[i] + value - first[i]];
        }
        stream.good = false;
        return 0;
    }
};
bool codes(unsigned kind, Bits &bits, Code &literals, Code &distances) {
    unsigned lengths[320]{};
    if (kind == 1) {
        for (unsigned i = 0; i < 288; i++)
            lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        for (unsigned i = 288; i < 320; i++)
            lengths[i] = 5;
        return literals.init(lengths, 288) && distances.init(lengths + 288, 32);
    }
    unsigned lit = bits.read(5) + 257, dist = bits.read(5) + 1, n = bits.read(4) + 4;
    if (lit > 286) return false;
    constexpr unsigned order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    unsigned widths[19]{};
    for (unsigned i = 0; i < n; i++)
        widths[order[i]] = bits.read(3);
    Code alphabet;
    if (!alphabet.init(widths, 19)) return false;
    unsigned pos = 0;
    while (pos < lit + dist) {
        auto symbol = alphabet.next(bits);
        if (!bits.good || (symbol == 16 && !pos)) return false;
        unsigned copies = symbol == 16   ? 3 + bits.read(2)
                          : symbol == 17 ? 3 + bits.read(3)
                          : symbol == 18 ? 11 + bits.read(7)
                                         : 1;
        if (copies > lit + dist - pos) return false;
        unsigned length = symbol == 16 ? lengths[pos - 1] : symbol > 16 ? 0 : symbol;
        while (copies--)
            lengths[pos++] = length;
    }
    return lengths[256] && literals.init(lengths, lit) && distances.init(lengths + lit, dist);
}
bool inflate(Bits bits, Byte *out, size_t capacity, Channel &progress) {
    size_t used = 0;
    bool last = false;
    while (!last && bits.good) {
        last = bits.read(1);
        auto kind = bits.read(2);
        if (kind == 3) return false;
        if (kind == 0) {
            bits.bit = (bits.bit + 7) & ~size_t(7);
            auto n = bits.read(16);
            if (bits.read(16) != (n ^ 65535) || n > capacity - used) return false;
            while (n--)
                out[used++] = Byte(bits.read(8));
            continue;
        }
        Code lit, dist;
        if (!codes(kind, bits, lit, dist)) return false;
        for (;;) {
            if (!bits.good || progress.cancelled()) return false;
            unsigned sym = lit.next(bits);
            if (sym == 256) break;
            if (sym < 256) {
                if (used >= capacity) return false;
                out[used++] = Byte(sym);
                continue;
            }
            if (sym > 285) return false;
            constexpr unsigned sizes[] = {3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                          15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                          67, 83, 99, 115, 131, 163, 195, 227, 258};
            auto i = sym - 257;
            auto length = sizes[i] + bits.read(i < 8 || i == 28 ? 0 : i / 4 - 1);
            auto d = dist.next(bits);
            if (d >= 30) return false;
            auto extra = d < 4 ? 0 : d / 2 - 1;
            auto back = d < 4 ? d + 1 : 1 + ((2 + (d & 1)) << extra) + bits.read(extra);
            if (!bits.good || back > used || length > capacity - used) return false;
            while (length--) {
                out[used] = out[used - back];
                ++used;
            }
        }
    }
    return bits.good && last && used == capacity && ((bits.bit + 7) / 8 == bits.count);
}
bool safe(View path) {
    if (path.empty() || path.front() == '/' || path.size() >= 4096 || path.find('\\') != path.npos ||
        path.find(':') != path.npos || !valid_utf8(path))
        return false;
    unsigned depth = 0;
    while (!path.empty()) {
        if (++depth > 64 || !leaf(field(path, '/'))) return false;
    }
    return true;
}
long extract_member(int root, View path, Byte *bytes, size_t length) {
    Fd parent_fd = openat(root, ".", O_DIRECTORY | O_RDONLY);
    while (!path.empty()) {
        bool dir = path.find('/') != path.npos;
        Name name(field(path, '/'));
        if (dir) {
            auto rc = sys(__NR_mkdirat, parent_fd.n, name.c(), 0700);
            if (rc && rc != -EEXIST) return rc;
            if (!parent_fd.sync()) return -EIO;
            parent_fd = openat(parent_fd.n, name.c(), O_RDONLY | O_DIRECTORY);
            if (!parent_fd) return parent_fd.n;
        } else {
            Fd out = openat(parent_fd.n, name.c(), O_CREAT | O_EXCL | O_WRONLY);
            if (!out) return out.n;
            if (!write(out.n, bytes, length) || !out.sync() || !parent_fd.sync()) return -EIO;
        }
    }
    return 0;
}
long unpack(int fd, int root, Text<32768> *listing, Channel &channel) {
    Info file{};
    if (!inspect(fd, file) || !regular(file) || file.st_size < 22 || U64(file.st_size) > max_archive)
        return -EINVAL;
    Map m(size_t(file.st_size));
    if (!m.p || !pread(fd, m.p, m.size, 0)) return -EIO;
    size_t pos = m.size - 22;
    while (u32(m.p + pos) != 0x06054b50 || pos + 22 + u16(m.p + pos + 20) != m.size) {
        if (!pos || m.size - pos > 65557) return -EBADMSG;
        --pos;
    }
    const auto e = m.p + pos;
    unsigned count = u16(e + 10);
    U64 start = u32(e + 16), off = start;
    if (u32(e + 4) || u16(e + 8) != count || count > max_entries || start + u32(e + 12) != pos)
        return -EBADMSG;
    U64 total = 0;
    for (unsigned index = 0; index < count; index++) {
        if (channel.cancelled()) return -ECANCELED;
        if (off + 46 > pos) return -EBADMSG;
        auto c = m.p + off;
        U64 n = u16(c + 28);
        off += 46 + n + u16(c + 30) + u16(c + 32);
        if (u32(c) != 0x02014b50 || off > pos) return -EBADMSG;
        View name(reinterpret_cast<char *>(c + 46), size_t(n));
        auto method = u16(c + 10);
        U64 packed = u32(c + 20), length = u32(c + 24), local = u32(c + 42);
        unsigned attrs = (u32(c + 38) >> 16) & 0170000;
        if (!safe(name) || (attrs && attrs != 0100000 && attrs != 0040000) || (u16(c + 8) & 1) ||
            (method != 0 && method != 8) || (name.ends_with('/') && length) || length > max_file ||
            (total += length) > max_archive || local + 30 > start)
            return -EBADMSG;
        auto h = m.p + local;
        U64 data = local + 30 + n + u16(h + 28);
        if (u32(h) != 0x04034b50 || u16(h + 8) != method || u16(h + 26) != n ||
            data + packed > start || (u16(h + 6) & 1) || __builtin_memcmp(c + 46, h + 30, n))
            return -EBADMSG;
        if (listing) {
            if (listing->used + n + 32 < sizeof listing->data)
                listing->add(name).add("   ").number(length).ch('\n');
            continue;
        }
        Byte *bytes = m.p + data;
        Map decoded;
        if (method == 8) {
            if (!decoded.get(size_t(length + 1)) ||
                !inflate({bytes, size_t(packed)}, decoded.p, size_t(length), channel))
                return channel.cancelled() ? -ECANCELED : -EBADMSG;
            bytes = decoded.p;
        } else if (packed != length)
            return -EBADMSG;
        if (checksum(bytes, length) != u32(c + 16)) return -EBADMSG;
        if (auto rc = extract_member(root, name, bytes, length)) return rc;
        channel.advance(length);
    }
    return off == pos ? 0 : -EBADMSG;
}
struct Writer {
    int fd;
    Channel &progress;
    Map index{max_index};
    U64 used{}, offset{};
    unsigned count{};
    long append(int dir, const char *name, View path, unsigned depth) {
        if (progress.cancelled()) return -ECANCELED;
        auto input = openat(dir, name);
        Info s{};
        if (!input || !inspect(input.n, s)) return -EIO;
        if (depth > 64 || (!regular(s) && !folder(s)) || U64(s.st_size) > max_file)
            return -EOPNOTSUPP;
        Path label(path);
        if (!label.empty() && folder(s)) label.ch('/');
        if (!label.good) return -ENAMETOOLONG;
        if (!label.empty()) {
            if (!safe(label) || ++count > max_entries || !index.p ||
                used + 46 + label.used > max_index)
                return -E2BIG;
            size_t size = folder(s) ? 0 : size_t(s.st_size);
            Map bytes;
            if (size && (!bytes.get(size) || !pread(input.n, bytes.p, size, 0))) return -EIO;
            if (offset + size + 30 + label.used + max_index > max_archive) return -E2BIG;
            Byte local[30]{};
            put(local, 0x04034b50);
            put(local + 4, 20, 2);
            put(local + 6, 2048, 2);
            put(local + 12, 33, 2);
            put(local + 14, checksum(bytes.p, size));
            put(local + 18, U32(size));
            put(local + 22, U32(size));
            put(local + 26, U32(label.used), 2);
            auto central = index.p + used;
            put(central, 0x02014b50);
            put(central + 4, 0x314, 2);
            __builtin_memcpy(central + 6, local + 4, 26);
            put(central + 38, folder(s) ? 16 : 0);
            put(central + 42, U32(offset));
            __builtin_memcpy(central + 46, label.c(), label.used);
            used += 46 + label.used;
            if (!write(fd, local, sizeof local) || !write(fd, label.c(), label.used) ||
                !write(fd, bytes.p, size))
                return -EIO;
            offset += 30 + label.used + size;
            progress.advance(size);
        }
        if (folder(s)) {
            Directory entries(openat(input.n, ".", O_DIRECTORY | O_RDONLY));
            View child;
            while (entries.next(child)) {
                Path next(label);
                next.add(child);
                if (!next.good) return -ENAMETOOLONG;
                if (long rc = append(input.n, child.data(), next, depth + 1)) return rc;
            }
            if (entries.error) return entries.error;
        }
        Info after{};
        return inspect(input.n, after) && stable(s, after) ? 0 : -ESTALE;
    }
};
} // namespace
long zip_write(int dir, const char *name, int stage, Channel &progress) {
    auto out = openat(stage, "new", O_CREAT | O_EXCL | O_RDWR);
    if (!out) return out.n;
    Info root{};
    if (info(dir, name, root)) return -EIO;
    Writer w{out.n, progress};
    if (auto rc = w.append(dir, name, folder(root) ? View{} : View(name), 0)) return rc;
    Byte end[22]{};
    put(end, 0x06054b50);
    put(end + 8, w.count, 2);
    put(end + 10, w.count, 2);
    put(end + 12, U32(w.used));
    put(end + 16, U32(w.offset));
    return write(out.n, w.index.p, w.used) && write(out.n, end, sizeof end) && out.sync() ? 0 : -EIO;
}
long zip_read(int dir, const char *name, int stage, Channel &progress) {
    if (auto rc = sys(__NR_mkdirat, stage, "new", 0700)) return rc;
    auto archive = openat(dir, name);
    auto dest = openat(stage, "new", O_DIRECTORY | O_RDONLY);
    if (!archive || !dest) return -EIO;
    long rc = unpack(archive.n, dest.n, nullptr, progress);
    return rc ? rc : dest.sync() ? 0 : -EIO;
}
bool archive_list(int fd, Text<32768> &dest) {
    Channel channel{};
    return unpack(fd, -1, &dest, channel) == 0;
}
} // namespace files
namespace files {
U32 crc32_bytes(const Byte *bytes, size_t n) {
    return checksum(bytes, n);
}
bool inflate_zlib(const Byte *bytes, size_t n, Byte *out, size_t total) {
    if (n < 6 || (bytes[0] & 15) != 8 || (bytes[0] >> 4) > 7 || (bytes[1] & 32) ||
        ((unsigned(bytes[0]) << 8) + bytes[1]) % 31)
        return false;
    Channel channel{};
    if (!inflate({bytes + 2, n - 6}, out, total, channel)) return false;
    U32 a = 1, b = 0;
    for (size_t i = 0; i < total; ++i) {
        a = (a + out[i]) % 65521;
        b = (b + a) % 65521;
    }
    return (a | (b << 16)) == __builtin_bswap32(u32(bytes + n - 4));
}
} // namespace files
