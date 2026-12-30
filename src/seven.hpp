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
// In a 7z folder every input is supplied by a packed stream or by exactly
// one coder output. BCJ2 is the four-input exception to the usual linear chain.
struct Wire {
    size_t start{}, size{};
    Digest crc{};
};
struct Buffer {
    const Byte *data{};
    size_t size{};
    os::Map memory;
    bool allocate(size_t n) {
        if (!memory.get(n + 1)) return false;
        data = memory.p;
        size = n;
        return true;
    }
};
inline bool combine(const Buffer *s, Byte *dest, size_t size, const Channel &job) {
    if (s[0].size + s[1].size + s[2].size != size || ((s[1].size | s[2].size) & 3) ||
        s[3].size < 5 || s[3].data[0])
        return false;
    U32 code = 0, range = ~0u;
    size_t side[3]{}, bits = 1, out = 0;
    while (bits < 5) code = code * 256 + s[3].data[bits++];
    if (code == range) return false;
    unsigned prob[258];
    for (auto &p : prob) p = 1024;
    for (size_t i = 0; i < s[0].size; ++i) {
        if (!(i & 65535) && job.cancelled()) return false;
        Byte before = out ? dest[out - 1] : 0, op = s[0].data[i];
        dest[out++] = op;
        if (op != 0xe8 && op != 0xe9 && !(before == 15 && (op & 0xf0) == 0x80)) continue;
        unsigned &p = prob[op == 0xe8 ? before + 2 : unsigned(op == 0xe9)];
        U32 split = (range >> 11) * p;
        if (code < split) {
            range = split;
            p += (2048 - p) >> 5;
        } else {
            range -= split;
            code -= split;
            p -= p >> 5;
            auto lane = op == 0xe8 ? 1 : 2;
            if (side[lane] == s[lane].size || size - out < 4) return false;
            U32 target = 0;
            for (unsigned j = 0; j < 4; ++j) target = target * 256 + s[lane].data[side[lane]++];
            U32 delta = target - U32(out + 4);
            for (unsigned j = 0; j < 4; ++j, delta >>= 8) dest[out++] = Byte(delta);
        }
        if (range < (1u << 24)) {
            if (bits == s[3].size) return false;
            code = code * 256 + s[3].data[bits++];
            range <<= 8;
        }
    }
    return out == size && !code && bits == s[3].size;
}
struct Coder {
    static constexpr unsigned split = 0x0303011b;
    unsigned id{}, props{}, first{};
    size_t size{};
    const Byte *data{};
    StreamFilter filter{};
    unsigned inputs() const { return id == split ? 4 : 1; }
    bool parse(Cursor &r) {
        unsigned flags = r.byte(), width = flags & 15;
        if ((flags & 0xc0) || !width || width > 4) return false;
        while (width--) id = (id << 8) | r.byte();
        if (flags & 16) {
            if (r.integer() != inputs() || r.integer() != 1) return false;
        } else if (inputs() != 1)
            return false;
        U64 n = flags & 32 ? r.integer() : 0;
        if (n > 5) return false;
        data = r.take(props = unsigned(n));
        if (!r.ok) return false;
        unsigned kind;
        switch (id) {
        case 0:
        case 0x040108:
        case 0x040202:
        case split:
            return !props;
        case 0x21:
            return props == 1;
        case 0x30101:
        case 0x30401:
            return props == 5;
        case 0x03030103:
            kind = 4;
            break;
        case 0x03030205:
            kind = 5;
            break;
        case 0x03030401:
            kind = 6;
            break;
        case 0x03030501:
            kind = 7;
            break;
        case 0x03030701:
            kind = 8;
            break;
        case 0x03030805:
            kind = 9;
            break;
        case 3:
        case 10:
            kind = id;
            break;
        default:
            return false;
        }
        return filter.configure(kind, data, props);
    }
    bool run(Buffer *in, Byte *out, const Channel &job) const {
        auto p = in->data;
        auto n = in->size;
        if (filter.kind || !id) {
            if (n != size) return false;
            __builtin_memcpy(out, p, n);
            return !id || filter.apply(out, n, job);
        }
        if (id == split) return combine(in, out, size, job);
        if (id == 0x040108) return unpack_deflate(p, n, out, size, job);
        if (id == 0x040202) {
            size_t done{};
            return unpack_bzip(p, n, out, size, done, job) && done == size;
        }
        if (id == 0x30401) return unpack_ppmd(p, n, out, size, data, job);
        return unpack_raw_lzma(p, n, out, size, data, props, job);
    }
};
struct Block {
    static constexpr unsigned limit = 8;
    size_t expanded{};
    unsigned streams{}, count{}, root{};
    Digest digest{};
    const Wire *wire{};
    Coder nodes[limit]{};
    Byte edge[limit + 3]{};
    bool visit(unsigned at, unsigned &seen) const {
        if (at >= limit) return true;
        if (seen & (1u << at)) return false;
        seen |= 1u << at;
        const auto &node = nodes[at];
        for (unsigned j = 0; j < node.inputs(); ++j)
            if (!visit(edge[node.first + j], seen)) return false;
        return true;
    }
    bool parse(Cursor &r, const Wire *packed, unsigned &next, unsigned total) {
        auto amount = r.integer();
        if (!amount || amount > limit) return false;
        count = unsigned(amount);
        unsigned inputs = 0, bound = 0, consumers = 0;
        for (unsigned j = 0; j < count; ++j) {
            nodes[j].first = inputs;
            if (!nodes[j].parse(r)) return false;
            inputs += nodes[j].inputs();
        }
        unsigned lanes = inputs - count + 1;
        if (lanes > 4 || lanes > total - next) return false;
        for (unsigned j = 1; j < count; ++j) {
            auto in = r.integer(), from = r.integer();
            if (in >= inputs || from >= count || (bound & (1u << in)) || (consumers & (1u << from)))
                return false;
            edge[in] = Byte(from);
            bound |= 1u << in;
            consumers |= 1u << from;
        }
        wire = packed + next;
        next += lanes;
        for (unsigned j = 0; j < lanes; ++j) {
            auto in = lanes == 1 ? U64(__builtin_ctz(~bound)) : r.integer();
            if (in >= inputs || (bound & (1u << in))) return false;
            edge[in] = Byte(limit + j);
            bound |= 1u << in;
        }
        root = __builtin_ctz(~consumers);
        unsigned seen = 0;
        return r.ok && visit(root, seen) && seen == (1u << count) - 1;
    }
    bool produce(unsigned at, const Byte *input, Byte *out, const Channel &job) const {
        const auto &node = nodes[at];
        Buffer sources[4];
        for (unsigned j = 0; j < node.inputs(); ++j) {
            auto &src = sources[j];
            auto index = edge[node.first + j];
            if (index >= limit) {
                const auto &stream = wire[index - limit];
                src.data = input + stream.start;
                src.size = stream.size;
                if (!stream.crc.check(src.data, src.size)) return false;
            } else if (!src.allocate(nodes[index].size) ||
                       !produce(index, input, src.memory.p, job))
                return false;
        }
        return !job.cancelled() && node.run(sources, out, job);
    }
    bool decode(const Byte *input, os::Map &out, const Channel &job) const {
        return out.get(expanded + 1) && produce(root, input, out.p, job) &&
               digest.check(out.p, expanded);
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
    os::Map a{}, b{}, packed_table{};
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
        if (!total || total > 4u * (metadata ? 1 : limit) || start > payload || r.byte() != 9)
            return false;
        entries = 0;
        expanded = 0;
        if (!packed_table.get(total * sizeof(Wire))) return false;
        auto *wires = ::new (packed_table.p) Wire[total]{};
        for (unsigned i = 0; i < total; ++i) {
            auto &w = wires[i];
            w.start = start;
            w.size = r.integer();
            if (!r.ok || w.size > payload - start) return false;
            start += w.size;
        }
        auto tag = r.byte();
        if (tag == 10) {
            if (!digests(r, total, [&](unsigned i, Digest d) { wires[i].crc = d; })) return false;
            tag = r.byte();
        }
        if (tag || r.byte() != 7 || r.byte() != 11) return false;
        auto folders = r.integer();
        if (!folders || folders > total || folders > (metadata ? 1 : limit) || r.byte() != 0)
            return false;
        count = unsigned(folders);
        if (!a.get(count * sizeof(Block))) return false;
        blocks = ::new (a.p) Block[count]{};
        unsigned next = 0;
        for (unsigned i = 0; i < count; ++i)
            if (!blocks[i].parse(r, wires, next, total)) return false;
        if (next != total || r.byte() != 12) return false;
        auto bound = metadata ? size_t(16) << 20 : max_expanded;
        for (unsigned i = 0; i < count; ++i) {
            auto &block = blocks[i];
            for (unsigned j = 0; j < block.count; ++j) {
                auto n = r.integer();
                if (!r.ok || n > bound) return false;
                block.nodes[j].size = n;
            }
            block.expanded = block.nodes[block.root].size;
            if (block.expanded > bound - expanded) return false;
            expanded += block.expanded;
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
