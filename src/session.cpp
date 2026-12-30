// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue.hpp"
#include "privacy.hpp"
#include "desktop.hpp"
namespace files {
using namespace os;
ViewMode Workspace::view(View path) const {
    for (unsigned i = 0; i < remembered; ++i)
        if (views[i].folder.view() == path) return views[i].mode;
    return default_view;
}
void Workspace::set_view(View path, ViewMode mode) {
    unsigned i = 0;
    while (i < remembered && views[i].folder.view() != path) ++i;
    if (i == remembered && remembered < 64) ++remembered;
    for (i = min(i, 63u); i; i--) views[i] = views[i - 1];
    views[0].folder.assign(path);
    views[0].mode = mode;
}
void Workspace::swap_pins(unsigned a, unsigned b) {
    if (a >= pinned || b >= pinned) return;
    auto id = pinned_ids[a];
    pinned_ids[a] = pinned_ids[b];
    pinned_ids[b] = id;
    auto p = bookmarks[a];
    bookmarks[a] = bookmarks[b];
    bookmarks[b] = p;
    auto n = labels[a];
    labels[a] = labels[b];
    labels[b] = n;
}
bool Workspace::add(View p) {
    if (count == limit || !p.starts_with('/') || p.size() >= 4096) return false;
    active = count++;
    Tab &t = tab();
    t.active = 0;
    t.split = false;
    for (auto &pane : t.panes) {
        pane.history.length = 0;
        pane.history.pos = 0;
        pane.history.go(p);
        pane.mode = view(p);
        pane.scope.count = 0;
        pane.recursive = false;
        pane.filter.reset();
    }
    return true;
}
void Workspace::filter_recent() {
    Privacy policy;
    unsigned kept = 0;
    for (unsigned i = 0; i < recents; ++i)
        if (policy.permits(recent[i])) {
            if (kept != i) recent[kept] = recent[i];
            ++kept;
        }
    recents = kept;
}
void Workspace::remember(View path) {
    if (!Privacy{}.permits(path)) return;
    if (!path.starts_with('/') || path.size() > 4095) return;
    unsigned n = 0;
    while (n < recents && recent[n].view() != path) n++;
    if (n == recents && recents < 24) ++recents;
    for (unsigned i = min(n, 23u); i > 0; --i) recent[i] = recent[i - 1];
    recent[0].assign(path);
}
namespace {
constexpr size_t max_session = 2 * 1024 * 1024;
using Record = Text<16384>;
bool take_number(View &rest, unsigned &result, unsigned limit) {
    U64 parsed = 0;
    if (!parse(field(rest), parsed) || parsed > limit) return false;
    result = unsigned(parsed);
    return true;
}
bool read_path(View value, Path &p) {
    return decode(p, value) && p.view().starts_with('/') && resolve("/", p).view() == p.view();
}
} // namespace
bool Workspace::store() const {
    if (!can_save || !count || active >= count) return false;
    auto path = state();
    if (!private_dir(path)) return false;
    auto root = directory(path);
    if (!root) return false;
    Line name(".session-");
    name.number(random(), 16);
    auto dest = openat(root.n, name.c(), O_CREAT | O_EXCL | O_WRONLY);
    if (!dest) return false;
    size_t total = 0;
    auto save = [&](Record &row) {
        row.ch('\n');
        total += row.used;
        return row.good && total <= max_session && print(row, dest.n);
    };
    Privacy policy;
    unsigned allowed = 0;
    bool include[24]{};
    for (unsigned i = 0; i < recents; ++i)
        if ((include[i] = policy.permits_recent(recent[i]))) ++allowed;
    auto emit = [&] {
        Record r("Files2\t");
        r.number(count)
            .ch('\t')
            .number(active)
            .ch('\t')
            .number(pinned)
            .ch('\t')
            .number(allowed)
            .ch('\t')
            .number(appearance)
            .ch('\t')
            .number(unsigned(options.sort))
            .ch('\t')
            .number(options.hidden | options.folders_first << 1 | options.reverse << 2 |
                    options.extensions << 3 | sidebar << 4 | preview_pane << 5 | open_policy << 6);
        if (!save(r)) return false;
        for (unsigned i = 0; i < pinned + recents; i++) {
            r.reset();
            if (i >= pinned && !include[i - pinned]) continue;
            encode(r, i < pinned ? bookmarks[i] : recent[i - pinned]);
            if (!save(r)) return false;
        }
        for (unsigned i = 0; i < count; ++i) {
            const auto &t = tabs[i];
            r.reset();
            r.number(t.split).ch('\t').number(t.active);
            if (!save(r)) return false;
            for (unsigned j = 0; j <= unsigned(t.split); j++) {
                const auto &pane = t.panes[j];
                const auto &h = pane.history;
                r.reset();
                r.number(unsigned(pane.mode)).ch('\t').number(h.length).ch('\t').number(h.pos);
                if (!save(r)) return false;
                for (unsigned k = 0; k < h.length; k++) {
                    auto &visit = h.visits[k];
                    r.reset();
                    const bool visible = policy.permits(visit.directory);
                    r.number(visible ? visit.first : 0).ch('\t');
                    if (visible && !visit.focus.empty() &&
                        policy.permits(join(visit.directory, visit.focus)))
                        encode(r, visit.focus);
                    r.ch('\t');
                    encode(r, visible ? visit.directory.view() : View("/"));
                    if (!save(r)) return false;
                }
            }
        }
        unsigned kept = 0;
        for (unsigned i = 0; i < remembered; ++i)
            if (policy.permits(views[i].folder)) ++kept;
        r.reset();
        r.add("Layout\t")
            .number(width)
            .ch('\t')
            .number(density)
            .ch('\t')
            .number(single_click)
            .ch('\t')
            .number(unsigned(default_view))
            .ch('\t')
            .number(kept);
        if (!save(r)) return false;
        for (unsigned i = 0; i < pinned; ++i) {
            r.reset();
            encode(r, labels[i]);
            if (!save(r)) return false;
        }
        for (unsigned i = 0; i < remembered; ++i)
            if (policy.permits(views[i].folder)) {
                r.reset();
                r.number(unsigned(views[i].mode)).ch('\t');
                encode(r, views[i].folder);
                if (!save(r)) return false;
            }
        r.reset();
        r.add("Details\t").number(image_policy).ch('\t').add(fields.config());
        if (!save(r)) return false;
        r.assign("Display\t").number(thumbnail).ch('\t').number(options.group);
        if (!save(r)) return false;
        for (unsigned i = 0; i < pinned; i++) {
            r.assign("Identity\t")
                .number(pinned_ids[i].device)
                .ch('\t')
                .number(pinned_ids[i].inode);
            if (!save(r)) return false;
        }
        return true;
    };
    bool ok = emit() && dest.sync() &&
              !sys(__NR_renameat, root.n, name.c(), root.n, "workspace-v2") && root.sync();
    if (!ok) {
        Line path_in_dir("/proc/self/fd/");
        path_in_dir.number(root.n).ch('/').add(name);
        (void)infiltratr_unlink_durable(path_in_dir.c(), true);
    }
    return ok;
}
bool Workspace::restore() {
    auto fd = os::open(join(state(), "workspace-v2"));
    if (fd.n == -ENOENT) return import_previous(*this);
    can_save = false;
    Info st{};
    if (!fd || !inspect(fd.n, st) || !regular(st) || !owned(st) || (st.st_mode & 077) ||
        st.st_size <= 0 || U64(st.st_size) > max_session)
        return false;
    Map data(size_t(st.st_size));
    if (!data.p || !pread(fd.n, data.p, data.size, 0)) return false;
    View raw(reinterpret_cast<char *>(data.p), data.size);
    Map candidate(sizeof(Workspace));
    if (!candidate.p) return false;
    auto &next = *::new (candidate.p) Workspace{};
    if (!next.parse_session(raw)) return false;
    *this = next;
    return true;
}
bool Workspace::parse_session(View raw) {
    if (raw.empty() || raw.back() != '\n') return false;
    auto line = field(raw, '\n');
    unsigned nt, at, b, r, light, sort, flags;
    if (field(line) != "Files2" || !take_number(line, nt, limit) || !nt ||
        !take_number(line, at, nt - 1) || !take_number(line, b, 32) || !take_number(line, r, 24) ||
        !take_number(line, light, 2) || !take_number(line, sort, 4) ||
        !take_number(line, flags, 191) || !line.empty())
        return false;
    for (unsigned i = 0; i < b + r; i++) {
        auto value = field(raw, '\n');
        if (i < b) {
            if (!read_path(value, bookmarks[i]) &&
                !(decode(bookmarks[i], value) && valid_remote(bookmarks[i])))
                return false;
        } else if (!read_path(value, recent[i - b]))
            return false;
    }
    for (unsigned i = 0; i < nt; i++) {
        auto &t = tabs[i];
        line = field(raw, '\n');
        unsigned split;
        if (!take_number(line, split, 1) || !take_number(line, t.active, split) || !line.empty())
            return false;
        t.split = split;
        for (unsigned j = 0; j <= split; j++) {
            auto &pane = t.panes[j];
            auto &h = pane.history;
            unsigned mode;
            line = field(raw, '\n');
            if (!take_number(line, mode, 3) || !take_number(line, h.length, 32) || !h.length ||
                !take_number(line, h.pos, h.length - 1) || !line.empty())
                return false;
            pane.mode = ViewMode(mode);
            for (unsigned k = 0; k < h.length; k++) {
                auto &v = h.visits[k];
                line = field(raw, '\n');
                if (!take_number(line, v.first, Catalogue::capacity) ||
                    !decode(v.focus, field(line)) || (!v.focus.empty() && !leaf(v.focus)) ||
                    !read_path(line, v.directory))
                    return false;
            }
        }
    }
    if (!raw.empty()) {
        unsigned click = 0, mode = 0, amount = 0, w = 0, density_value = 0;
        line = field(raw, '\n');
        if (field(line) != "Layout" || !take_number(line, w, 44) || w < 14 ||
            !take_number(line, density_value, 3) || !density_value ||
            !take_number(line, click, 1) || !take_number(line, mode, 3) ||
            !take_number(line, amount, 64) || !line.empty())
            return false;
        for (unsigned i = 0; i < b; ++i) {
            if (raw.empty() || !decode(labels[i], field(raw, '\n'))) return false;
        }
        for (unsigned i = 0; i < amount; ++i) {
            unsigned v;
            line = field(raw, '\n');
            if (!take_number(line, v, 3) || !read_path(line, views[i].folder)) return false;
            views[i].mode = ViewMode(v);
        }
        if (!raw.empty()) {
            line = field(raw, '\n');
            unsigned policy{};
            if (field(line) != "Details" || !take_number(line, policy, 2) || !fields.read(line))
                return false;
            image_policy = policy;
            if (!raw.empty()) {
                line = field(raw, '\n');
                if (field(line) != "Display" || !take_number(line, thumbnail, 2) ||
                    !take_number(line, options.group, 2) || !line.empty())
                    return false;
                for (unsigned i = 0; i < b; ++i) {
                    line = field(raw, '\n');
                    if (field(line) != "Identity" || !parse(field(line), pinned_ids[i].device) ||
                        !parse(line, pinned_ids[i].inode) ||
                        (pinned_ids[i].device && !pinned_ids[i].inode) ||
                        (valid_remote(bookmarks[i]) && pinned_ids[i].inode))
                        return false;
                }
                if (!raw.empty()) return false;
            }
        }
        width = w;
        density = density_value;
        single_click = click;
        default_view = ViewMode(mode);
        remembered = amount;
    }
    count = nt;
    active = at;
    pinned = b;
    recents = r;
    filter_recent();
    appearance = int(light);
    options = {bool(flags & 1), bool(flags & 2), bool(flags & 4),
               bool(flags & 8), Order(sort),     options.group};
    sidebar = flags & 16;
    preview_pane = flags & 32;
    open_policy = flags >> 6;
    can_save = true;
    return true;
}
} // namespace files
