// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.hpp"
#include <new>
namespace files {
using namespace os;
Name rename_as(View format, const Source &item, unsigned ordinal) {
    auto original = base(item.path);
    auto dot = original.rfind('.');
    if (!dot || dot == original.npos || folder(item.id)) dot = original.size();
    auto stem = part(original, 0, dot);
    Name name;
    while (!format.empty()) {
        if (format.front() != '{') {
            name.ch(format.front());
            format.remove_prefix(1);
            continue;
        }
        format.remove_prefix(1);
        if (format.starts_with('{')) {
            name.ch('{');
            format.remove_prefix(1);
            continue;
        }
        if (format.find('}') == format.npos) return {};
        View key = field(format, '}');
        if (key == "stem")
            name.add(stem);
        else if (key == "name")
            name.add(original);
        else if (key == "ext")
            name.add(part(original, dot));
        else if (key == "n")
            name.number(ordinal);
        else if (key == "nnn")
            name.number(ordinal, 10, 3);
        else if (key == "date")
            name.add(part(timestamp(item.id.st_mtime), 0, 10));
        else if (key == "size")
            name.number(item.id.st_size);
        else if (key == "lower" || key == "upper") {
            for (char c : stem)
                name.ch(key == "lower" ? lower(c) : c >= 'a' && c <= 'z' ? char(c - 32) : c);
        } else if (key.starts_with("replace:")) {
            key.remove_prefix(8);
            if (key.find(':') == key.npos) return {};
            auto old = field(key, ':');
            if (old.empty()) return {};
            auto rest = stem;
            while (!rest.empty()) {
                auto pos = rest.find(old);
                name.add(part(rest, 0, pos));
                if (pos == rest.npos) break;
                name.add(key);
                rest.remove_prefix(pos + old.size());
            }
        } else
            return {};
    }
    return name;
}
long TrashSelection::collect() {
    reset();
    auto root = trash_folder();
    if (!private_dir(root)) return -EACCES;
    Directory dir(directory(root));
    constexpr unsigned limit = 100000;
    if (!storage.get(sizeof(Item) * limit)) return -ENOMEM;
    View name;
    while (dir.next(name)) {
        if (count == limit) return -E2BIG;
        // A recovery workspace can contain a partially removed object.
        // Leave it for explicit inspection, even on another empty request.
        if (name.starts_with(".files-")) return -EBUSY;
        auto &item = *::new (items() + count) Item{};
        if (!leaf(name)) return -EINVAL;
        item.name.assign(name);
        if (auto rc = info(dir.fd.n, item.name.c(), item.id)) return rc;
        ++count;
    }
    return dir.error;
}
Outcome TrashSelection::empty(Channel &progress) const {
    Map mem(sizeof(Request));
    Outcome result{};
    if (!mem.p) {
        result.error = -ENOMEM;
        return result;
    }
    auto &r = *::new (mem.p) Request{};
    r.op = Op::Delete;
    auto root = trash_folder();
    progress.overall = count;
    for (unsigned offset = 0; offset < count; offset += batch_limit) {
        progress.offset = offset;
        r.count = min(count - offset, batch_limit);
        for (unsigned i = 0; i < r.count; ++i) {
            auto &entry = items()[offset + i];
            r.items[i] = {join(root, entry.name), entry.id};
        }
        result = perform(r, progress);
        result.completed += offset;
        if (result.error) break;
    }
    return result;
}
} // namespace files
