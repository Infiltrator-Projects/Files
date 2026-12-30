// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only migration of the GTK release's GKeyFile session. Only local
// navigation state is eligible. Never initiate a mount, run an action or
// apply a partial session because one of the remaining groups was corrupt.
#include "catalogue.hpp"
#include "privacy.hpp"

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
    Map data(size_t(id.st_size)), scratch(sizeof(Workspace));
    if (!data.p || !scratch.p || !pread(file.n, data.p, data.size, 0)) return false;
    View raw(reinterpret_cast<char *>(data.p), data.size);
    if (raw.find('\0') != raw.npos || !valid_utf8(raw)) return false;
    auto &workspace = *::new (scratch.p) Workspace{};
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
            !tab.keys[0].starts_with("file:///"))
            return false;
        auto current = argument("/", tab.keys[0]);
        if (current.empty() || !privacy.permits(current) || !workspace.add(current)) return false;
        auto &pane = workspace.pane();
        pane.mode = ViewMode(mode);
        auto &history = pane.history;
        history.length = 0;
        unsigned entries = 0;
        // Keep the active visit and its neighbours when a release history
        // exceeds the capacity of a rewrite pane.
        const auto start = position > 23 ? position - 23 : 0;
        View locations = tab.keys[2];
        while (!locations.empty()) {
            Path path;
            if (entries >= 128 || !next_location(locations, path) || !privacy.permits(path))
                return false;
            if (entries == position && path.view() != current.view()) return false;
            if (entries >= start && history.length < 32)
                history.visits[history.length++].directory = path;
            ++entries;
        }
        if (entries <= position) return false;
        history.pos = position - start;
        unsigned selections = 0;
        auto selected = tab.keys[4];
        while (!selected.empty()) {
            Name focus;
            if (++selections > 1024 || !label(field(selected, ';'), focus)) return false;
            if (selections == 1) history.visits[history.pos].focus = focus;
        }
    }
    if (!raw.empty()) return false;
    workspace.active = active;
    out = workspace;
    return true;
}
} // namespace files
