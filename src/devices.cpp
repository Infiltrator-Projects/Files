// SPDX-License-Identifier: GPL-3.0-or-later
#include "language.hpp"
#include "volumes.hpp"
namespace files {
namespace {
using namespace os;
// Only read kernel attributes and device alias names. Never open a block device.
Name attribute(View root, View key) {
    Name value;
    auto p = join(root, key);
    if (!p.good) return {};
    auto fd = os::open(p);
    if (!fd) return {};
    char bytes[256];
    auto n = read(fd.n, bytes, sizeof bytes);
    if (n <= 0 || n >= long(sizeof bytes)) return {};
    if (bytes[n - 1] == '\n') --n;
    value.assign(View(bytes, size_t(n)));
    return value;
}
Name label_text(View input) {
    Name result;
    while (!input.empty()) {
        if (input.starts_with("\\x") && input.size() >= 4) {
            U64 c;
            if (parse(part(input, 2, 2), c, 16) && c > 0 && c <= 255) {
                result.ch(char(c));
                input.remove_prefix(4);
                continue;
            }
        }
        result.ch(input.front());
        input.remove_prefix(1);
    }
    return result;
}
struct Labels {
    struct Entry {
        Name node, text;
    };
    Entry entries[128];
    unsigned count{};
    void load(View root) {
        Directory list(directory(root));
        View label;
        while (count < 128 && list.next(label)) {
            char dest[4096];
            Name raw(label);
            auto n = sys(__NR_readlinkat, list.fd.n, raw.c(), dest, sizeof dest);
            if (n < 1 || size_t(n) >= sizeof dest) continue;
            auto name = base(View(dest, size_t(n)));
            if (!leaf(name)) continue;
            entries[count++] = {Name(name), label_text(label)};
        }
    }
    View find(View node) const {
        for (unsigned i = 0; i < count; ++i)
            if (entries[i].node.view() == node) return entries[i].text;
        return {};
    }
};
} // namespace
void Volumes::label_volumes(View aliases) {
    Labels labels;
    labels.load(aliases);
    for (unsigned i = 0; i < count; i++) {
        auto &v = rows[i];
        if (v.node.empty() || v.remote) continue;
        auto label = labels.find(v.node);
        if (!label.empty()) {
            v.label.assign(label);
            v.named = true;
        }
    }
}
bool Volumes::report_devices(Text<32768> &out, View root, View aliases) const {
    out.reset();
    os::Directory list(os::directory(root));
    if (list.error) {
        out.add(tr("Kernel block device list unavailable.\n"));
        return false;
    }
    Labels labels;
    labels.load(aliases);
    unsigned visited = 0;
    View item;
    while (list.next(item)) {
        if (++visited > 4096 || out.used > 27000) break;
        Path path = join(root, item);
        if (!leaf(item) || !path.good) continue;
        auto media = attribute(path, "removable");
        bool partition = !attribute(path, "partition").empty();
        if (partition && media.empty()) media = attribute(Path(path).add("/.."), "removable");
        if (media.view() != "1") continue;
        U64 sectors{};
        if (!files::parse(attribute(path, "size"), sectors) || !sectors || sectors > ~U64(0) / 512)
            continue;
        auto device = attribute(path, "dev");
        auto id = device.view();
        U64 major, minor;
        if (!files::parse(field(id, ':'), major) || !files::parse(id, minor)) continue;
        auto flags = attribute(path, "ro");
        auto label = labels.find(item);
        Text<16384> line;
        line.add("/dev/")
            .add(printable_path(item))
            .add(partition ? tr("    partition") : tr("    device"));
        if (!label.empty()) line.add("    ").add(printable_path(label));
        line.add("    ").number(sectors * 512).add(" bytes");
        if (flags.view() == "1") line.add(tr("    read only"));
        bool mounted = false;
        for (unsigned i = 0; i < count; i++) {
            if (rows[i].device.view() != device.view()) continue;
            line.add(tr("\n    Mounted at ")).add(printable_path(rows[i].root));
            mounted = true;
        }
        if (!mounted) line.add(tr("\n    No matching mount in this session"));
        line.ch('\n');
        if (!line.good || line.used + out.used > 32000) {
            out.add(tr("Partial device listing.\n"));
            return false;
        }
        out.add(line);
    }
    if (list.error || visited > 4096 || out.used > 27000 || clipped) {
        out.add(tr("Partial device listing.\n"));
        return false;
    }
    if (out.empty()) out.add(tr("No devices with removable media reported by the kernel.\n"));
    return true;
}
} // namespace files
