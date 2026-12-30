// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only migration of the GTK release's GKeyFile session. Credential-free
// remote locations are stored as URIs. Never initiate a mount, run an action or
// apply a partial session because one of the remaining groups was corrupt.
#include "catalogue.hpp"
#include "privacy.hpp"
#include "desktop.hpp"

namespace files {
using namespace os;
namespace {
bool label(View text, Name &out) {
    constexpr View chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (text.empty() || text.size() % 4 || text.size() > 344) return false;
    U32 value = 0;
    unsigned bits = 0;
    while (!text.empty() && text.front() != '=') {
        auto digit = chars.find(text.front());
        if (digit == View::npos) return false;
        value = (value << 6) | U32(digit);
        text.remove_prefix(1);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.ch(char((value >> bits) & 255));
        }
    }
    if ((value & ((1u << bits) - 1)) || !(bits == 0   ? text.empty()
                                          : bits == 2 ? text == "="
                                                      : bits == 4 && text == "=="))
        return false;
    return out.good && leaf(out);
}
bool number(View value, unsigned &out, unsigned maximum) {
    U64 n{};
    if (!parse(value, n) || n > maximum) return false;
    out = unsigned(n);
    return true;
}
// GLib quotes the semicolon list separator even when it is literal URI data.
bool next_location(View &list, Path &path) {
    Text<12288> uri;
    while (!list.empty()) {
        char ch = list.front();
        list.remove_prefix(1);
        if (ch == ';') break;
        if (ch == '\\') {
            if (list.empty() || list.front() != ';') return false;
            list.remove_prefix(1);
            ch = ';';
        }
        uri.ch(ch);
    }
    if (uri.good && valid_remote(uri)) {
        path.assign(uri);
        return path.good;
    }
    if (!uri.good || !uri.view().starts_with("file:///") ||
        uri.view().find_first_of("?#") != View::npos)
        return false;
    path = argument("/", uri);
    return path.good && !path.empty();
}
struct Section {
    View keys[6];
    template <size_t N> bool read(View &raw, View group, const View (&names)[N]) {
        static_assert(N <= 6);
        while (raw.starts_with('\n')) raw.remove_prefix(1);
        if (field(raw, '\n') != group) return false;
        unsigned found = 0;
        while (!raw.empty() && raw.front() != '[') {
            auto line = field(raw, '\n');
            if (line.empty()) continue;
            if (line.find('=') == View::npos) return false;
            auto key = field(line, '=');
            unsigned index = 0;
            while (index < N && names[index] != key) ++index;
            if (index == N || (found & (1u << index))) return false;
            found |= 1u << index;
            keys[index] = line;
        }
        return found == (1u << N) - 1;
    }
};
} // namespace
// Main writes the independent appearance, bookmark and folder view tables
// even when it has no open tabs. Migrate each valid table atomically.
bool import_presentation(Workspace &out) {
    auto parent_dir = directory(join(config_home(), "infiltrator"));
    if (!parent_dir) return false;
    auto dir = openat(parent_dir.n, "files", O_RDONLY | O_DIRECTORY);
    if (!dir) return false;
    Map bytes;
    View raw;
    auto read = [&](const char *filename) -> long {
        auto fd = openat(dir.n, filename);
        if (!fd) return fd.n;
        Info info{};
        if (!inspect(fd.n, info) || !regular(info) || !owned(info) || (info.st_mode & 0022) ||
            info.st_size < 1 || info.st_size > 1048576 || !bytes.get(size_t(info.st_size)) ||
            !pread(fd.n, bytes.p, bytes.size, 0))
            return -EIO;
        raw = View(reinterpret_cast<const char *>(bytes.p), bytes.size);
        return raw.find('\0') == raw.npos && valid_utf8(raw) ? 0 : -EINVAL;
    };
    bool changed = false;
    if (!read("preferences.ini") && field(raw, '\n') == "[Appearance]") {
        while (!raw.empty()) {
            auto line = field(raw, '\n');
            if (line.starts_with('[')) break;
            auto key = field(line, '=');
            unsigned value{};
            if (key == "icon-size" && number(line, value, 96) &&
                (value == 48 || value == 64 || value == 96))
                out.thumbnail = value == 48 ? 0 : value == 64 ? 1 : 2;
            else if (key == "view" && number(line, value, 3) && value)
                out.default_view = ViewMode(value - 1);
            else if (line == "true" || line == "false") {
                bool on = line == "true";
                if (key == "show-hidden") out.options.hidden = on;
                if (key == "show-extensions") out.options.extensions = on;
                if (key == "single-click") out.single_click = on;
                if (key == "folder-new-tab") out.open_policy = on;
                if (key == "remote-thumbnails") out.image_policy = on ? 2 : 1;
                if (key == "sidebar-visible") out.sidebar = on;
                if (key == "folders-first") out.options.folders_first = on;
            }
        }
        changed = true;
    }
    WorkspaceCandidate scratch;
    if (!scratch.value) return changed;
    auto &pending = *scratch.value;
    auto location = [](View uri, Path &target) {
        if (valid_remote(uri))
            target.assign(uri);
        else if (uri.starts_with("file:///") && uri.find_first_of("?#") == uri.npos)
            target = argument("/", uri);
        else
            return false;
        return target.good && !target.empty();
    };
    auto parse_bookmarks = [&]() {
        auto rc = read("bookmarks.ini");
        bool plain = rc == -ENOENT;
        if (plain ? read("bookmarks") : rc) return false;
        Section header{};
        unsigned count = 128;
        if (!plain && (!header.read(raw, "[Bookmarks]", {"version", "count"}) ||
                       header.keys[0] != "1" || !number(header.keys[1], count, 128)))
            return false;
        for (unsigned i = 0; i < count; ++i) {
            View uri, label_text;
            Section row{};
            if (plain) {
                while (raw.starts_with('\n')) raw.remove_prefix(1);
                if (raw.empty()) break;
                uri = field(raw, '\n');
            } else {
                Line group("[Bookmark ");
                group.number(i).ch(']');
                if (!row.read(raw, group, {"uri", "label"})) return false;
                uri = row.keys[0];
                label_text = row.keys[1];
            }
            Path target;
            if (!location(uri, target)) return false;
            bool duplicate = false;
            for (unsigned j = 0; j < pending.pinned; ++j)
                if (pending.bookmarks[j].view() == target.view()) duplicate = true;
            if (duplicate) continue;
            auto &name = pending.labels[pending.pinned];
            unsigned chars = 0;
            while (!label_text.empty()) {
                char ch = label_text.front();
                label_text.remove_prefix(1);
                if (ch == '\\') {
                    if (label_text.empty() ||
                        (label_text.front() != 's' && label_text.front() != '\\'))
                        return false;
                    ch = label_text.front() == 's' ? ' ' : '\\';
                    label_text.remove_prefix(1);
                }
                if (Byte(ch) < 32 || ch == 127 || ((Byte(ch) & 192) != 128 && ++chars > 128))
                    return false;
                name.ch(ch);
            }
            if (!name.good) return false;
            pending.bookmarks[pending.pinned++] = target;
        }
        return raw.empty();
    };
    if (parse_bookmarks()) {
        out.pinned = pending.pinned;
        for (unsigned n = 0; n < out.pinned; ++n) {
            out.bookmarks[n] = pending.bookmarks[n];
            out.labels[n] = pending.labels[n];
            out.pinned_ids[n] = {};
        }
        changed = true;
    }
    auto parse_views = [&]() {
        if (read("folder-views.ini")) return false;
        Section header{};
        unsigned count{};
        if (!header.read(raw, "[Folder Views]", {"version", "count"}) || header.keys[0] != "1" ||
            !number(header.keys[1], count, 128))
            return false;
        Privacy privacy;
        for (unsigned i = 0; i < count; ++i) {
            Section row{};
            Line group("[Folder ");
            group.number(i).ch(']');
            unsigned value{};
            Path target;
            if (!row.read(raw, group, {"uri", "view"}) || !location(row.keys[0], target) ||
                !number(row.keys[1], value, 3) || !value)
                return false;
            if (!valid_remote(target) && !privacy.permits(target)) continue;
            for (unsigned j = 0; j < pending.remembered; ++j)
                if (pending.views[j].folder.view() == target.view()) return false;
            pending.views[pending.remembered++] = {target, ViewMode(value - 1)};
        }
        return raw.empty();
    };
    if (parse_views()) {
        out.remembered = pending.remembered;
        for (unsigned n = 0; n < out.remembered; n++) out.views[n] = pending.views[n];
        changed = true;
    }
    return changed;
}
bool import_previous(Workspace &out) {
    Path base = join(config_home(), "infiltrator");
    if (!base.view().starts_with('/')) return false;
    auto parent_dir = directory(base);
    if (!parent_dir) return false;
    auto saved = openat(parent_dir.n, "files", O_RDONLY | O_DIRECTORY);
    if (!saved) return false;
    auto file = openat(saved.n, "session.ini");
    Info id{};
    if (!file || !inspect(file.n, id) || !regular(id) || !owned(id) || (id.st_mode & 0022) ||
        id.st_size <= 0 || id.st_size > 1048576)
        return false;
    Map data(size_t(id.st_size));
    WorkspaceCandidate scratch;
    if (!data.p || !scratch.value || !pread(file.n, data.p, data.size, 0)) return false;
    View raw(reinterpret_cast<char *>(data.p), data.size);
    if (raw.find('\0') != raw.npos || !valid_utf8(raw)) return false;
    auto &workspace = *scratch.value;
    Section session{};
    unsigned count{}, active{}, width{}, height{};
    if (!session.read(raw, "[Session]",
                      {"version", "tabs", "active", "width", "height", "maximized"}) ||
        session.keys[0] != "1" || !number(session.keys[1], count, Workspace::limit) || !count ||
        !number(session.keys[2], active, count - 1) || !number(session.keys[3], width, 8192) ||
        width < 640 || !number(session.keys[4], height, 8192) || height < 400 ||
        (session.keys[5] != "true" && session.keys[5] != "false"))
        return false;
    Privacy privacy;
    if (!privacy.valid) return false;
    for (unsigned i = 0; i < count; ++i) {
        Line name("[Tab ");
        name.number(i).ch(']');
        Section tab{};
        unsigned mode{}, position{};
        if (!tab.read(raw, name, {"uri", "view", "history", "index", "selection"}) ||
            !number(tab.keys[1], mode, 2) || !number(tab.keys[3], position, 127) ||
            (!tab.keys[0].starts_with("file:///") && !valid_remote(tab.keys[0])))
            return false;
        auto current = valid_remote(tab.keys[0]) ? Path(tab.keys[0]) : argument("/", tab.keys[0]);
        if (current.empty() || (!valid_remote(current) && !privacy.permits(current)) ||
            !workspace.add(current))
            return false;
        auto &pane = workspace.pane();
        pane.mode = ViewMode(mode);
        auto &history = pane.history;
        history.length = 0;
        unsigned entries = 0;
        View locations = tab.keys[2];
        while (!locations.empty()) {
            Path path;
            if (entries >= History::limit || !next_location(locations, path) ||
                (!valid_remote(path) && !privacy.permits(path)))
                return false;
            if (entries == position && path.view() != current.view()) return false;
            if (!history.visits[history.length++].set(path)) return false;
            ++entries;
        }
        if (entries <= position) return false;
        history.pos = position;
        SelectionNames names;
        auto selected = tab.keys[4];
        while (!selected.empty()) {
            Name focus;
            if (!label(field(selected, ';'), focus) || !names.add(focus)) return false;
            if (names.count == 1 && !history.visits[position].refocus(focus)) return false;
        }
        if (!pane.selection.assign(names.view())) return false;
    }
    if (!raw.empty()) return false;
    workspace.window_width = width;
    workspace.window_height = height;
    workspace.maximized = session.keys[5] == "true";
    workspace.active = active;
    out = workspace;
    return true;
}
} // namespace files
