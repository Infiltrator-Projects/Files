// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue.hpp"
#include "language.hpp"
#include "commands.hpp"
#include "privacy.hpp"
#include "labels.hpp"
#include "index.hpp"
#include <linux/stat.h>
#include <linux/inotify.h>
#include "launch.hpp"
namespace files {
using namespace os;
bool glob(View text, View pattern, bool sensitive) {
    size_t i = 0, j = 0, star = View::npos, resume = 0;
    while (i < text.size()) {
        if (j < pattern.size() && pattern[j] == '*') {
            star = j++;
            resume = i;
            continue;
        }
        if (j < pattern.size() &&
            (pattern[j] == '?' ||
             (sensitive ? text[i] == pattern[j] : lower(text[i]) == lower(pattern[j])))) {
            ++i;
            if (pattern[j++] == '?')
                while (i < text.size() && (Byte(text[i]) & 192) == 128) ++i;
            continue;
        }
        if (star == View::npos) return false;
        i = ++resume;
        j = star + 1;
    }
    while (j < pattern.size() && pattern[j] == '*') ++j;
    return j == pattern.size();
}
namespace {
struct Query {
    View needle;
    // Plain files share one bounded mapping for this scan. Document readers
    // own their decoded buffer separately, so no view survives a file.
    mutable Map plain;
    size_t shift[256];
    Byte key(char c) const { return Byte(sensitive ? c : lower(c)); }
    bool contains(View body) const {
        const auto n = needle.size();
        if (n < 3) return match(body, needle, sensitive);
        // Horspool's shift is based on the last aligned byte even if the
        // comparison failed earlier. Folding uses the normal search rules.
        for (size_t end = n - 1; end < body.size();) {
            Byte last = key(body[end]);
            if (last == key(needle.back())) {
                size_t start = end - (n - 1), j = 0;
                while (j < n - 1 && key(body[start + j]) == key(needle[j])) ++j;
                if (j == n - 1) return true;
            }
            end += shift[last];
        }
        return false;
    }
    const Privacy *privacy{};
    bool sensitive = false;
    Labels labels;
    View scope;
    bool recursive = false;
    enum Mode {
        Contains,
        Location,
        Mime,
        Exact,
        Pattern,
        Content,
        Directory,
        Regular,
        Larger,
        Smaller,
        Tag,
        Duplicates,
        Owner,
        Since,
        Before
    } mode{};
    U64 bound{};
    explicit Query(View q, bool deep) : needle(q), recursive(deep) {
        if (q.starts_with("case:")) {
            sensitive = true;
            q.remove_prefix(5);
            needle = q;
        }
        if (q.starts_with("in:")) {
            mode = Location;
            needle.remove_prefix(3);
        } else if (q.starts_with("type:")) {
            mode = Mime;
            needle.remove_prefix(5);
        } else if (q.starts_with("collection:")) {
            mode = Tag;
            needle.remove_prefix(11);
        } else if (q.starts_with("tag:")) {
            mode = Tag;
            needle.remove_prefix(4);
        } else if (q.starts_with("dup:")) {
            mode = Duplicates;
            needle.remove_prefix(4);
        } else if (q.starts_with("uid:") && parse(part(q, 4), bound))
            mode = Owner;
        else if (q.starts_with("since:") && parse(part(q, 6), bound))
            mode = Since;
        else if (q.starts_with("before:") && parse(part(q, 7), bound))
            mode = Before;
        else if (q.starts_with("text:")) {
            mode = Content;
            needle.remove_prefix(5);
        } else if (q.starts_with("dir:")) {
            mode = Directory;
            needle.remove_prefix(4);
        } else if (q.starts_with("file:")) {
            mode = Regular;
            needle.remove_prefix(5);
        } else if (q.starts_with('=')) {
            mode = Exact;
            needle.remove_prefix(1);
        } else if ((q.starts_with('>') || q.starts_with('<')) && parse(part(q, 1), bound))
            mode = q.front() == '>' ? Larger : Smaller;
        else if (q.find('*') != q.npos || q.find('?') != q.npos)
            mode = Pattern;
        if (mode == Content && needle.size() >= 3) {
            for (auto &distance : shift) distance = needle.size();
            for (size_t i = 0; i + 1 < needle.size(); ++i)
                shift[key(needle[i])] = needle.size() - 1 - i;
        }
    }
    bool accepts(int dir, View name, const Info &s, unsigned &skipped) const {
        switch (mode) {
        case Location:
        case Tag:
            return true;
        case Mime:
            return match(folder(s) ? View("inode/directory")
                         : link(s) ? View("inode/symlink")
                                   : mime_type(name),
                         needle, sensitive);
        case Exact:
            return needle.size() == name.size() && match(name, needle, sensitive);
        case Pattern:
            return glob(name, needle, sensitive);
        case Directory:
            return folder(s) && match(name, needle, sensitive);
        case Owner:
            return s.st_uid == bound;
        case Since:
            return long(s.st_mtime) >= 0 && U64(s.st_mtime) >= bound;
        case Before:
            return long(s.st_mtime) < 0 || U64(s.st_mtime) < bound;
        case Duplicates:
        case Regular:
            return regular(s) && match(name, needle, sensitive);
        case Larger:
            return regular(s) && U64(s.st_size) > bound;
        case Smaller:
            return regular(s) && U64(s.st_size) < bound;
        case Content: {
            if (!regular(s)) return false;
            bool writer = name.ends_with(".docx");
            bool packaged = writer || name.ends_with(".odt") || name.ends_with(".ods");
            if (s.st_size < 0 || s.st_size > (packaged ? 16 : 1) * 1048576) {
                ++skipped;
                return false;
            }
            auto fd = openat(dir, name.data(), O_RDONLY | O_NOATIME);
            if (!fd && (fd.n == -EPERM || fd.n == -EINVAL)) fd = openat(dir, name.data());
            Info id{};
            Map document;
            Map &memory = packaged ? document : plain;
            if (!fd || !inspect(fd.n, id) || !stable(s, id)) {
                ++skipped;
                return false;
            }
            if (packaged) {
                if (read_document(fd.n, writer ? "word/document.xml" : "content.xml", memory)) {
                    ++skipped;
                    return false;
                }
            } else if ((memory.size < size_t(s.st_size) + 1 &&
                        !memory.get(max<size_t>(65536, size_t(s.st_size) + 1))) ||
                       !pread(fd.n, memory.p, size_t(s.st_size), 0)) {
                ++skipped;
                return false;
            }
            auto buffer = reinterpret_cast<char *>(memory.p);
            View body = packaged ? View(buffer) : View(buffer, size_t(s.st_size));
            Info current{};
            if (info(dir, name.data(), current) || !stable(current, s) ||
                sys(__NR_faccessat2, dir, name.data(), 4, AT_EACCESS | AT_SYMLINK_NOFOLLOW)) {
                ++skipped;
                return false;
            }
            if (!inspect(fd.n, id) || !stable(s, id) || s.st_ctime != id.st_ctime ||
                s.st_ctime_nsec != id.st_ctime_nsec || body.find('\0') != body.npos ||
                !valid_utf8(body)) {
                ++skipped;
                return false;
            }
            return contains(body);
        }
        default:
            return match(name, needle, sensitive);
        }
    }
};
bool descend(Catalogue &c, Directory &d, const Query &q, const Options &options, View prefix,
             U64 volume, unsigned depth) {
    View raw;
    while (d.next(raw)) {
        if (c.visited == c.capacity) {
            c.error = -E2BIG;
            return false;
        }
        ++c.visited;
        if (!options.hidden && raw.starts_with('.')) continue;
        // Only a definitely non-directory entry can be discarded up front.
        // Unknown d_type filesystems still take the normal stat path.
        if (q.mode == Query::Exact && d.kind == 8 &&
            (raw.size() != q.needle.size() || !match(raw, q.needle, q.sensitive)))
            continue;
        Info s{};
        if (info(d.fd.n, raw.data(), s)) {
            ++c.skipped;
            continue;
        }
        Path relative(prefix);
        if (!prefix.empty()) relative.ch('/');
        relative.add(raw);
        if (!relative.good) {
            ++c.skipped;
            continue;
        }
        // A search must not disclose matches or snippets from inaccessible
        // items. Normal browsing still lists directory entries by name.
        if (q.privacy && sys(__NR_faccessat2, d.fd.n, raw.data(), folder(s) ? 5 : 4,
                             AT_EACCESS | AT_SYMLINK_NOFOLLOW))
            continue;
        bool tag_ok = true;
        if (q.privacy && (q.privacy->count || q.mode == Query::Tag || q.mode == Query::Location)) {
            Path absolute(q.scope);
            if (q.scope != "/") absolute.ch('/');
            absolute.add(relative);
            if (!absolute.good) {
                ++c.skipped;
                continue;
            }
            if (!q.privacy->permits(absolute)) continue;
            if (q.mode == Query::Location) tag_ok = match(parent(absolute), q.needle, q.sensitive);
            if (q.mode == Query::Tag) tag_ok = q.labels.has(absolute, q.needle, q.sensitive);
        }
        if (tag_ok && q.accepts(d.fd.n, raw, s, c.skipped)) {
            if (c.space - c.used <= relative.used ||
                (q.mode == Query::Duplicates ? c.count == 4096 : q.recursive && c.count == 500)) {
                c.error = -E2BIG;
                return false;
            }
            auto &row = c.rows[c.count++];
            row = {s, c.used, U16(relative.used), false};
            __builtin_memcpy(c.names + c.used, relative.c(), relative.used + 1);
            c.used += unsigned(relative.used) + 1;
            row.mount = s.st_dev != volume;
            if (link(s)) {
                Info target{};
                auto rc = sys(__NR_newfstatat, d.fd.n, raw.data(), &target, 0);
                row.broken = rc == -ENOENT || rc == -ENOTDIR || rc == -ELOOP;
            }
            struct statx detail{};
            if (!sys(__NR_statx, d.fd.n, raw.data(), AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT,
                     STATX_BTIME | STATX_INO, &detail) &&
                detail.stx_ino == s.st_ino && (detail.stx_mask & STATX_BTIME)) {
                row.birth_known = true;
                row.birth = detail.stx_btime.tv_sec;
            }
            if (q.mode != Query::Duplicates && (c.count == 1 || !(c.count % 64)))
                __atomic_store_n(&c.published, c.count, __ATOMIC_RELEASE);
        }
        if (q.recursive && folder(s) && volume == s.st_dev) {
            if (depth >= 63) {
                ++c.skipped;
                continue;
            }
            Directory sub(openat(d.fd.n, raw.data(), O_DIRECTORY | O_RDONLY));
            Info held{};
            if (!sub.fd || !inspect(sub.fd.n, held) || !same(held, s)) {
                ++c.skipped;
                continue;
            }
            if (!descend(c, sub, q, options, relative, volume, depth + 1)) return false;
        }
    }
    if (d.error) {
        if (depth)
            ++c.skipped;
        else
            c.error = d.error;
    }
    return true;
}
} // namespace
void Catalogue::scan(View root, View query, const Options &options, bool recursive,
                     const SelectionScope *scope) {
    count = used = visited = skipped = 0;
    error = 0;
    Directory d(directory(root));
    Info s{};
    if (!d.fd)
        error = d.fd.n;
    else if (!inspect(d.fd.n, s))
        error = -EIO;
    else {
        directory_id = s;
        bool indexed = recursive && root == "/" && query.starts_with("all:");
        Query q(indexed ? part(query, 4) : query, recursive);
        if (recursive || !query.empty()) {
            Privacy policy;
            q.privacy = &policy;
            q.scope = root;
            if (q.mode == Query::Tag && q.labels.load())
                error = -EBADMSG;
            else if (!policy.valid)
                error = -EUCLEAN;
            else if (indexed) {
                struct Results {
                    Catalogue &list;
                    Query &test;
                } results{*this, q};
                IndexStats stats;
                error = index_refresh(
                    false, stats,
                    {&results,
                     [](void *data, int fd, View name, View absolute, const Info &id) -> long {
                         auto &[list, test] = *static_cast<Results *>(data);
                         ++list.visited;
                         if (test.mode == Query::Location &&
                             !match(parent(absolute), test.needle, test.sensitive))
                             return 0;
                         if (test.mode == Query::Tag &&
                             !test.labels.has(absolute, test.needle, test.sensitive))
                             return 0;
                         if (!test.accepts(fd, name, id, list.skipped)) return 0;
                         auto rel = part(absolute, 1);
                         if (list.count == (test.mode == Query::Duplicates ? 4096U : 500U) ||
                             rel.size() >= list.space - list.used) {
                             // Finish removing stale records even when the display fills.
                             ++list.skipped;
                             return 0;
                         }
                         list.rows[list.count++] = {id, list.used, U16(rel.size()), false};
                         __builtin_memcpy(list.names + list.used, rel.data(), rel.size());
                         list.used += unsigned(rel.size());
                         list.names[list.used++] = 0;
                         return 0;
                     }});
                skipped += stats.missing;
                if (q.mode == Query::Duplicates) duplicates(d.fd.n);
            } else if (!policy.permits_directory(d.fd.n, root))
                error = -EACCES;
            else if (scope && recursive && scope->count) {
                for (unsigned i = 0; i < scope->count; ++i) {
                    auto leafname = scope->folders[i].view();
                    auto path = join(root, leafname);
                    if (path.empty() || !policy.permits(path)) continue;
                    Directory sub(openat(d.fd.n, scope->folders[i].c(), O_RDONLY | O_DIRECTORY));
                    Info here{};
                    if (!sub.fd || !inspect(sub.fd.n, here) || !same(here, scope->ids[i]) ||
                        !policy.permits_directory(sub.fd.n, path)) {
                        ++skipped;
                        continue;
                    }
                    if (!descend(*this, sub, q, options, leafname, here.st_dev, 0)) break;
                }
            } else
                descend(*this, d, q, options, {}, s.st_dev, 0);
        } else
            descend(*this, d, q, options, {}, s.st_dev, 0);
    }
    if (query.starts_with("dup:") || query.starts_with("case:dup:")) duplicates(d.fd.n);
    __atomic_store_n(&ready, 1, __ATOMIC_RELEASE);
}
void Catalogue::sort(unsigned *indices, unsigned n, const Options &opts) const {
    for (unsigned i = 0; i < n; i++) indices[i] = i;
    const auto order = current_alphabet();
    auto less = [&](unsigned x, unsigned y) {
        const auto &a = rows[x].id;
        const auto &b = rows[y].id;
        if (opts.folders_first && folder(a) != folder(b)) return folder(a);
        int cmp = 0;
        auto compare = [](U64 u, U64 v) { return u > v ? 1 : u < v ? -1 : 0; };
        if (opts.group == 1 && type(a) != type(b)) return type(a) < type(b);
        if (opts.group == 2) {
            auto group = [](U64 size) {
                return size == 0 ? 0 : size < 1048576 ? 1 : size < 1073741824 ? 2 : 3;
            };
            if (group(a.st_size) != group(b.st_size)) return group(a.st_size) < group(b.st_size);
        }
        switch (opts.sort) {
        case Order::Created:
            if (rows[x].birth_known != rows[y].birth_known) return rows[x].birth_known;
            if (rows[x].birth_known)
                cmp = rows[y].birth > rows[x].birth ? 1 : rows[y].birth < rows[x].birth ? -1 : 0;
            break;
        case Order::Kind:
            cmp = compare(type(a), type(b));
            break;
        case Order::Size:
            cmp = compare(a.st_size, b.st_size);
            break;
        case Order::Modified:
            cmp = compare(b.st_mtime, a.st_mtime);
            break;
        default:
            break;
        }
        if (!cmp) cmp = collate(name(x), name(y), order);
        return opts.reverse ? cmp > 0 : cmp < 0;
    };
    // Heap-sort indices. Entry identity and selection never move.
    auto sink = [&](unsigned i, unsigned length) {
        auto value = indices[i];
        while (2 * i + 1 < length) {
            unsigned j = 2 * i + 1;
            if (j + 1 < length && less(indices[j], indices[j + 1])) ++j;
            if (!less(value, indices[j])) break;
            indices[i] = indices[j];
            i = j;
        }
        indices[i] = value;
    };
    for (unsigned i = n / 2; i;) sink(--i, n);
    while (n > 1) {
        --n;
        auto save = indices[0];
        indices[0] = indices[n];
        indices[n] = save;
        sink(0, n);
    }
}
void List::mark_matching(View expression) {
    Query query(expression, false);
    unsigned skipped = 0;
    bool metadata = query.mode == Query::Since || query.mode == Query::Before ||
                    query.mode == Query::Larger || query.mode == Query::Smaller ||
                    query.mode == Query::Owner || query.mode == Query::Directory ||
                    query.mode == Query::Regular || query.mode == Query::Exact;
    for (unsigned i = 0; i < size; ++i)
        mark(i, metadata ? query.accepts(-1, name(i), item(i).id, skipped)
                         : glob(name(i), query.needle, query.sensitive));
}
unsigned List::marked() const { return marked_count; }
void List::mark(unsigned index, bool value) {
    if (index >= size) return;
    changed = true;
    range = false;
    auto &e = item(index);
    if (e.marked == value) return;
    e.marked = value;
    if (value)
        ++marked_count;
    else
        --marked_count;
}
void List::clear() {
    changed = true;
    range = false;
    if (!marked_count) return;
    for (unsigned i = 0; i < size; i++) item(i).marked = false;
    marked_count = 0;
}
bool List::select(View raw) {
    for (unsigned i = 0; i < size; i++)
        if (name(i) == raw) {
            range = false;
            cursor = anchor = i;
            return true;
        }
    return false;
}
Path List::full(unsigned n) const {
    Path path(location);
    if (path.view() != "/") path.ch('/');
    path.add(name(n));
    return path;
}
void List::move(int pos, bool extend) {
    if (!size) return;
    auto previous = cursor;
    cursor = unsigned(max(0, min(pos, int(size - 1))));
    if (extend) {
        // Only touch the changed span when extending an existing range.
        if (!range) {
            clear();
            previous = anchor;
        }
        for (unsigned i = min(previous, cursor); i <= max(previous, cursor); ++i)
            mark(i, i >= min(cursor, anchor) && i <= max(cursor, anchor));
        range = true;
    } else {
        anchor = cursor;
        clear();
    }
}
void List::cancel() {
    retire_reader(child);
    child = 0;
    loading = false;
    size = marked_count = 0;
    range = changed = false;
    catalogue = nullptr;
    shared.release();
}
void Catalogue::restore_marks(const Catalogue &previous) {
    // This is evaluated by the listing worker. The parent keeps only its
    // new mapping, and a selection made while loading takes precedence.
    constexpr unsigned slots = 262144;
    Map memory(slots * sizeof(unsigned));
    if (!memory.p) {
        ++skipped;
        return;
    }
    auto table = reinterpret_cast<unsigned *>(memory.p);
    auto hash = [](View v) {
        U32 n = 2166136261;
        for (char b : v) n = (n ^ Byte(b)) * 16777619;
        return n & (slots - 1);
    };
    for (unsigned i = 0; i < previous.count; ++i)
        if (previous.rows[i].marked) {
            auto slot = hash(previous.name(i));
            while (table[slot]) slot = (slot + 1) & (slots - 1);
            table[slot] = i + 1;
        }
    for (unsigned i = 0; i < count; ++i) {
        auto current = name(i);
        auto slot = hash(current);
        while (table[slot]) {
            auto j = table[slot] - 1;
            if (current == previous.name(j)) {
                restore[i] = stable(rows[i].id, previous.rows[j].id);
                break;
            }
            slot = (slot + 1) & (slots - 1);
        }
    }
}
// Restore only names present in a fresh non-recursive scan. An ordinary
// refresh still uses restore_marks and checks the original file identity.
void Catalogue::restore_names(View selected) {
    constexpr unsigned slots = 2 * Pane::selection_limit;
    View table[slots]{};
    auto hash = [](View name) {
        U32 n = 2166136261;
        for (char b : name) n = (n ^ Byte(b)) * 16777619;
        return n & (slots - 1);
    };
    for (unsigned n = 0; n < Pane::selection_limit && !selected.empty(); ++n) {
        View entry = field(selected, '\0');
        if (!leaf(entry)) return;
        auto slot = hash(entry);
        while (!table[slot].empty() && table[slot] != entry) slot = (slot + 1) & (slots - 1);
        table[slot] = entry;
    }
    for (unsigned i = 0; i < count; ++i) {
        auto current = name(i);
        auto slot = hash(current);
        while (!table[slot].empty()) {
            if (current == table[slot]) {
                restore[i] = true;
                break;
            }
            slot = (slot + 1) & (slots - 1);
        }
    }
}
bool List::start(View root, View query, const Options &options, bool recursive, int monitor,
                 const SelectionScope *scope, const Catalogue *carried, View selected) {
    Shared previous;
    if (location.view() == root && catalogue && !loading && marked_count) {
        previous.data = shared.data;
        previous.bytes = shared.bytes;
        shared.data = nullptr;
        shared.bytes = 0;
    }
    cancel();
    location.assign(root);
    cursor = anchor = 0;
    error = 0;
    partial = false;
    if (!reap_readers()) {
        error = -EBUSY;
        return false;
    }
    if (!shared.allocate(sizeof(Catalogue))) {
        error = -ENOMEM;
        return false;
    }
    catalogue = ::new (shared.data) Catalogue;
    catalogue->ready = catalogue->published = 0;
    loading = true;
    child = sys(__NR_fork);
    if (child == 0) {
        if (monitor >= 0)
            sys(__NR_inotify_add_watch, monitor, location.c(),
                IN_ATTRIB | IN_MOVED_FROM | IN_MOVED_TO | IN_CREATE | IN_DELETE | IN_CLOSE_WRITE |
                    IN_DELETE_SELF | IN_MOVE_SELF);
        catalogue->scan(root, query, options, recursive, scope);
        catalogue->sort(catalogue->sorted, catalogue->count, options);
        if (carried)
            catalogue->restore_marks(*carried);
        else if (previous.data)
            catalogue->restore_marks(*reinterpret_cast<Catalogue *>(previous.data));
        else if (!recursive && !selected.empty())
            catalogue->restore_names(selected);
        quit(0);
    }
    if (child < 0) {
        error = child;
        loading = false;
        return false;
    }
    return true;
}
bool List::collect(const Options &) {
    if (!loading) return false;
    int status = 0;
    auto done = sys(__NR_wait4, child, &status, 1, 0);
    if (!done || done == -EINTR) {
        unsigned available = __atomic_load_n(&catalogue->published, __ATOMIC_ACQUIRE);
        if (available <= size || available > Catalogue::capacity) return false;
        while (size < available) {
            order[size] = size;
            ++size;
        }
        return true;
    }
    loading = false;
    child = 0;
    if (done < 0 || status || !__atomic_load_n(&catalogue->ready, __ATOMIC_ACQUIRE)) {
        size = marked_count = 0;
        error = -EIO;
        return true;
    }
    if (size && cursor < size && cursor) focus.assign(name(cursor));
    size = catalogue->count;
    cursor = anchor = 0;
    error = catalogue->error;
    partial = catalogue->skipped != 0 || error != 0;
    __builtin_memcpy(order, catalogue->sorted, size * sizeof(unsigned));
    if (!focus.empty()) select(focus);
    if (!changed) {
        for (unsigned i = 0; i < size; ++i)
            if (catalogue->restore[i]) {
                catalogue->rows[i].marked = true;
                ++marked_count;
            }
    }
    range = false;
    return true;
}
void SavedText::reset() {
    if (block && !--block->users)
        sys(__NR_munmap, block, sizeof(Block) + block->primary + block->secondary);
    block = nullptr;
}
bool SavedText::assign(View text, View suffix) {
    if (text.size() > Pane::selection_limit * 256 || suffix.size() > 255) return false;
    if (text.empty() && suffix.empty()) {
        reset();
        return true;
    }
    if (view() == text && this->suffix() == suffix) return true;
    Map mem(sizeof(Block) + text.size() + suffix.size());
    if (!mem.p) return false;
    auto *next = ::new (mem.p) Block{1, unsigned(text.size()), unsigned(suffix.size())};
    if (!text.empty()) __builtin_memcpy(mem.p + sizeof(Block), text.data(), text.size());
    if (!suffix.empty())
        __builtin_memcpy(mem.p + sizeof(Block) + text.size(), suffix.data(), suffix.size());
    mem.p = nullptr;
    reset();
    block = next;
    return true;
}
bool History::go(View path) {
    if (length && this->path() == path) return true;
    Visit next;
    if (!next.set(path)) return false;
    if (length) {
        for (unsigned i = pos + 1; i < length; ++i) visits[i] = {};
        length = pos + 1;
    }
    if (length == limit) {
        for (unsigned i = 1; i < limit; i++) visits[i - 1] = visits[i];
        --length;
    }
    pos = length++;
    visits[pos] = next;
    return true;
}
bool History::step(int delta) {
    int next = int(pos) + delta;
    if (next < 0 || next >= int(length)) return false;
    pos = unsigned(next);
    return true;
}
int listing(View path, View filter, bool recursive, bool hidden) {
    Map data(sizeof(Catalogue)), order(sizeof(unsigned) * Catalogue::capacity);
    if (!data.p || !order.p) return 1;
    auto c = ::new (data.p) Catalogue;
    auto indices = reinterpret_cast<unsigned *>(order.p);
    Options opts;
    opts.hidden = hidden;
    c->scan(path, filter, opts, recursive);
    c->sort(indices, c->count, opts);
    for (unsigned i = 0; i < c->count; i++) {
        Path p(path);
        if (path != "/") p.ch('/');
        p.add(c->name(indices[i]));
        if (!p.good) {
            ++c->skipped;
            continue;
        }
        auto safe = printable_path(p);
        safe.ch('\n');
        print(safe);
    }
    if (c->error || c->skipped) {
        print("Incomplete listing. ", 2);
        print(c->error ? describe(c->error) : "Some items were skipped", 2);
        print("\n", 2);
        return 1;
    }
    return 0;
}
} // namespace files
