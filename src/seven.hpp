// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "compressed.hpp"
#include <new>
namespace files {
U32 crc32_bytes(const Byte *, size_t);
namespace seven {
// 7z integers carry a run of high bits in the first byte, followed by
// that many low bytes in little-endian order. All offsets exclude the
// fixed 32-byte signature header.
struct Cursor {
    const Byte *data;
    size_t left;
    bool ok = true;
    const Byte *take(size_t size) {
        if (!ok || size > left) {
            ok = false;
            return nullptr;
        }
        auto p = data;
        data += size;
        left -= size;
        return p;
    }
    unsigned byte() {
        auto p = take(1);
        return p ? *p : 0;
    }
    U64 fixed(unsigned width) {
        auto p = take(width);
        U64 v = 0;
        if (p)
            while (width) v = (v << 8) | p[--width];
        return v;
    }
    U64 integer() {
        unsigned first = byte(), mask = 128;
        U64 value = 0;
        for (unsigned j = 0; j < 8; ++j) {
            if (!(first & mask)) return value | (U64(first & (mask - 1)) << (8 * j));
            value |= U64(byte()) << (8 * j);
            mask >>= 1;
        }
        return value;
    }
};
inline bool flag(const Byte *mask, unsigned i) { return mask && (mask[i / 8] & (128 >> (i % 8))); }
struct Digest {
    bool present{};
    U32 crc{};
    bool check(const Byte *bytes, size_t length) const {
        return !present || crc32_bytes(bytes, length) == crc;
    }
};
struct Block {
    size_t start{}, packed{}, expanded{};
    unsigned codec{}, props{}, streams{};
    const Byte *properties{};
    Digest digest{}, wire{};
    StreamFilter filters[3]{};
    unsigned filter_count{};
    bool decode(const Byte *input, os::Map &out, const Channel &job) const {
        const auto *p = input + start;
        if (!wire.check(p, packed) || !out.get(expanded + 1)) return false;
        if (!codec) {
            if (packed != expanded) return false;
            __builtin_memcpy(out.p, p, packed);
        } else if (codec == 0x040108) {
            if (!unpack_deflate(p, packed, out.p, expanded, job)) return false;
        } else if (codec == 0x040202) {
            size_t used{};
            if (!unpack_bzip(p, packed, out.p, expanded, used, job) || used != expanded)
                return false;
        } else if (!unpack_raw_lzma(p, packed, out.p, expanded, properties, props, job))
            return false;
        for (unsigned i = 0; i < filter_count; ++i)
            if (!filters[i].apply(out.p, expanded, job)) return false;
        return digest.check(out.p, expanded);
    }
};
struct Part {
    size_t size{};
    Digest digest{};
};
struct Reader {
    static constexpr unsigned limit = 50000;
    const Byte *input;
    size_t payload, max_expanded, max_member;
    unsigned count{}, entries{};
    U64 expanded{};
    os::Map a{}, b{};
    Block *blocks{};
    Part *parts{};
    template <class Action> bool digests(Cursor &r, unsigned amount, Action action) {
        auto all = r.byte();
        auto present = all ? nullptr : r.take((amount + 7) / 8);
        if (!r.ok || all > 1) return false;
        for (unsigned i = 0; i < amount; ++i)
            if (all || flag(present, i)) action(i, Digest{true, U32(r.fixed(4))});
        return r.ok;
    }
    bool streams(Cursor &r, bool metadata) {
        if (r.byte() != 6) return false;
        auto start = r.integer(), total = r.integer();
        if (!total || total > (metadata ? 1 : limit) || start > payload || r.byte() != 9)
            return false;
        count = unsigned(total);
        entries = 0;
        expanded = 0;
        if (!a.get(count * sizeof(Block))) return false;
        blocks = ::new (a.p) Block[count]{};
        for (unsigned i = 0; i < count; ++i) {
            auto &block = blocks[i];
            block.start = start;
            block.packed = r.integer();
            if (!r.ok || block.packed > payload - start) return false;
            start += block.packed;
        }
        auto tag = r.byte();
        if (tag == 10) {
            if (!digests(r, count, [&](unsigned i, Digest d) { blocks[i].wire = d; })) return false;
            tag = r.byte();
        }
        if (tag || r.byte() != 7 || r.byte() != 11 || r.integer() != count || r.byte() != 0)
            return false;
        for (unsigned i = 0; i < count; ++i) {
            auto coders = r.integer();
            if (coders < 1 || coders > 4) return false;
            auto &block = blocks[i];
            block.filter_count = coders - 1;
            unsigned flags = r.byte(), width = flags & 15;
            if ((flags & 0xd0) || !width || width > 4) return false;
            for (unsigned j = 0; j < width; ++j) block.codec = (block.codec << 8) | r.byte();
            if (flags & 32) {
                auto n = r.integer();
                if (n > 5) return false;
                block.props = n;
                block.properties = r.take(n);
            }
            if (!r.ok || !((block.codec == 0x21 && block.props == 1) ||
                           (block.codec == 0x30101 && block.props == 5) ||
                           (!block.props &&
                            (!block.codec || block.codec == 0x040202 || block.codec == 0x040108))))
                return false;
            for (unsigned j = 0; j < block.filter_count; ++j) {
                unsigned code = 0;
                flags = r.byte();
                width = flags & 15;
                if ((flags & 0xd0) || !width || width > 4) return false;
                for (unsigned k = 0; k < width; ++k) code = (code << 8) | r.byte();
                auto size = flags & 32 ? r.integer() : 0;
                if (size > 4) return false;
                auto data = r.take(size);
                switch (code) {
                case 0x03030103:
                    code = 4;
                    break;
                case 0x03030205:
                    code = 5;
                    break;
                case 0x03030401:
                    code = 6;
                    break;
                case 0x03030501:
                    code = 7;
                    break;
                case 0x03030701:
                    code = 8;
                    break;
                case 0x03030805:
                    code = 9;
                    break;
                case 3:
                case 10:
                    break;
                default:
                    return false;
                }
                if (!r.ok || !block.filters[j].configure(code, data, size)) return false;
            }
            // Each filter must consume only the preceding coder's single output.
            unsigned seen = 0;
            for (unsigned j = 0; j < block.filter_count; ++j) {
                auto in = r.integer(), out = r.integer();
                if (out >= block.filter_count || in != out + 1 || (seen & (1u << out)))
                    return false;
                seen |= 1u << out;
            }
        }
        if (r.byte() != 12) return false;
        auto bound = metadata ? size_t(16) << 20 : max_expanded;
        for (unsigned i = 0; i < count; ++i) {
            auto n = r.integer();
            if (!r.ok || n > bound - expanded) return false;
            expanded += n;
            blocks[i].expanded = n;
            for (unsigned j = 0; j < blocks[i].filter_count; ++j)
                if (r.integer() != n || !r.ok) return false;
        }
        tag = r.byte();
        if (tag == 10) {
            if (!digests(r, count, [&](unsigned i, Digest d) { blocks[i].digest = d; }))
                return false;
            tag = r.byte();
        }
        if (tag) return false;
        bool sub = r.byte() == 8;
        tag = sub ? r.byte() : 0;
        unsigned digest_count = 0;
        for (unsigned i = 0; i < count; ++i) {
            U64 n = tag == 13 ? r.integer() : 1;
            if (!r.ok || !n || n > limit - entries) return false;
            blocks[i].streams = n;
            entries += n;
            if (n > 1 || !blocks[i].digest.present) digest_count += n;
        }
        if (tag == 13) tag = r.byte();
        if (!b.get(entries * sizeof(Part))) return false;
        parts = ::new (b.p) Part[entries]{};
        unsigned part = 0;
        for (unsigned i = 0; i < count; ++i) {
            auto &block = blocks[i];
            auto left = block.expanded;
            if (block.streams > 1 && tag != 9) return false;
            for (unsigned j = 1; j <= block.streams; ++j) {
                auto size = j == block.streams ? left : r.integer();
                if (!r.ok || size > left || (!metadata && size > max_member)) return false;
                parts[part].size = size;
                if (block.streams == 1) parts[part].digest = block.digest;
                ++part;
                left -= size;
            }
        }
        if (tag == 9) tag = r.byte();
        if (tag == 10) {
            os::Map mapping(sizeof(unsigned) * (entries + 1));
            if (!mapping.p) return false;
            auto targets = reinterpret_cast<unsigned *>(mapping.p);
            unsigned used = 0;
            for (unsigned i = 0; i < entries; ++i)
                if (!parts[i].digest.present) targets[used++] = i;
            if (used != digest_count || !digests(r, digest_count, [&](unsigned index, Digest d) {
                    parts[targets[index]].digest = d;
                }))
                return false;
            tag = r.byte();
        }
        return !tag && (!sub || !r.byte()) && r.ok;
    }
    template <class Action> long walk(Cursor r, bool list, const Channel &job, Action consume) {
        os::Map header;
        auto tag = r.byte();
        if (tag == 23) {
            if (!streams(r, true) || r.left || !blocks[0].decode(input, header, job) ||
                !parts[0].digest.check(header.p, expanded))
                return -EBADMSG;
            r = {header.p, expanded};
            tag = r.byte();
            count = entries = expanded = 0;
        }
        if (tag != 1) return -EBADMSG;
        tag = r.byte();
        if (!tag) return r.ok && !r.left ? 0 : -EBADMSG;
        if (tag == 4) {
            if (!streams(r, false)) return -EOPNOTSUPP;
            tag = r.byte();
        }
        if (tag != 5) return -EBADMSG;
        auto files = r.integer();
        if (!r.ok || files > limit || files < entries) return -EBADMSG;
        const Byte *empty = nullptr, *regular = nullptr;
        Cursor names{nullptr, 0};
        while ((tag = r.byte())) {
            auto size = r.integer();
            if (!r.ok || size > r.left) return -EBADMSG;
            Cursor property{r.take(size), size};
            if (tag == 14) {
                if (size != (files + 7) / 8 || empty) return -EBADMSG;
                empty = property.data;
            } else if (tag == 15) {
                if (!empty || regular || size != (files - entries + 7) / 8) return -EBADMSG;
                regular = property.data;
            } else if (tag == 17) {
                if (names.data || property.byte() || !property.ok) return -EBADMSG;
                names = property;
            } else if (tag == 21) {
                auto present = property.byte() ? nullptr : property.take((files + 7) / 8);
                if (property.byte() || !property.ok) return -EBADMSG;
                for (unsigned i = 0; i < files; ++i)
                    if (!present || flag(present, i)) {
                        U32 attr = property.fixed(4);
                        auto type = (attr >> 16) & 0170000;
                        if ((attr & 1024) || (type && type != 0100000 && type != 0040000))
                            return -EOPNOTSUPP;
                    }
                if (!property.ok || property.left) return -EBADMSG;
            } else if (tag != 18 && tag != 19 && tag != 20 && tag != 25)
                return -EOPNOTSUPP;
        }
        if (r.byte() || !r.ok || r.left || (!names.data && files)) return -EBADMSG;
        unsigned item = 0, folder = 0, stream = 0, blank = 0;
        size_t position = 0;
        os::Map bytes;
        for (unsigned i = 0; i < files; ++i) {
            if (job.cancelled()) return -ECANCELED;
            Path path;
            while (names.ok) {
                U32 code = names.fixed(2);
                if (!code) break;
                if (code >= 0xd800 && code <= 0xdbff) {
                    auto trail = names.fixed(2);
                    if (trail < 0xdc00 || trail > 0xdfff) return -EBADMSG;
                    code = 0x10000 + ((code - 0xd800) << 10) + trail - 0xdc00;
                }
                char utf[4];
                size_t length{};
                if (!infiltratr_utf8_encode_codepoint(code, utf, sizeof utf, &length) ||
                    !path.add({utf, length}).good)
                    return -EBADMSG;
            }
            if (!names.ok || path.empty() || path.view().ends_with('/')) return -EBADMSG;
            if (flag(empty, i)) {
                if (blank >= files - entries) return -EBADMSG;
                if (!flag(regular, blank++)) path.ch('/');
                if (long rc = consume(path.view(), nullptr, 0)) return rc;
                continue;
            }
            if (item >= entries || folder >= count) return -EBADMSG;
            auto &part = parts[item++];
            auto &block = blocks[folder];
            if (!stream && !list && !block.decode(input, bytes, job))
                return job.cancelled() ? -ECANCELED : -EBADMSG;
            auto data = list ? nullptr : bytes.p + position;
            if (!list && !part.digest.check(data, part.size)) return -EBADMSG;
            if (long rc = consume(path.view(), data, part.size)) return rc;
            position += part.size;
            if (++stream == block.streams) {
                ++folder;
                stream = 0;
                position = 0;
            }
        }
        if (names.left || item != entries || folder != count) return -EBADMSG;
        entries = files;
        return 0;
    }
};
} // namespace seven
} // namespace files
