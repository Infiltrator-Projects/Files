// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.hpp"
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
long trash_contents(Request &request) {
    auto root = trash_folder();
    if (!private_dir(root)) return -EACCES;
    Directory dir(directory(root));
    request.op = Op::Delete;
    request.count = 0;
    request.conflict = Conflict::Ask;
    View item;
    while (dir.next(item)) {
        if (request.count == batch_limit) return -E2BIG;
        if (!request.items[request.count++].capture(join(root, item))) return -ESTALE;
    }
    return dir.error;
}
} // namespace files
