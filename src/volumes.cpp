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
} // namespace
void Volumes::parse(View line) {
    auto word = [&]() { return field(line, ' '); };
    word();
    word();
    auto dev = word();
    auto subtree = word();
    auto path = unescape(word());
    auto options = word();
    while (!line.empty() && word() != "-") {
    }
    auto kind = word();
    auto source = unescape(word());
    if (path.empty() || !path.view().starts_with('/') || kind.empty() || kind.size() > 80 ||
        line.empty())
        return;
    bool network = kind == "cifs" || kind == "smb3" || kind == "nfs" || kind == "nfs4" ||
                   kind == "fuse.sshfs" || kind == "fuse.davfs" || kind == "davfs" ||
                   kind == "fuse.gvfsd-fuse" || kind == "fuse.rclone";
    bool portable = kind == "fuse.jmtpfs" || kind == "fuse.simple-mtpfs" || kind == "fuse.mtpfs" ||
                    kind == "fuse.gphotofs";
    if (path.view() != "/" && !network && !portable &&
        !(source.view().starts_with("/dev/") && subtree == "/") &&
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
    r.type.assign(kind);
    r.device.assign(dev);
    if (source.view().starts_with("/dev/")) r.node.assign(base(source));
    r.remote = network;
    r.read_only = flag(options, "ro") || flag(word(), "ro");
    r.removable = portable || (!network && removable(dev));
    r.label.assign(path.view() == "/" ? View("Computer") : base(path));
    if (subtree != "/" || !network || source.empty()) return;
    auto src = source.view();
    if (kind == "fuse.sshfs") {
        auto at = src.find('@');
        if (at != View::npos) src.remove_prefix(at + 1);
    }
    if (src.find_first_of("@ ?#\r\n\t\\") != View::npos) return;
    if ((kind == "cifs" || kind == "smb3") && src.starts_with("//") &&
        src.find('/', 2) != View::npos)
        r.prefix.add("smb:").add(src);
    else if (kind == "nfs" || kind == "nfs4" || kind == "fuse.sshfs") {
        auto colon = src.find(":/");
        if (colon == View::npos || !colon || part(src, 0, colon).find('/') != View::npos) return;
        r.prefix.add(kind == "fuse.sshfs" ? "sftp://" : "nfs://")
            .add(part(src, 0, colon))
            .add(part(src, colon + 1));
    } else if ((kind == "davfs" || kind == "fuse.davfs") && src.starts_with("https://"))
        r.prefix.add("davs://").add(part(src, 8));
    while (r.prefix.view().ends_with('/')) r.prefix.trim(r.prefix.used - 1);
}
bool Volumes::scan() {
    watch = os::open("/proc/self/mountinfo");
    clipped = false;
    count = 0;
    if (!watch) return false;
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
                parse(line);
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
            Path value;
            if (raw.starts_with("$HOME/"))
                value = resolve(home(), part(raw, 6));
            else if (raw.starts_with('/'))
                value = resolve("/", raw);
            if (value.view() != home().view() && raw.find_first_of("\r\n\\\"") == View::npos)
                places[i + 2] = value;
            else
                places[i + 2].reset();
        }
    }
}
} // namespace files
