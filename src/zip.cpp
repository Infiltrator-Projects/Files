// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.hpp"
#include "compressed.hpp"
#include "seven.hpp"

namespace files {
using namespace os;
namespace {
constexpr U64 max_file = 1ULL << 30, max_archive = 8ULL << 30, max_index = 16ULL << 20;
constexpr unsigned max_entries = 50000;
constexpr U64 max_container = max_archive + (128ULL << 20);
constexpr U16 u16(const Byte *s) { return U16(s[0] | (s[1] << 8)); }
constexpr U32 u32(const Byte *s) { return U32(u16(s)) | (U32(u16(s + 2)) << 16); }
constexpr U64 u64(const Byte *s) { return U64(u32(s)) | (U64(u32(s + 4)) << 32); }
void put(Byte *p, U64 n, int bytes = 4) {
    for (int i = 0; i < bytes; i++, n >>= 8) p[i] = Byte(n);
}
constexpr U32 crc_value(U32 v) {
    for (int n = 0; n < 8; n++) v = (v >> 1) ^ ((v & 1) ? 0xedb88320U : 0);
    return v;
}
struct Table {
    U32 entries[256];
    constexpr Table() {
        for (unsigned i = 0; i < 256; i++) entries[i] = crc_value(i);
    }
};
constexpr Table crc{};
U32 checksum(const Byte *p, size_t n) {
    U32 v = ~0U;
    while (n--) v = crc.entries[Byte(*p++ ^ v)] ^ (v >> 8);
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
        for (unsigned k = 0; k < n; k++, bit++) value |= ((p[bit / 8] >> (bit % 8)) & 1U) << k;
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
        for (unsigned i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        for (unsigned i = 288; i < 320; i++) lengths[i] = 5;
        return literals.init(lengths, 288) && distances.init(lengths + 288, 32);
    }
    unsigned lit = bits.read(5) + 257, dist = bits.read(5) + 1, n = bits.read(4) + 4;
    if (lit > 286) return false;
    constexpr unsigned order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    unsigned widths[19]{};
    for (unsigned i = 0; i < n; i++) widths[order[i]] = bits.read(3);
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
        while (copies--) lengths[pos++] = length;
    }
    return lengths[256] && literals.init(lengths, lit) && distances.init(lengths + lit, dist);
}
bool inflate(Bits bits, Byte *out, size_t capacity, const Channel &progress,
             size_t *actual = nullptr) {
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
            while (n--) out[used++] = Byte(bits.read(8));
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
    if (actual) *actual = used;
    return bits.good && last && (actual || used == capacity) && ((bits.bit + 7) / 8 == bits.count);
}
bool safe(View path) {
    if (path.empty() || path.front() == '/' || path.size() >= 4096 ||
        path.find('\\') != path.npos || path.find(':') != path.npos || !valid_utf8(path))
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
void member_line(Text<32768> &report, View name, U64 n) {
    constexpr View omitted = "[Additional paths omitted]\n";
    if (report.view().ends_with(omitted)) return;
    Text<16384> line;
    encode(line, name);
    line.add("    ").number(n).add(" bytes\n");
    if (line.good && report.used + line.used < 31500)
        report.add(line);
    else
        report.add(omitted);
}
void totals(Text<32768> &report, unsigned count, U64 bytes) {
    report.add("\nMembers    ").number(count).add("\nExpanded bytes    ").number(bytes).ch('\n');
}
bool octal(const Byte *raw, unsigned n, U64 &out) {
    out = 0;
    bool digit_seen = false, trailing = false;
    for (unsigned i = 0; i < n; ++i) {
        auto c = raw[i];
        if (!c || c == ' ') {
            if (digit_seen || !c) trailing = true;
            continue;
        }
        if (trailing || c < '0' || c > '7') return false;
        out = out * 8 + c - '0';
        digit_seen = true;
    }
    return digit_seen;
}
View tar_field(const Byte *p, size_t n) {
    View raw(reinterpret_cast<const char *>(p), n);
    return part(raw, 0, raw.find('\0'));
}
struct Selection {
    View member, password;
    bool found{};
    Map *capture{};
    bool selected(View name) const { return member.empty() || member == name; }
    long extract(int root, View name, Byte *bytes, size_t n) {
        if (member.empty()) return extract_member(root, name, bytes, n);
        if (found || name.ends_with('/')) return -EEXIST;
        found = true;
        if (capture) {
            if (n > 1048576 || !capture->get(n + 1)) return -E2BIG;
            if (n) __builtin_memcpy(capture->p, bytes, n);
            return 0;
        }
        return extract_member(root, "new", bytes, n);
    }
};
// PKWARE traditional ZIP, read-only interoperability with a supplied password.
// The standard header byte is only an early rejection. Check the complete
// expanded length and CRC before any member can be published.
struct Traditional {
    U32 a = 305419896, b = 591751049, c = 878082192;
    void absorb(Byte plain) {
        a = crc.entries[Byte(a ^ plain)] ^ (a >> 8);
        b = (b + Byte(a)) * 134775813u + 1;
        c = crc.entries[Byte(c ^ (b >> 24))] ^ (c >> 8);
    }
    long open(View password, Byte *&bytes, U64 &size, Byte check, Channel &channel) {
        if (password.empty()) return -ENOKEY;
        if (size < 12) return -EBADMSG;
        for (char ch : password) absorb(Byte(ch));
        for (U64 i = 0; i < size; ++i) {
            if (!(i % 65536) && channel.cancelled()) return -ECANCELED;
            U32 key = (c | 2) & 65535;
            bytes[i] ^= Byte((key * (key ^ 1)) >> 8);
            absorb(bytes[i]);
            if (i == 11 && bytes[i] != check) return -EKEYREJECTED;
        }
        bytes += 12;
        size -= 12;
        return 0;
    }
    ~Traditional() {
        volatile Traditional *state = this;
        state->a = 0;
        state->b = 0;
        state->c = 0;
    }
};
struct Existing {
    View incoming;
    int output;
    Byte *central;
    U64 used{}, offset{};
    unsigned count{};
    Text<65536> comment;
    U64 expanded{};
};
// GNU tar commonly prefixes members with the archive root. Only
// leading current-directory components have this meaning.
View tar_relative(View name) {
    while (name.starts_with("./")) name.remove_prefix(2);
    return name;
}
// PAX records count the whole line, including the decimal prefix, space
// and newline. Only per-entry path and size can affect the extracted data.
// Ownership, timestamps and mode never override our private staging policy.
struct TarAttributes {
    View path;
    bool pending{}, has_size{};
    U64 size{};
    bool parse_records(View input, bool global) {
        if (input.empty() || input.size() > 65536) return false;
        while (!input.empty()) {
            size_t space = input.find(' ');
            U64 n{};
            if (space == View::npos || !space || space > 5 || input[0] == '0' ||
                !parse(part(input, 0, space), n) || n > input.size() || n < space + 4 ||
                input[n - 1] != '\n')
                return false;
            auto value = part(input, space + 1, n - space - 2);
            input.remove_prefix(n);
            if (value.find('\0') != View::npos || value.find('=') == View::npos) return false;
            auto key = field(value, '=');
            if (key == "path") {
                if (global || !path.empty() || value.empty() || value.size() >= 4096) return false;
                path = value;
            } else if (key == "size") {
                if (global || has_size || !parse(value, size) || size > max_file) return false;
                has_size = true;
            } else if (key != "mtime" && key != "atime" && key != "ctime" && key != "uid" &&
                       key != "gid" && key != "uname" && key != "gname" && key != "comment" &&
                       key != "charset" && key != "LIBARCHIVE.creationtime")
                return false;
        }
        return true;
    }
};
long tar(Byte *data, size_t n, int root, Text<32768> *listing, Channel &channel,
         Selection &selection) {
    if (n < 1024 || n % 512) return -EBADMSG;
    size_t at = 0;
    unsigned count = 0, extensions = 0;
    TarAttributes attributes;
    U64 total = 0;
    while (n - at >= 512) {
        if (channel.cancelled()) return -ECANCELED;
        Byte *header = data + at;
        if (!header[0]) {
            if (attributes.pending || n - at < 1024) return -EBADMSG;
            while (at < n)
                if (data[at++]) return -EBADMSG;
            if (listing) totals(*listing, count, total);
            return 0;
        }
        U64 expected{}, length{}, sum = 0;
        if (!octal(header + 148, 8, expected) || !octal(header + 124, 12, length) ||
            length > max_file)
            return -EBADMSG;
        for (size_t i = 0; i < 512; ++i) sum += i >= 148 && i < 156 ? 32 : header[i];
        if (sum != expected || __builtin_memcmp(header + 257, "ustar", 5)) return -EBADMSG;
        auto kind = header[156];
        at += 512;
        if (kind == 'L' || kind == 'x' || kind == 'g') {
            size_t padded = size_t((length + 511) & ~U64(511));
            if (attributes.pending || !length || padded > n - at || ++extensions > max_entries)
                return -EBADMSG;
            View body(reinterpret_cast<char *>(data + at), length);
            if (kind == 'L') {
                if (length > 4096 || body.back() != '\0') return -EBADMSG;
                body.remove_suffix(1);
                if (body.empty() || body.find('\0') != View::npos) return -EBADMSG;
                attributes.path = body;
            } else if (!attributes.parse_records(body, kind == 'g'))
                return -EBADMSG;
            attributes.pending = kind != 'g';
            at += padded;
            continue;
        }
        if (++count > max_entries) return -E2BIG;
        if (attributes.has_size) length = attributes.size;
        bool folder = kind == '5';
        if ((!folder && kind != '0' && kind) || (folder && length)) return -EOPNOTSUPP;
        Path name;
        if (!attributes.path.empty())
            name.assign(attributes.path);
        else {
            if (!header[262] && header[345]) name.add(tar_field(header + 345, 155)).ch('/');
            name.add(tar_field(header, 100));
        }
        attributes = {};
        if (folder && !name.view().ends_with('/')) name.ch('/');
        View relative = tar_relative(name);
        if (folder && name.good && relative.empty() && name.view().starts_with("./")) {
            --count;
            continue;
        }
        if (!safe(relative) || (!folder && relative.ends_with('/'))) return -EBADMSG;
        size_t padded = size_t((length + 511) & ~U64(511));
        if (padded > n - at || (total += length) > max_archive) return -EBADMSG;
        if (listing)
            member_line(*listing, relative, length);
        else if (selection.selected(relative)) {
            if (auto rc = selection.extract(root, relative, data + at, length)) return rc;
            channel.advance(length);
        }
        at += padded;
    }
    return -EBADMSG;
}
long gzip_data(const Byte *data, size_t n, Byte *output, size_t capacity, size_t &length,
               const Channel &channel) {
    if (n < 18 || data[0] != 31 || data[1] != 139 || data[2] != 8 || data[3] & 224) return -EBADMSG;
    size_t at = 10, end = n - 8;
    if (data[3] & 4) {
        if (end - at < 2) return -EBADMSG;
        at += 2 + u16(data + at);
        if (at > end) return -EBADMSG;
    }
    for (unsigned flag = 8; flag <= 16; flag *= 2)
        if (data[3] & flag) {
            while (at < end && data[at]) ++at;
            if (at >= end) return -EBADMSG;
            ++at;
        }
    if (data[3] & 2) {
        if (end - at < 2 || U16(checksum(data, at)) != u16(data + at)) return -EBADMSG;
        at += 2;
    }
    // Gzip ISIZE is the byte count modulo 2^32. Bound the decoder independently
    // and validate the reported low word and CRC over the complete output.
    if (at >= end) return -EBADMSG;
    if (!inflate({data + at, end - at}, output, capacity, channel, &length) ||
        U32(length) != u32(data + end + 4) || checksum(output, length) != u32(data + end))
        return channel.cancelled() ? -ECANCELED : -EBADMSG;
    return 0;
}
long gzip_tar(Byte *data, size_t n, int root, Text<32768> *listing, Channel &channel,
              Selection &selection) {
    size_t length{};
    Map output(max_container);
    if (!output.p) return -ENOMEM;
    if (auto error = gzip_data(data, n, output.p, max_container, length, channel)) return error;
    if (length < 1024) return -EBADMSG;
    return tar(output.p, length, root, listing, channel, selection);
}
// ZIP64 extends only saturated fields, in a fixed order. Validate the
// block sizes before accessing them and keep the ordinary extraction limits.
bool zip_fields(const Byte *extra, size_t size, U64 &length, U64 &packed, U64 &local, U32 disk) {
    bool need = length == ~0u || packed == ~0u || local == ~0u || disk == 65535;
    bool found = false;
    while (size) {
        if (size < 4) return false;
        auto type = u16(extra);
        size_t n = u16(extra + 2);
        if (n > size - 4) return false;
        if (type == 1) {
            if (found) return false;
            found = true;
            auto *value = extra + 4;
            size_t left = n;
            for (auto *field_value : {&length, &packed, &local}) {
                if (*field_value != ~0u) continue;
                if (left < 8) return false;
                *field_value = u64(value);
                value += 8;
                left -= 8;
            }
            if (disk == 65535) {
                if (left < 4) return false;
                disk = u32(value);
            }
        }
        extra += 4 + n;
        size -= 4 + n;
    }
    return (!need || found) && !disk;
}
long unpack_zip(Map &m, int root, Text<32768> *listing, Channel &channel, Selection &selection,
                Existing *existing) {
    size_t pos = m.size - 22;
    while (u32(m.p + pos) != 0x06054b50 || pos + 22 + u16(m.p + pos + 20) != m.size) {
        if (!pos || m.size - pos > 65557) return -EBADMSG;
        --pos;
    }
    const auto e = m.p + pos;
    U64 count = u16(e + 10), start = u32(e + 16), directory_size = u32(e + 12);
    if (u32(e + 4) || u16(e + 8) != count) return -EBADMSG;
    if (pos >= 20 && u32(e - 20) == 0x07064b50) {
        U64 offset = u64(e - 12);
        if (u32(e - 16) || u32(e - 4) != 1 || pos < 76 || offset > pos - 76) return -EBADMSG;
        const Byte *record = m.p + offset;
        if (u32(record) != 0x06064b50 || u64(record + 4) != pos - 32 - offset || u64(record + 16) ||
            u64(record + 24) != u64(record + 32) || (count != 65535 && count != u64(record + 32)) ||
            (directory_size != ~0u && directory_size != u64(record + 40)) ||
            (start != ~0u && start != u64(record + 48)))
            return -EBADMSG;
        count = u64(record + 32);
        directory_size = u64(record + 40);
        start = u64(record + 48);
        pos = size_t(offset);
    }
    if (count > max_entries || start > pos || directory_size != pos - start) return -EBADMSG;
    U64 off = start;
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
        auto flags = u16(c + 8);
        if ((flags & ~0x080f) || method == 99) return -EOPNOTSUPP;
        if (existing && ((flags & 1) || beneath(name, existing->incoming)))
            return (flags & 1) ? -EOPNOTSUPP : -EEXIST;
        U64 packed = u32(c + 20), length = u32(c + 24), local = u32(c + 42);
        if (!zip_fields(c + 46 + n, u16(c + 30), length, packed, local, u16(c + 34)) ||
            packed > start || local > start)
            return -EBADMSG;
        unsigned attrs = (u32(c + 38) >> 16) & 0170000;
        if (!safe(name) || (attrs && attrs != 0100000 && attrs != 0040000) ||
            (method != 0 && method != 8 && method != 12 && method != 14 && method != 20 &&
             method != 93 && method != 95 && method != 98) ||
            (name.ends_with('/') && length) || length > max_file ||
            (total += length) > max_archive || local + 30 > start)
            return -EBADMSG;
        auto h = m.p + local;
        U64 data = local + 30 + n + u16(h + 28);
        if (u32(h) != 0x04034b50 || u16(h + 8) != method || u16(h + 26) != n ||
            data + packed > start || u16(h + 6) != flags || __builtin_memcmp(c + 46, h + 30, n))
            return -EBADMSG;
        if (listing) {
            member_line(*listing, name, length);
            continue;
        }
        if (!selection.selected(name)) continue;
        if (selection.capture && length > 1048576) return -E2BIG;
        Byte *bytes = m.p + data;
        if (flags & 1) {
            Traditional zip;
            if (auto rc = zip.open(selection.password, bytes, packed, (flags & 8) ? h[11] : c[19],
                                   channel))
                return rc;
        }
        Map decoded;
        if (method) {
            if (!decoded.get(size_t(length + 1))) return -ENOMEM;
            bool valid;
            if (method == 8)
                valid = inflate({bytes, size_t(packed)}, decoded.p, size_t(length), channel);
            else if (method == 98)
                valid = unpack_ppmd(bytes, packed, decoded.p, length, nullptr, channel);
            else if (method == 12 || method == 20 || method == 93 || method == 95) {
                size_t produced{};
                auto decode = method == 12 ? unpack_bzip : method == 95 ? unpack_xz : unpack_zstd;
                valid = decode(bytes, packed, decoded.p, length, produced, channel) &&
                        produced == length;
            } else
                valid = unpack_zip_lzma(bytes, packed, decoded.p, length, bool(flags & 2), channel);
            if (!valid) return channel.cancelled() ? -ECANCELED : -EBADMSG;
            bytes = decoded.p;
        } else if (packed != length)
            return -EBADMSG;
        if (checksum(bytes, length) != u32(c + 16)) return -EBADMSG;
        if (existing) continue;
        if (auto rc = selection.extract(root, name, bytes, length)) return rc;
        channel.advance(length);
    }
    if (listing) totals(*listing, count, total);
    if (off != pos) return -EBADMSG;
    if (existing) {
        if (pos - start > max_index || !existing->central) return -E2BIG;
        existing->used = pos - start;
        existing->offset = start;
        existing->count = unsigned(count);
        existing->expanded = total;
        existing->comment.assign(View(reinterpret_cast<const char *>(e + 22), u16(e + 20)));
        if (!existing->comment.good) return -EOPNOTSUPP;
        __builtin_memcpy(existing->central, m.p + start, existing->used);
        if (!write(existing->output, m.p, start)) return -EIO;
    }
    return 0;
}
long unpack(int fd, int root, Text<32768> *listing, Channel &channel, Selection &selection,
            Existing *existing = nullptr) {
    Info file{};
    if (!inspect(fd, file) || !regular(file) || file.st_size < 22 ||
        U64(file.st_size) > max_container)
        return -EINVAL;
    Map m(size_t(file.st_size));
    if (!m.p || !pread(fd, m.p, m.size, 0)) return -EIO;
    if (!__builtin_memcmp(m.p, "7z\xbc\xaf\x27\x1c", 6)) {
        if (existing || m.size < 32 || m.p[6] || checksum(m.p + 12, 20) != u32(m.p + 8))
            return -EBADMSG;
        auto offset = u64(m.p + 12), size = u64(m.p + 20);
        if (offset > m.size - 32 || size != m.size - 32 - offset || size > max_index)
            return -EBADMSG;
        auto header = m.p + 32 + offset;
        if (checksum(header, size) != u32(m.p + 28)) return -EBADMSG;
        if (!size) return 0;
        seven::Reader reader{m.p + 32, offset, max_archive, max_file};
        auto rc = reader.walk({header, size}, listing != nullptr, channel,
                              [&](View name, Byte *data, size_t length) -> long {
                                  if (!safe(name)) return -EBADMSG;
                                  if (listing)
                                      member_line(*listing, name, length);
                                  else if (selection.selected(name)) {
                                      if (auto error = selection.extract(root, name, data, length))
                                          return error;
                                      channel.advance(length);
                                  }
                                  return 0;
                              });
        if (!rc && listing) totals(*listing, reader.entries, reader.expanded);
        return rc;
    }
    bool xz = !__builtin_memcmp(m.p,
                                "\xfd"
                                "7zXZ\0",
                                6);
    size_t first = 0;
    while (m.size - first >= 8 && (u32(m.p + first) & ~15u) == 0x184d2a50) {
        auto skip = u32(m.p + first + 4);
        if (skip > m.size - first - 8) return -EBADMSG;
        first += 8 + skip;
    }
    auto signature = m.size - first >= 4 ? u32(m.p + first) : 0u;
    bool lz4 = signature == 0x184d2204, zstd = signature == 0xfd2fb528;
    if (xz || zstd || lz4 || !__builtin_memcmp(m.p, "BZh", 3)) {
        if (existing) return -EOPNOTSUPP;
        Map output(max_container);
        if (!output.p) return -ENOMEM;
        size_t length = 0;
        auto decoder = xz ? unpack_xz : zstd ? unpack_zstd : lz4 ? unpack_lz4 : unpack_bzip;
        if (!decoder(m.p, m.size, output.p, output.size, length, channel))
            return channel.cancelled() ? -ECANCELED : -EBADMSG;
        return tar(output.p, length, root, listing, channel, selection);
    }
    if (m.p[0] == 31 && m.p[1] == 139)
        return existing ? -EOPNOTSUPP : gzip_tar(m.p, m.size, root, listing, channel, selection);
    if (m.size >= 1024 && (!m.p[0] || !__builtin_memcmp(m.p + 257, "ustar", 5)))
        return existing ? -EOPNOTSUPP : tar(m.p, m.size, root, listing, channel, selection);
    return unpack_zip(m, root, listing, channel, selection, existing);
}
struct TarWriter {
    int fd;
    Channel &job;
    U64 written{}, expanded{};
    unsigned count{};
    Map block{65536};
    static bool number(Byte *dest, unsigned digits, U64 value) {
        while (digits) {
            dest[--digits] = Byte('0' + (value & 7));
            value >>= 3;
        }
        return !value;
    }
    long append(int parent_fd, const char *name, View relative, unsigned depth) {
        if (job.cancelled()) return -ECANCELED;
        if (depth > 64 || !block.p) return -E2BIG;
        auto f = openat(parent_fd, name);
        if (!f) return f.n;
        Info s{};
        if (!inspect(f.n, s) || (!folder(s) && !regular(s))) return -EOPNOTSUPP;
        if (!relative.empty()) {
            auto size = folder(s) ? U64(0) : U64(s.st_size);
            auto padded = (size + 511) & ~U64(511);
            if (size > max_file || (expanded += size) > max_archive ||
                written + 512 + padded + 1024 > max_container || ++count > max_entries ||
                !safe(relative))
                return -E2BIG;
            Byte h[512]{};
            View leafname = relative;
            if (relative.size() > 100) {
                auto slash = relative.rfind('/', 155);
                if (slash == View::npos || !slash || relative.size() - slash - 1 > 100)
                    return -ENAMETOOLONG;
                __builtin_memcpy(h + 345, relative.data(), slash);
                leafname = part(relative, slash + 1);
            }
            __builtin_memcpy(h, leafname.data(), leafname.size());
            number(h + 100, 7, s.st_mode & 0777);
            number(h + 108, 7, 0);
            number(h + 116, 7, 0);
            if (!number(h + 124, 11, size) || !number(h + 136, 11, U64(s.st_mtime)))
                return -EOVERFLOW;
            __builtin_memset(h + 148, ' ', 8);
            h[156] = folder(s) ? '5' : '0';
            __builtin_memcpy(h + 257,
                             "ustar\0"
                             "00",
                             8);
            unsigned sum = 0;
            for (auto b : h) sum += b;
            number(h + 148, 6, sum);
            h[154] = 0;
            if (!write(fd, h, sizeof h)) return -EIO;
            for (U64 pos = 0; pos < size;) {
                if (job.cancelled()) return -ECANCELED;
                auto n = size_t(min<U64>(block.size, size - pos));
                if (!pread(f.n, block.p, n, pos) || !write(fd, block.p, n)) return -EIO;
                pos += n;
                job.advance(n);
            }
            Byte zeros[512]{};
            if (padded != size && !write(fd, zeros, padded - size)) return -EIO;
            written += 512 + padded;
        }
        if (folder(s)) {
            Directory entries(openat(f.n, ".", O_DIRECTORY | O_RDONLY));
            View child;
            while (entries.next(child)) {
                Path path(relative);
                if (!relative.empty()) path.ch('/');
                path.add(child);
                if (!path.good) return -ENAMETOOLONG;
                if (auto rc = append(f.n, child.data(), path, depth + 1)) return rc;
            }
            if (entries.error) return entries.error;
        }
        Info after{}, visible{};
        return inspect(f.n, after) && stable(s, after) && s.st_ctime == after.st_ctime &&
                       s.st_ctime_nsec == after.st_ctime_nsec && !info(parent_fd, name, visible) &&
                       same(s, visible)
                   ? 0
                   : -ESTALE;
    }
};
struct Writer {
    int fd;
    Channel &progress;
    Map index{max_index};
    U64 used{}, offset{}, expanded{};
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
                used + 46 + label.used + 12 > max_index)
                return -E2BIG;
            size_t size = folder(s) ? 0 : size_t(s.st_size);
            Map bytes;
            if (size && (!bytes.get(size) || !pread(input.n, bytes.p, size, 0))) return -EIO;
            if ((expanded += size) > max_archive ||
                offset + size + 30 + label.used + max_index > max_container)
                return -E2BIG;
            Byte local[30]{};
            put(local, 0x04034b50);
            put(local + 4, offset >= ~0u ? 45 : 20, 2);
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
            put(central + 42, min<U64>(offset, ~0u));
            if (offset >= ~0u) {
                put(central + 4, 0x32d, 2);
                put(central + 30, 12, 2);
                auto extra = central + 46 + label.used;
                put(extra, 1, 2);
                put(extra + 2, 8, 2);
                put(extra + 4, offset, 8);
                used += 12;
            }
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
long tar_write(int dir, const char *name, int stage, Channel &progress) {
    auto out = openat(stage, "new", O_CREAT | O_EXCL | O_RDWR);
    if (!out) return out.n;
    Info root{};
    if (auto rc = info(dir, name, root)) return rc;
    TarWriter writer{out.n, progress};
    if (auto rc = writer.append(dir, name, folder(root) ? View{} : View(name), 0)) return rc;
    Byte end[1024]{};
    return write(out.n, end, sizeof end) && out.sync() ? 0 : -EIO;
}
long zip_write(int dir, const char *name, int stage, Channel &progress, int original) {
    auto out = openat(stage, "new", O_CREAT | O_EXCL | O_RDWR);
    if (!out) return out.n;
    Info root{};
    if (info(dir, name, root)) return -EIO;
    Writer w{out.n, progress};
    Existing existing{View(name), out.n, w.index.p, 0, 0, 0, {}, 0};
    if (original >= 0) {
        Selection selection{};
        if (auto rc = unpack(original, -1, nullptr, progress, selection, &existing)) return rc;
        w.used = existing.used;
        w.offset = existing.offset;
        w.count = existing.count;
        w.expanded = existing.expanded;
    }
    if (auto rc = w.append(dir, name, folder(root) && original < 0 ? View{} : View(name), 0))
        return rc;
    if (w.offset + w.used + 98 + existing.comment.used > max_container) return -E2BIG;
    if (!write(out.n, w.index.p, w.used)) return -EIO;
    if (w.offset >= ~0u) {
        Byte trailer[76]{};
        put(trailer, 0x06064b50);
        put(trailer + 4, 44, 8);
        put(trailer + 12, 45, 2);
        put(trailer + 14, 45, 2);
        put(trailer + 24, w.count, 8);
        put(trailer + 32, w.count, 8);
        put(trailer + 40, w.used, 8);
        put(trailer + 48, w.offset, 8);
        put(trailer + 56, 0x07064b50);
        put(trailer + 64, w.offset + w.used, 8);
        put(trailer + 72, 1);
        if (!write(out.n, trailer, sizeof trailer)) return -EIO;
    }
    Byte end[22]{};
    put(end, 0x06054b50);
    put(end + 8, w.count, 2);
    put(end + 10, w.count, 2);
    put(end + 12, U32(w.used));
    put(end + 16, min<U64>(w.offset, ~0u));
    put(end + 20, U32(existing.comment.used), 2);
    return write(out.n, end, sizeof end) && print(existing.comment, out.n) && out.sync() ? 0 : -EIO;
}
// This path runs after the preview worker closes all descriptors.
bool document_cover(Map &contents, Map &picture, bool office) {
    if (contents.size < 22 || u32(contents.p) != 0x04034b50) return false;
    Selection selection{office ? View("docProps/thumbnail.jpeg") : View("Thumbnails/thumbnail.png"),
                        {}};
    selection.capture = &picture;
    Channel job{};
    return !unpack_zip(contents, -1, nullptr, job, selection, nullptr) && selection.found &&
           picture.size > 3;
}
// Read one text part only, using the same bounded header, length and CRC
// validation as extraction. Never create a path for document searches.
long read_document(int fd, View member, Map &document) {
    Byte magic[4];
    if (!pread(fd, magic, 4, 0) || u32(magic) != 0x04034b50) return -EBADMSG;
    Selection selection{member, {}};
    selection.capture = &document;
    Channel job{};
    if (auto rc = unpack(fd, -1, nullptr, job, selection)) return rc;
    if (!selection.found) return -ENOENT;
    auto data = reinterpret_cast<char *>(document.p);
    View input(data, document.size - 1);
    if (!valid_utf8(input) || input.find('\0') != View::npos) return -EBADMSG;
    size_t n = 0;
    while (!input.empty()) {
        if (input.front() == '<') {
            auto end = input.find('>');
            if (end == View::npos || input.starts_with("<!DOCTYPE") ||
                input.starts_with("<!ENTITY"))
                return -EBADMSG;
            auto tag = part(input, 0, end);
            if (tag == "</w:p" || tag == "</text:p" || tag == "</text:h" || tag == "<w:br/" ||
                tag == "<text:line-break/")
                data[n++] = ' ';
            input.remove_prefix(end + 1);
        } else if (input.front() == '&') {
            auto end = input.find(';');
            if (end == View::npos || end > 12) return -EBADMSG;
            auto key = part(input, 1, end - 1);
            char translated = key == "amp"    ? '&'
                              : key == "lt"   ? '<'
                              : key == "gt"   ? '>'
                              : key == "quot" ? '"'
                              : key == "apos" ? '\''
                                              : 0;
            if (translated)
                data[n++] = translated;
            else if (key.starts_with('#')) {
                bool hex = key.starts_with("#x");
                U64 scalar = 0;
                size_t length = 0;
                if (!parse(part(key, hex ? 2 : 1), scalar, hex ? 16 : 10) || !scalar ||
                    scalar > 0x10ffff ||
                    !infiltratr_utf8_encode_codepoint(U32(scalar), data + n, document.size - 1 - n,
                                                      &length))
                    return -EBADMSG;
                n += length;
            } else
                return -EBADMSG;
            input.remove_prefix(end + 1);
        } else {
            data[n++] = input.front();
            input.remove_prefix(1);
        }
    }
    data[n] = 0;
    return 0;
}
long zip_read(int dir, const char *name, int stage, Channel &progress, View member, View password) {
    Selection selection{member, password};
    if (!member.empty()) {
        if (!safe(member) || member.ends_with('/')) return -EINVAL;
        auto archive = openat(dir, name);
        if (!archive) return archive.n;
        if (auto rc = unpack(archive.n, stage, nullptr, progress, selection)) return rc;
        return selection.found ? 0 : -ENOENT;
    }
    if (auto rc = sys(__NR_mkdirat, stage, "new", 0700)) return rc;
    auto archive = openat(dir, name);
    auto dest = openat(stage, "new", O_DIRECTORY | O_RDONLY);
    if (!archive || !dest) return -EIO;
    long rc = unpack(archive.n, dest.n, nullptr, progress, selection);
    return rc ? rc : dest.sync() ? 0 : -EIO;
}
long archive_list(const Source &source, Channel &channel, Text<32768> &dest) {
    auto fd = os::open(source.path);
    Info current{};
    if (!fd || !inspect(fd.n, current) || !regular(current) || !stable(current, source.id))
        return -ESTALE;
    Selection selection{};
    if (auto rc = unpack(fd.n, -1, &dest, channel, selection)) return rc;
    return inspect(fd.n, current) && stable(current, source.id) ? 0 : -ESTALE;
}
} // namespace files
namespace files {
U32 crc32_bytes(const Byte *bytes, size_t n) { return checksum(bytes, n); }
bool unpack_deflate(const Byte *input, size_t size, Byte *output, size_t length,
                    const Channel &job) {
    return inflate({input, size}, output, length, job);
}
bool inflate_gzip(const Byte *bytes, size_t n, os::Map &out, size_t limit) {
    if (n < 18) return false;
    size_t size = u32(bytes + n - 4), used{};
    Channel job{};
    return size && size <= limit && out.get(size) && !gzip_data(bytes, n, out.p, size, used, job) &&
           used == size;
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
