// SPDX-License-Identifier: GPL-3.0-or-later
#include "labels.hpp"
#include "launch.hpp"
#include "privacy.hpp"
namespace files {
using namespace os;
namespace {
constexpr unsigned limit = 1024 * 1024;
constexpr View header = "File URI\tTag\n";
constexpr auto tags = "labels-v1.tsv", queries = "searches-v1";
bool valid(View label) {
    if (label.empty() || label.size() > 64 || !valid_utf8(label)) return false;
    for (auto c : label)
        if (Byte(c) < 32 || Byte(c) == 127 || c == ',' || c == ';') return false;
    return true;
}
bool quoted(View &row, View sep, Text<12304> &value) {
    if (!row.starts_with('"')) return false;
    value.reset();
    row.remove_prefix(1);
    while (!row.empty()) {
        char c = row.front();
        row.remove_prefix(1);
        if (c != '"') {
            value.ch(c);
            continue;
        }
        if (row.starts_with('"')) {
            value.ch('"');
            row.remove_prefix(1);
            continue;
        }
        if (!row.starts_with(sep)) return false;
        row.remove_prefix(sep.size());
        return value.good;
    }
    return false;
}
long read_document(int fd, Map &data, View &text, Info &prior, unsigned bound = limit,
                   bool raw = false) {
    if (!inspect(fd, prior) || !regular(prior) || prior.st_size < 0 || prior.st_size > bound)
        return -E2BIG;
    if (!data.get(size_t(prior.st_size) + 1) || !pread(fd, data.p, prior.st_size, 0)) return -EIO;
    Info after{};
    if (!inspect(fd, after) || !stable(after, prior)) return -ESTALE;
    text = View(reinterpret_cast<char *>(data.p), size_t(prior.st_size));
    return raw || (text.find('\0') == View::npos && valid_utf8(text)) ? 0 : -EBADMSG;
}
} // namespace
long RecordFile::read(const char *name, bool edit, bool raw) {
    found = false;
    text = {};
    bytes.release();
    dir.reset();
    auto location = state();
    if (edit && !private_dir(location)) return -EACCES;
    dir = directory(location);
    if (!dir) return dir.n == -ENOENT && !edit ? 0 : dir.n;
    Info folder_id{};
    if (!inspect(dir.n, folder_id) || !owned(folder_id) || (folder_id.st_mode & 077))
        return -EACCES;
    if (edit && sys(__NR_flock, dir.n, 6)) return -EBUSY;
    auto file = openat(dir.n, name);
    if (!file) return file.n == -ENOENT ? 0 : file.n;
    if (auto rc = read_document(file.n, bytes, text, before, capacity, raw)) return rc;
    if (!owned(before) || (before.st_mode & 077) || before.st_nlink != 1) return -EACCES;
    found = true;
    return 0;
}
long RecordFile::save(const char *name, View content) {
    if (!dir || content.empty() || content.size() > capacity) return -E2BIG;
    Line temporary(".derived-");
    temporary.number(random(), 16);
    auto f = openat(dir.n, temporary.c(), O_CREAT | O_WRONLY | O_EXCL);
    if (!f) return f.n;
    auto publish = [&]() -> long {
        if (!print(content, f.n) || !f.sync()) return -EIO;
        Info current{};
        auto rc = info(dir.n, name, current);
        if (found
                ? (rc || !stable(current, before) || before.st_ctime_nsec != current.st_ctime_nsec)
                : rc != -ENOENT)
            return -ESTALE;
        rc = sys(__NR_renameat2, dir.n, temporary.c(), dir.n, name, found ? 0 : 1);
        return rc ? rc : dir.sync() ? 0 : -EIO;
    };
    auto rc = publish();
    if (rc) {
        Line entry("/proc/self/fd/");
        entry.number(dir.n).ch('/').add(temporary);
        if (infiltratr_unlink_durable(entry.c(), true)) return -EIO;
    }
    return rc;
}
long Labels::put(View path, View label) {
    if (!valid(label) || !path.starts_with('/') || resolve("/", path).view() != path)
        return -EINVAL;
    unsigned i = 0;
    while (i < count && rows[i].path.view() != path) ++i;
    if (i == count) {
        if (count == 512) return -E2BIG;
        rows[count++].path.assign(path);
    }
    auto &list = rows[i].labels;
    View old = list;
    unsigned n = 0;
    while (!old.empty()) {
        if (field(old, ',') == label) return -EINVAL;
        ++n;
    }
    if (n >= 16) return -E2BIG;
    if (n) list.ch(',');
    list.add(label);
    return list.good ? 0 : -E2BIG;
}
long Labels::parse_tsv(View data) {
    if (!data.starts_with(header)) return -EBADMSG;
    data.remove_prefix(header.size());
    count = 0;
    while (!data.empty()) {
        Uri a, b;
        if (!quoted(data, "\t", a) || !quoted(data, "\n", b) || !a.view().starts_with("file://"))
            return -EBADMSG;
        auto path = argument("/", a);
        if (auto rc = put(path, b)) return rc;
    }
    return 0;
}
long Labels::load(bool editing) {
    if (auto rc = storage.read(tags, editing)) return rc;
    count = 0;
    if (!memory.get(512 * sizeof(Item))) return -ENOMEM;
    rows = ::new (memory.p) Item[512];
    if (storage.found) return parse_tsv(storage.text);
    // Recover local legacy tags as a read-only starting point. Never rewrite tags.ini.
    Path base = config_home();
    auto path = join(join(join(base, "infiltrator"), "files"), "tags.ini");
    auto fd = os::open(path);
    if (fd.n == -ENOENT) return 0;
    Map raw;
    View lines;
    Info s{};
    if (!fd || read_document(fd.n, raw, lines, s) || !owned(s)) return -EBADMSG;
    U64 expected = 513;
    bool header_seen = false, version = false, group = false;
    Path item;
    while (!lines.empty()) {
        auto line = field(lines, '\n');
        if (line.empty() || line.starts_with('#')) continue;
        if (line == "[Tags]" && !header_seen) {
            header_seen = true;
            continue;
        }
        if (!header_seen) return -EBADMSG;
        if (line == "version=1" && !version) {
            version = true;
            continue;
        }
        if (line.starts_with("count=") && expected == 513 && parse(part(line, 6), expected) &&
            expected <= 512)
            continue;
        if (line.starts_with("[Item ") && !group) {
            group = true;
            item.reset();
            continue;
        }
        if (group && item.empty() && line.starts_with("uri=file://")) {
            item = argument("/", part(line, 4));
            continue;
        }
        if (group && !item.empty() && line.starts_with("labels=")) {
            auto values = part(line, 7);
            while (!values.empty()) {
                auto value = field(values, ';');
                if (value.find('\\') != value.npos || put(item, value)) return -EBADMSG;
            }
            group = false;
            continue;
        }
        return -EBADMSG;
    }
    return version && !group && expected == count ? 0 : -EBADMSG;
}
View Labels::lookup(View path) const {
    for (unsigned i = 0; i < count; ++i)
        if (path == rows[i].path.view()) return rows[i].labels;
    return {};
}
bool Labels::has(View path, View label, bool exact) const {
    auto list = lookup(path);
    while (!list.empty()) {
        auto name = field(list, ',');
        if (name.size() == label.size() && match(name, label, exact)) return true;
    }
    return false;
}
long Labels::persist(bool output, int fd) {
    Map m(sizeof(Text<limit + 1>));
    if (!m.p) return -ENOMEM;
    auto &buffer = *::new (m.p) Text<limit + 1>(header);
    for (unsigned i = 0; i < count; ++i) {
        auto uri = file_uri(rows[i].path);
        auto labels = rows[i].labels.view();
        while (!labels.empty()) {
            auto label = field(labels, ',');
            buffer.ch('"').add(uri).add("\"\t\"");
            for (char c : label) {
                if (c == '"') buffer.ch('"');
                buffer.ch(c);
            }
            buffer.add("\"\n");
            if (!buffer.good) return -E2BIG;
        }
    }
    if (output) return print(buffer, fd) ? 0 : -EIO;
    return storage.save(tags, buffer);
}
long Labels::export_file(View path) {
    if (auto rc = load()) return rc;
    auto dir = os::directory(parent(path));
    Name name(base(path));
    if (!dir || !leaf(name)) return -EINVAL;
    auto file = openat(dir.n, name.c(), O_WRONLY | O_CREAT | O_EXCL);
    if (!file) return file.n;
    long rc = persist(true, file.n);
    if (!rc && file.sync() && dir.sync()) return 0;
    Info saved{}, visible{};
    if (inspect(file.n, saved) && !info(dir.n, name.c(), visible) && same(saved, visible))
        sys(__NR_unlinkat, dir.n, name.c(), 0);
    return rc ? rc : -EIO;
}
long Labels::import(View path) {
    auto f = os::open(path);
    Map input;
    View bytes;
    Info id{};
    if (!f) return f.n;
    if (auto rc = read_document(f.n, input, bytes, id)) return rc;
    return replace_tsv(bytes);
}
long Labels::replace_tsv(View bytes) {
    if (auto rc = load(true)) return rc;
    rows = ::new (memory.p) Item[512];
    if (auto rc = parse_tsv(bytes)) return rc;
    return persist(false);
}
long Labels::edit(const Request &batch, View labels) {
    if (batch.count == 0 || batch.count > batch_limit || labels.ends_with(',')) return -EINVAL;
    if (auto rc = load(true)) return rc;
    for (unsigned i = 0; i < batch.count; ++i) {
        const auto &selected = batch.items[i];
        Info s{};
        if (os::stat(selected.path, s) || !stable(s, selected.id)) return -ESTALE;
        for (unsigned j = 0; j < count; ++j)
            if (rows[j].path.view() == selected.path.view()) {
                --count;
                if (j != count) rows[j] = rows[count];
                rows[count] = {};
                break;
            }
        auto list = labels;
        while (!list.empty()) {
            if (auto rc = put(selected.path, field(list, ','))) return rc;
        }
    }
    return persist(false);
}
long Searches::load(bool editing) {
    count = 0;
    if (auto rc = storage.read(queries, editing)) return rc;
    if (!storage.found) return 0;
    auto raw = storage.text;
    if (field(raw, '\n') != "Files searches 1") return -EBADMSG;
    while (!raw.empty()) {
        if (count == 16) return -E2BIG;
        auto row = field(raw, '\n');
        auto &p = rows[count++];
        U64 flags;
        if (!parse(field(row), flags) || flags > 3 || !decode(p.name, field(row)) ||
            !valid(p.name) || !decode(p.directory, field(row)) ||
            !p.directory.view().starts_with('/') ||
            resolve("/", p.directory).view() != p.directory.view() || !decode(p.expression, row) ||
            p.expression.empty())
            return -EBADMSG;
        p.recursive = flags & 1;
        p.hidden = flags & 2;
    }
    return 0;
}
long Searches::update(View title, View root, View query, bool recursive, bool hidden, bool remove) {
    if (!valid(title)) return -EINVAL;
    if (auto rc = load(true)) return rc;
    unsigned i = 0;
    while (i < count && rows[i].name.view() != title) ++i;
    if (remove) {
        if (i == count) return -ENOENT;
        --count;
        if (i != count) rows[i] = rows[count];
    } else {
        if (query.empty() || query.size() > 510 || !Privacy{}.permits(root)) return -EACCES;
        if (i == 16) return -E2BIG;
        if (i == count) ++count;
        auto &p = rows[i];
        p.name.assign(title);
        p.directory.assign(root);
        p.expression.assign(query);
        p.recursive = recursive;
        p.hidden = hidden;
    }
    Map mem(sizeof(Text<limit + 1>));
    if (!mem.p) return -ENOMEM;
    auto &result = *::new (mem.p) Text<limit + 1>("Files searches 1\n");
    for (unsigned j = 0; j < count; ++j) {
        auto &p = rows[j];
        result.number(p.recursive | (unsigned(p.hidden) << 1)).ch('\t');
        encode(result, p.name);
        result.ch('\t');
        encode(result, p.directory);
        result.ch('\t');
        encode(result, p.expression);
        result.ch('\n');
    }
    return storage.save(queries, result);
}
} // namespace files
