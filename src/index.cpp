// SPDX-License-Identifier: GPL-3.0-or-later
#include "index.hpp"
#include "labels.hpp"
#include "privacy.hpp"
namespace files {
using namespace os;
namespace {
constexpr auto settings = "index-roots-v1", cache = "index-names-v1";
constexpr unsigned limit = 16 * 1024 * 1024;
using Cache = Text<limit + 1>;
struct Roots {
    Path paths[32];
    unsigned count{};
    RecordFile file;
    long load(bool edit) {
        if (auto rc = file.read(settings, edit)) return rc;
        if (!file.found) return 0;
        auto s = file.text;
        if (field(s, '\n') != "Roots 1") return -EBADMSG;
        while (!s.empty()) {
            if (count == 32) return -E2BIG;
            auto &p = paths[count];
            if (!decode(p, field(s, '\n')) || !p.view().starts_with('/') || p.view() == "/" ||
                resolve("/", p).view() != p.view())
                return -EBADMSG;
            for (unsigned i = 0; i < count; ++i)
                if (beneath(p, paths[i]) || beneath(paths[i], p)) return -EBADMSG;
            ++count;
        }
        return 0;
    }
};
// Only explicit, canonical roots can contribute results. Every intermediate
// component is opened separately and must still be a real directory.
Fd root_fd(View path) {
    auto fd = directory("/");
    path.remove_prefix(1);
    while (fd && !path.empty()) {
        Name item(field(path, '/'));
        if (!leaf(item)) return Fd(-EINVAL);
        fd = openat(fd.n, item.c(), O_RDONLY | O_DIRECTORY);
    }
    return fd;
}
Line stamp(const Info &s) {
    Line v;
    for (U64 x : {U64(s.st_dev), U64(s.st_ino), U64(s.st_mtime), U64(s.st_mtime_nsec),
                  U64(s.st_ctime), U64(s.st_ctime_nsec)})
        v.number(x, 16).ch('.');
    return v;
}
struct Block {
    View header, names;
};
struct Index {
    Cache &output;
    IndexStats &stats;
    IndexVisitor visitor;
    const Privacy &policy;
    Path private_path = state();
    static constexpr unsigned slots = 262144;
    Map blocks{slots * sizeof(Block)};
    unsigned visited{};
    Block *lookup(View key) {
        unsigned h = 0;
        for (auto c : key) h = h * 131 + Byte(c);
        auto table = reinterpret_cast<Block *>(blocks.p);
        for (unsigned i = 0; i < slots; ++i) {
            auto &b = table[(h + i) % slots];
            if (b.header.empty() || b.header == key) return &b;
        }
        return nullptr;
    }
    long parse_cache(View old) {
        if (!old.ends_with('\n')) return -EBADMSG;
        while (!old.empty()) {
            auto head = field(old, '\n');
            if (!head.starts_with("D\t")) return -EBADMSG;
            auto part_start = old;
            while (old.starts_with("F\t")) {
                auto name = field(old, '\n');
                Name n;
                if (!decode(n, part(name, 2)) || !leaf(n) || n.view().starts_with('.'))
                    return -EBADMSG;
            }
            auto b = lookup(head);
            if (!b || !b->header.empty()) return -EBADMSG;
            *b = {head, part(part_start, 0, part_start.size() - old.size())};
        }
        return 0;
    }
    long walk(Directory &d, View path, const Info &id, unsigned depth) {
        if (depth > 63) return -E2BIG;
        Text<12500> header("D\t");
        header.add(stamp(id)).ch('\t');
        encode(header, path);
        auto block = lookup(header);
        size_t marker = output.used + 2;
        output.add(header).ch('\n');
        auto begin = output.used;
        bool reusable = block && !block->header.empty();
        // Revoking file permission does not change the parent timestamp.
        // Recheck cached names before copying them to the new generation.
        // The invalidated stamp forces a fresh listing after an access change.
        if (!output.good) return -E2BIG;
        View cached = reusable ? block->names : View{};
        if (reusable)
            ++stats.reused;
        else
            ++stats.scanned;
        for (;;) {
            Name name;
            if (reusable) {
                if (cached.empty()) break;
                if (!decode(name, part(field(cached, '\n'), 2)) || !leaf(name)) return -EBADMSG;
            } else {
                View raw;
                if (!d.next(raw)) break;
                if (raw.starts_with('.')) continue;
                name.assign(raw);
            }
            Path child = join(path, name);
            if (child.empty()) return -ENAMETOOLONG;
            if (!policy.permits(child) || beneath(child, private_path)) continue;
            Info entry{};
            if (info(d.fd.n, name.c(), entry) ||
                sys(__NR_faccessat2, d.fd.n, name.c(), folder(entry) ? 5 : 4,
                    AT_EACCESS | AT_SYMLINK_NOFOLLOW)) {
                output.data[marker] = '!';
                continue;
            }
            if (entry.st_dev != id.st_dev || (!folder(entry) && !regular(entry))) continue;
            output.add("F\t");
            encode(output, name);
            output.ch('\n');
            if (!output.good) return -E2BIG;
        }
        if (d.error) return d.error;
        auto names = part(output.view(), begin);
        while (!names.empty()) {
            if (++visited > Catalogue::capacity) return -E2BIG;
            Name n;
            if (!decode(n, part(field(names, '\n'), 2)) || !leaf(n)) return -EBADMSG;
            auto child = join(path, n);
            if (child.empty() || !policy.permits(child) || beneath(child, private_path)) continue;
            Info item{};
            if (info(d.fd.n, n.c(), item)) {
                ++stats.missing;
                continue;
            }
            if (item.st_dev != id.st_dev || (!folder(item) && !regular(item))) continue;
            if (sys(__NR_faccessat2, d.fd.n, n.c(), folder(item) ? 5 : 4,
                    AT_EACCESS | AT_SYMLINK_NOFOLLOW))
                continue;
            if (visitor.entry) {
                auto rc = visitor.entry(visitor.context, d.fd.n, n, child, item);
                if (rc) return rc;
            }
            if (folder(item)) {
                Directory sub(openat(d.fd.n, n.c(), O_RDONLY | O_DIRECTORY));
                Info held{};
                if (!sub.fd || !inspect(sub.fd.n, held) || !same(held, item) ||
                    !policy.permits_directory(sub.fd.n, child)) {
                    ++stats.missing;
                    continue;
                }
                if (auto rc = walk(sub, child, held, depth + 1)) return rc;
            }
        }
        Info after{};
        if (!inspect(d.fd.n, after) || stamp(after).view() != stamp(id).view()) return -ESTALE;
        return 0;
    }
};
} // namespace
long index_root(View path, bool add, bool toggle) {
    Roots roots;
    if (auto rc = roots.load(true)) return rc;
    if (!path.starts_with('/') || path == "/" || resolve("/", path).view() != path) return -EINVAL;
    bool found = false;
    Text<400000> next("Roots 1\n");
    for (unsigned i = 0; i < roots.count; ++i) {
        auto p = roots.paths[i].view();
        if (p == path) {
            found = true;
            continue;
        }
        if (beneath(p, path) || beneath(path, p)) return -EEXIST;
        encode(next, p);
        next.ch('\n');
    }
    if (toggle) add = !found;
    if (found == add) return found ? -EEXIST : -ENOENT;
    if (add) {
        if (roots.count == 32) return -E2BIG;
        Privacy policy;
        auto dir = root_fd(path);
        if (!dir || !policy.permits_directory(dir.n, path) || beneath(path, state()))
            return -EACCES;
        encode(next, path);
        next.ch('\n');
    }
    // Drop obsolete names before committing a change to the set of roots.
    Line anchored("/proc/self/fd/");
    anchored.number(roots.file.dir.n).ch('/').add(cache);
    if (auto rc = infiltratr_unlink_durable(anchored.c(), true)) return -rc;
    return roots.file.save(settings, next);
}
long clear_index() {
    RecordFile guard;
    guard.capacity = limit;
    if (auto rc = guard.read(cache, true, true)) return rc;
    Line anchored("/proc/self/fd/");
    anchored.number(guard.dir.n).ch('/').add(cache);
    return -infiltratr_unlink_durable(anchored.c(), true);
}
long index_refresh(bool rebuild, IndexStats &stats, IndexVisitor visitor) {
    RecordFile storage;
    storage.capacity = limit;
    if (auto rc = storage.read(cache, true, rebuild)) return rc;
    Roots roots;
    if (auto rc = roots.load(false)) return rc;
    if (!roots.count) return -ENOENT;
    Privacy policy;
    if (!policy.valid) return -EUCLEAN;
    Map bytes(sizeof(Cache));
    if (!bytes.p) return -ENOMEM;
    auto &output = *::new (bytes.p) Cache;
    output.add("Index 1\n");
    // Changing exclusions invalidates every directory block. Never write
    // the names of private locations into the derived index.
    output.add("Policy\t").add(stamp(policy.revision())).ch('\n');
    output.add("Names\n");
    Index index{output, stats, visitor, policy};
    if (!index.blocks.p) return -ENOMEM;
    ::new (index.blocks.p) Block[Index::slots]{};
    if (!rebuild && storage.found) {
        if (!storage.text.starts_with("Index 1\n")) return -EBADMSG;
        if (storage.text.starts_with(output.view()) && storage.text.size() > output.used)
            if (auto rc = index.parse_cache(part(storage.text, output.used))) return rc;
    }
    for (unsigned i = 0; i < roots.count; ++i) {
        View path = roots.paths[i];
        if (!policy.permits(path) || beneath(path, index.private_path)) continue;
        Directory dir(root_fd(path));
        Info id{};
        if (!dir.fd || !inspect(dir.fd.n, id) || !policy.permits_directory(dir.fd.n, path)) {
            ++stats.missing;
            continue;
        }
        if (auto rc = index.walk(dir, path, id, 0)) return rc;
    }
    if (output.view() == storage.text) return 0;
    // This is a replaceable cache, unlike the edit-in-place user records.
    // Serialize with their directory lock and anchor the path to that fd.
    Line anchored("/proc/self/fd/");
    anchored.number(storage.dir.n).ch('/').add(cache);
    return -infiltratr_atomic_file_write_bytes(anchored.c(), INFILTRATR_ATOMIC_FILE_PRIVATE,
                                               output.c(), output.used);
}
} // namespace files
