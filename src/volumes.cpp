// SPDX-License-Identifier: GPL-3.0-or-later
#include "volumes.hpp"
#include "desktop.hpp"
#include "launch.hpp"
namespace files {
using namespace os;
namespace {
Path unescape(View raw) {
    Path out;
    while (!raw.empty()) {
        if (raw.front() != '\\') {
            out.ch(raw.front());
            raw.remove_prefix(1);
            continue;
        }
        if (raw.starts_with("\\040"))
            out.ch(' ');
        else if (raw.starts_with("\\011"))
            out.ch('\t');
        else if (raw.starts_with("\\012"))
            out.ch('\n');
        else if (raw.starts_with("\\134"))
            out.ch('\\');
        else
            return {};
        raw.remove_prefix(4);
    }
    return out;
}
bool removable(View id) {
    if (id.empty() || id.starts_with("0:")) return false;
    for (char c : id)
        if ((c < '0' || c > '9') && c != ':') return false;
    auto device = join("/sys/dev/block", id);
    auto file = os::open(join(device, "removable"));
    if (!file) file = os::open(device.add("/../removable"));
    char ch = 0;
    return file && read(file.n, &ch, 1) == 1 && ch == '1';
}
bool flag(View all, View value) {
    while (!all.empty())
        if (field(all, ',') == value) return true;
    return false;
}
bool owner_option(View options, View key) {
    while (!options.empty()) {
        auto item = field(options, ',');
        U64 id{};
        if (item.starts_with(key) && files::parse(part(item, key.size()), id) && id <= UINT32_MAX)
            return true;
    }
    return false;
}
// A mount source can identify a remote endpoint without identifying its
// protocol. Only construct a reconnect URI when the endpoint supplies one
// of the desktop's supported forms. Never save credentials or a bind suffix.
bool remote_source(View source, bool user_mount) {
    if (source.starts_with("//")) return true;
    if (source.starts_with('/')) return false;
    auto colon = source.find(':');
    return colon != View::npos && colon < source.find('/') &&
           (part(source, colon).starts_with(":/") || user_mount);
}
Line reconnect_uri(View source) {
    Line result;
    if (source.find_first_of(" ?#\r\n\t\\") != View::npos) return {};
    if (source.starts_with("//") && source.find('/', 2) != View::npos)
        result.add("smb:").add(source);
    else if (source.starts_with("https://"))
        result.add("davs://").add(part(source, 8));
    else if (valid_remote(source))
        result.add(source);
    else {
        auto at = source.find('@');
        auto colon = source.find(":/");
        if (!at || at >= colon || colon == View::npos || at + 1 == colon ||
            source.find('/') < colon || source.find(':') < at ||
            source.find('@', at + 1) != View::npos)
            return {};
        result.add("sftp://")
            .add(part(source, at + 1, colon - at - 1))
            .add(part(source, colon + 1));
    }
    while (result.view().ends_with('/')) result.trim(result.used - 1);
    return valid_remote(result) ? result : Line{};
}
} // namespace
void Volumes::parse(View line, View bridge_root) {
    auto word = [&]() { return field(line, ' '); };
    word();
    word();
    auto dev = word();
    auto subtree = word();
    auto path = unescape(word());
    auto options = word();
    while (!line.empty() && word() != "-") {
    }
    auto type_label = word(); // Opaque display text, never a dispatch key.
    auto source = unescape(word());
    auto super_options = word();
    if (!path.view().starts_with('/') || type_label.empty() || super_options.empty() ||
        source.empty())
        return;
    auto src = source.view();
    bool block = src.starts_with("/dev/");
    bool bridge = path.view() == bridge_root && subtree == "/";
    bool user_mount = !block && dev.starts_with("0:") && owner_option(super_options, "user_id=") &&
                      owner_option(super_options, "group_id=");
    bool phone = src.starts_with("mtp:") || src.starts_with("gphoto2:");
    bool network = bridge || flag(options, "_netdev") || flag(super_options, "_netdev") ||
                   (!phone && remote_source(src, user_mount));
    // A user-managed non-block mount may be detached mid-transfer. Use
    // the portable transfer policy without guessing a device model or driver.
    bool portable = !network && (phone || user_mount);
    if (path.view() != "/" && !network && !portable && !(block && subtree == "/") &&
        !path.view().starts_with("/media/") && !path.view().starts_with("/run/media/") &&
        !path.view().starts_with("/mnt/") && !path.view().starts_with("/Volumes/"))
        return;
    unsigned index = 0;
    while (index < count && rows[index].root.view() != path.view()) ++index;
    if (index == limit) {
        clipped = true;
        return;
    }
    if (index == count) ++count;
    auto &r = rows[index];
    r = {};
    r.root = path;
    r.type_label.assign(type_label);
    r.device.assign(dev);
    if (block) r.node.assign(base(src));
    r.remote = network;
    r.bridge = bridge;
    r.portable = portable;
    r.read_only = flag(options, "ro") || flag(super_options, "ro");
    r.removable = portable || (!network && removable(dev));
    r.label.assign(path.view() == "/" ? View("Computer") : base(path));
    if (subtree == "/" && network && !bridge) r.prefix = reconnect_uri(src);
}
bool Volumes::scan() {
    watch = os::open("/proc/self/mountinfo");
    clipped = false;
    count = 0;
    if (!watch) return false;
    auto bridge_root = desktop_mount_root();
    Text<32768> line;
    char buffer[8192];
    long got;
    while ((got = read(watch.n, buffer, sizeof buffer)) > 0) {
        View data(buffer, size_t(got));
        while (!data.empty()) {
            size_t n = data.find('\n');
            line.add(part(data, 0, n));
            if (n == View::npos) break;
            if (line.good)
                parse(line, bridge_root);
            else
                clipped = true;
            line.reset();
            data.remove_prefix(n + 1);
        }
    }
    if (got < 0 || line.used) clipped = true;
    label_volumes();
    return count != 0;
}
namespace {
bool phone_name(View name) {
    auto prefix = name.starts_with("mtp:host=") ? 9u : name.starts_with("gphoto2:host=") ? 13u : 0u;
    if (!prefix || name.size() <= prefix || !leaf(name) || !valid_utf8(name)) return false;
    for (char c : name)
        if (Byte(c) < 32 || Byte(c) == 127) return false;
    return true;
}
} // namespace
bool Volumes::has_bridge() const {
    for (unsigned i = 0; i < count; ++i)
        if (rows[i].bridge) return true;
    return false;
}
bool Volumes::portable_path(View path) const {
    auto volume = containing(path);
    if (!volume) return false;
    if (volume->portable) return true;
    if (!volume->bridge) return false;
    auto rest = part(path, volume->root.used + 1);
    return phone_name(field(rest, '/'));
}
void Volumes::discover(Phones &out) const {
    out.count = 0;
    out.clipped = false;
    for (unsigned i = 0; i < count; ++i) {
        if (!rows[i].bridge) continue;
        Directory dir(directory(rows[i].root));
        View child;
        unsigned visited = 0;
        while (dir.next(child)) {
            if (++visited > 1024) {
                out.clipped = true;
                break;
            }
            if (!phone_name(child)) continue;
            Info id{};
            if (info(dir.fd.n, child.data(), id) || !folder(id)) continue;
            if (out.count == Phones::limit) {
                out.clipped = true;
                return;
            }
            auto path = join(rows[i].root, child);
            if (path.empty()) {
                out.clipped = true;
                continue;
            }
            out.root[out.count++] = path;
        }
        if (dir.error) out.clipped = true;
    }
}
bool Volumes::publish(const Phones &available) {
    // Synthetic rows are always appended. A bridge can vanish while its
    // isolated reader is active. Never resurrect an unmounted parent.
    unsigned first = count;
    while (first && rows[first - 1].virtual_child) --first;
    unsigned old = count;
    count = first;
    bool different = false;
    if (available.clipped) clipped = true;
    for (unsigned i = 0; i < available.count; ++i) {
        const auto &path = available.root[i];
        auto host = containing(parent(path));
        if (!host || !host->bridge || parent(path) != host->root.view() || !phone_name(base(path)))
            continue;
        if (count == limit) {
            clipped = true;
            break;
        }
        auto &r = rows[count];
        if (count >= old || r.root.view() != path.view()) different = true;
        r = {};
        r.root = path;
        r.removable = r.portable = r.virtual_child = true;
        r.read_only = host->read_only;
        r.device = host->device;
        auto raw = base(path);
        bool camera = raw.starts_with("gphoto2:");
        r.type_label.assign(camera ? "gphoto2" : "mtp");
        r.label.assign(camera ? "PTP " : "MTP ").add(part(raw, raw.find('=') + 1));
        ++count;
    }
    return different || old != count;
}
bool Volumes::changed() {
    if (!watch) return false;
    Poll event{watch.n, 2, 0};
    if (wait(&event, 1, 0) <= 0) return false;
    scan();
    return true;
}
const Volume *Volumes::containing(View path) const {
    const Volume *best = nullptr;
    for (unsigned i = 0; i < count; i++)
        if (beneath(path, rows[i].root) && (!best || rows[i].root.used > best->root.used))
            best = &rows[i];
    return best;
}
Path Volumes::uri(View path) const {
    auto v = containing(path);
    if (!v || !v->remote || !v->prefix.good || v->prefix.empty()) return {};
    auto encoded = file_uri(part(path, v->root.used));
    if (!encoded.good) return {};
    Path result(v->prefix);
    result.add(part(encoded, 7));
    if (!result.good || !valid_remote(result) || local(result).view() != path) return {};
    return result;
}
Path Volumes::local(View uri) const {
    if (uri.find_first_of("@?#\t\r\n\\") != View::npos) return {};
    const Volume *best = nullptr;
    for (unsigned i = 0; i < count; ++i) {
        auto &v = rows[i];
        if (v.prefix.empty() || !uri.starts_with(v.prefix.view())) continue;
        auto rest = part(uri, v.prefix.used);
        if (!rest.empty() && !rest.starts_with('/')) continue;
        if (!best || v.prefix.used > best->prefix.used) best = &v;
    }
    if (!best) return {};
    Path target(best->root);
    auto rest = part(uri, best->prefix.used);
    while (!rest.empty()) {
        auto component = field(rest, '/');
        if (component.empty()) continue;
        Name name;
        if (!decode(name, component) || !leaf(name)) return {};
        target = join(target, name);
        if (target.empty()) return {};
    }
    return target;
}
void user_folders(Path *places) {
    auto file = os::open(join(config_home(), "user-dirs.dirs"));
    Info id{};
    if (!file || !inspect(file.n, id) || !regular(id) || !owned(id) || id.st_size < 1 ||
        id.st_size > 32768)
        return;
    char buffer[32768];
    if (!pread(file.n, buffer, id.st_size, 0)) return;
    View text(buffer, size_t(id.st_size));
    constexpr View keys[]{"XDG_DESKTOP_DIR=\"", "XDG_DOCUMENTS_DIR=\"", "XDG_DOWNLOAD_DIR=\""};
    while (!text.empty()) {
        auto line = field(text, '\n');
        for (unsigned i = 0; i < 3; ++i) {
            if (!line.starts_with(keys[i]) || !line.ends_with('"') || line.size() <= keys[i].size())
                continue;
            auto raw = part(line, keys[i].size(), line.size() - keys[i].size() - 1);
            // Parse the restricted quoted path syntax without a shell.
            Path value;
            if (raw.starts_with("$HOME/")) {
                value = home();
                raw.remove_prefix(5);
            } else if (!raw.starts_with('/'))
                continue;
            bool valid = true;
            while (!raw.empty()) {
                char c = raw.front();
                raw.remove_prefix(1);
                if (c == '\\') {
                    if (raw.empty() || View("\\\"$\x60").find(raw.front()) == View::npos) {
                        valid = false;
                        break;
                    }
                    c = raw.front();
                    raw.remove_prefix(1);
                } else if (c == '"' || c == '$' || c == '\x60' || Byte(c) < 32) {
                    valid = false;
                    break;
                }
                value.ch(c);
            }
            if (!valid || !value.good || value.empty()) continue;
            value = resolve("/", value);
            if (value.view() != home().view())
                places[i + 2] = value;
            else
                places[i + 2].reset();
        }
    }
}
} // namespace files
