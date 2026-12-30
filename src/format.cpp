// SPDX-License-Identifier: GPL-3.0-or-later
#include "format.hpp"
#include "desktop.hpp"
#include <infiltratr/filesystem_format_choices_v2.h>
#include "format_io.hpp"
#include <linux/fs.h>
#include <new>

namespace files {
using namespace os;
namespace {
bool simple(View s) {
    if (!leaf(s) || s.front() == '.') return false;
    for (char c : s)
        if (!digit(c) && !(lower(c) >= 'a' && lower(c) <= 'z') && c != '-' && c != '_' && c != '.')
            return false;
    return true;
}
bool trusted(int fd) {
    Info st{};
    return inspect(fd, st) && folder(st) && !st.st_uid && !(st.st_mode & 0022);
}
Fd modules() {
    auto root = directory("/System");
    if (!root || !trusted(root.n)) return {};
    auto dir = openat(root.n, "Filesystems", O_DIRECTORY);
    if (!dir || !trusted(dir.n)) return {};
    return dir;
}
struct Module {
    Map image;
    const IfsFsModuleApiV2 *api{};
    const IfsFsCoreOpsV2 *core{};
    const IfsFsVolumeOpsV2 *volume{};
    bool load(int dir, View name, const char *expected = nullptr) {
        if (dir < 0 || !simple(name) || !name.ends_with(".so")) return false;
        Fd fd = openat(dir, Name(name).c());
        if (!fd) return false;
        auto entry = reinterpret_cast<IfsFsModuleApiEntryV2>(bind_formatter(fd.n, image));
        if (!entry || !(api = entry()) ||
            !ifs_fs_api_v2_valid(api, expected ? expected : api->format_id) ||
            !(api->runtime_profiles & IFS_FS_PROFILE_HOSTED))
            return false;
        core = reinterpret_cast<const IfsFsCoreOpsV2 *>(ifs_fs_group_v2(api, IFS_FS_GROUP_CORE));
        volume =
            reinterpret_cast<const IfsFsVolumeOpsV2 *>(ifs_fs_group_v2(api, IFS_FS_GROUP_VOLUME));
        return core && (core->header.capabilities & IFS_FS_CORE_PROBE) && core->probe && volume &&
               (volume->header.capabilities & IFS_FS_VOLUME_FORMAT) && volume->format;
    }
    long option(unsigned index, IfsFsFormatChoiceV2 &item, View &kind) const {
        item = {};
        item.structure_bytes = sizeof item;
        if (auto ops = ifs_fs_format_choices_v2(api)) {
            int rc = ops->get_choice(index, &item);
            if (rc == IFS_FS_END && index) return 0;
            if (rc != IFS_FS_OK || !ifs_fs_format_choice_v2_valid(&item)) return -EINVAL;
            kind = "choice";
        } else {
            if (index) return 0;
            auto defaults = reinterpret_cast<const IfsFsFormatProfileOpsV2 *>(
                ifs_fs_group_v2(api, IFS_FS_GROUP_FORMAT_PROFILE));
            item.profile.structure_bytes = sizeof item.profile;
            if (defaults) {
                if (!defaults->get_default || defaults->get_default(&item.profile) != IFS_FS_OK ||
                    !ifs_fs_format_profile_v2_valid(&item.profile))
                    return -EINVAL;
                kind = "default";
                item.alternate_probe_variant = item.profile.probe_variant;
            } else {
                item.profile = {};
                kind = "manual";
            }
        }
        return 1;
    }
    long format(FormatIO &io, U32 variant, const Name &label, U32 flags) const {
        IfsFsFormatChoiceV2 item{};
        View kind;
        bool found = false;
        for (unsigned i = 0; i < FormatList::limit; ++i) {
            auto rc = option(i, item, kind);
            if (rc < 0) return rc;
            if (!rc) break;
            if (kind == "choice" && item.profile.format_variant != variant) continue;
            found = true;
            break;
        }
        if (!found) return -EOPNOTSUPP;
        const auto &profile = item.profile;
        // A default is editable. Changing the input must neither grant
        // label support nor drop a required check. A module with no profile
        // receives manual inputs directly through the base VOLUME API.
        if ((kind == "choice" &&
             (io.capacity() < profile.minimum_bytes ||
              (profile.maximum_bytes && io.capacity() > profile.maximum_bytes))) ||
            (flags & ~item.supported_format_flags) || !label.good || !valid_utf8(label) ||
            (!label.empty() && kind != "manual" && !(profile.flags & IFS_FS_FORMAT_ACCEPTS_LABEL)))
            return -EINVAL;
        bool require_check = profile.flags & IFS_FS_FORMAT_REQUIRE_CHECK;
        if (require_check && (!core->mount || !core->unmount || !volume->check ||
                              !(core->header.capabilities & IFS_FS_CORE_MOUNT) ||
                              !(volume->header.capabilities & IFS_FS_VOLUME_CHECK)))
            return -EOPNOTSUPP;
        if (auto rc = io.apply(*volume, variant, label.c(), flags)) return rc;
        U32 detected{};
        if (!io.probe(*core, detected)) return -EIO;
        bool mapped = kind != "manual" && profile.format_variant == variant;
        if (mapped && detected != profile.probe_variant && detected != item.alternate_probe_variant)
            return -EIO;
        // An alternate result or an unmapped, differing variant requires
        // independent confirmation by this provider's media inspector.
        if (detected != (mapped ? profile.probe_variant : variant) &&
            !io.confirm(ifs_fs_volume_media_v2(api), variant))
            return -EIO;
        if (require_check && !io.check(*core, *volume)) return -EIO;
        return 0;
    }
};
bool attribute(View path, View key, U64 &value) {
    auto fd = os::open(join(path, key));
    char data[48];
    if (!fd) return false;
    auto n = read(fd.n, data, sizeof data);
    return n > 1 && data[n - 1] == '\n' && parse(View(data, n - 1), value);
}
} // namespace
long FormatList::scan(int output) {
    count = 0;
    if (!storage.get(sizeof(FormatOption) * limit)) return -ENOMEM;
    options = ::new (storage.p) FormatOption[limit]{};
    Directory dir(modules());
    View file;
    if (!dir.fd) return 0;
    while (dir.next(file)) {
        Module m;
        if (!m.load(dir.fd.n, file)) continue;
        Line prefix(m.api->format_id);
        prefix.ch('\t').add(file);
        if (output == 1) {
            if (!print(prefix.ch('\n'))) return -EIO;
            continue;
        }
        for (unsigned i = 0;; ++i) {
            IfsFsFormatChoiceV2 item{};
            View kind;
            auto rc = m.option(i, item, kind);
            if (rc < 0) return rc;
            if (!rc) break;
            if (count == limit) return -E2BIG;
            auto &row = options[count++];
            row = {Name(m.api->format_id), Name(file),
                   Name(item.name),        item.profile.format_variant,
                   item.profile.flags,     item.supported_format_flags,
                   kind == "manual",       kind != "choice"};
            if (output == 2) {
                auto line = prefix;
                line.ch('\t');
                if (row.manual)
                    line.ch('-');
                else
                    line.number(row.variant);
                line.ch('\t')
                    .number(row.flags)
                    .ch('\t')
                    .number(row.supported)
                    .ch('\t')
                    .add(kind)
                    .ch('\t')
                    .add(row.name)
                    .ch('\n');
                if (!line.good || !print(line)) return -EIO;
            }
        }
    }
    return dir.error;
}
long FormatRequest::identify(View target) {
    if (!target.starts_with("/dev/") || !simple(part(target, 5))) return -EINVAL;
    Info info{};
    if (os::stat(target, info) || type(info) != 0060000) return -ENODEV;
    auto r = info.st_rdev;
    major_id = (r >> 8) & 4095;
    minor_id = (r & 255) | ((r >> 12) & 0xfffff00);
    Path sysfs("/sys/dev/block/");
    sysfs.number(major_id).ch(':').number(minor_id);
    auto parent_disk = sysfs;
    parent_disk.add("/..");
    U64 partition{}, sectors{}, ro{};
    if (!attribute(sysfs, "partition", partition) || !partition ||
        !attribute(parent_disk, "diskseq", sequence) || !sequence ||
        !attribute(sysfs, "start", start) || !attribute(sysfs, "size", sectors) || !sectors ||
        sectors > INT64_MAX / 512 || !attribute(sysfs, "ro", ro) || ro)
        return -ENODEV;
    bytes = sectors * 512;
    device.assign(target);
    return 0;
}
long FormatRequest::execute(Path &answer, bool interactive) const {
    Module m;
    auto dir = modules();
    if (!m.load(dir.n, choice.module, choice.id.c())) return -EOPNOTSUPP;
    if (!mounted_root.empty()) {
        // An automatic unmount is confined to the root selected in this window.
        // A typed path or a CLI invocation cannot request an unmount.
        FormatRequest checked;
        Info mount{}, node{};
        if (!interactive || mounted_root.view() == "/" || checked.identify(device) ||
            checked.sequence != sequence || checked.major_id != major_id ||
            checked.minor_id != minor_id || checked.start != start || checked.bytes != bytes ||
            os::stat(mounted_root, mount) || !folder(mount) || os::stat(device, node) ||
            mount.st_dev != node.st_rdev)
            return -ESTALE;
        Path reply;
        if (auto rc = platform_request("unmount", device, reply)) return rc;
    }
    auto fd = os::open(device, O_RDWR | O_EXCL);
    if (!fd && interactive && (fd.n == -EACCES || fd.n == -EPERM)) {
        if (auto rc = exclusive_partition(device, fd)) return rc;
    }
    if (!fd) return fd.n;
    FormatRequest current;
    Info opened{}, visible{};
    U64 disk{}, capacity{};
    U32 logical{}, physical{}, ro{};
    if (current.identify(device) || current.start != start || current.bytes != bytes ||
        current.sequence != sequence || current.major_id != major_id ||
        current.minor_id != minor_id || !inspect(fd.n, opened) || type(opened) != 0060000 ||
        os::stat(device, visible) || !same(opened, visible) ||
        sys(__NR_ioctl, fd.n, BLKGETDISKSEQ, &disk) || disk != sequence ||
        sys(__NR_ioctl, fd.n, BLKGETSIZE64, &capacity) || capacity != bytes)
        return -ESTALE;
    if (sys(__NR_ioctl, fd.n, BLKROGET, &ro) || ro || sys(__NR_ioctl, fd.n, BLKSSZGET, &logical) ||
        logical < 512 || logical > 65536 || (logical & (logical - 1)) || capacity % logical ||
        sys(__NR_ioctl, fd.n, BLKPBSZGET, &physical) || physical < logical || physical > 65536 ||
        (physical & (physical - 1)))
        return -EINVAL;
    FormatIO io(fd.n, capacity, logical, physical);
    auto rc = m.format(io, choice.variant, label, flags);
    if (!rc) answer.assign(choice.id).add(" partition formatted and verified");
    return rc;
}
int format_cli(int argc, char **argv) {
    View op = argv[1];
    if (argc == 2 && op != "--format") {
        FormatList formats;
        return formats.scan(op == "--list-formats" ? 1 : 2) ? 2 : 0;
    }
    FormatRequest request;
    U64 v{}, maj{}, min_id{}, seq{}, flags{};
    if (op != "--format" || argc < 9 || argc > 11 || sys(__NR_geteuid) != 0 ||
        !ifs_fs_format_id_valid(argv[2]) || !parse(argv[4], v) || v > UINT32_MAX ||
        !parse(argv[6], maj) || !parse(argv[7], min_id) || !parse(argv[8], seq) ||
        (argc == 11 && (!parse(argv[10], flags) || flags > UINT32_MAX)) ||
        request.identify(argv[5]) || request.major_id != maj || request.minor_id != min_id ||
        request.sequence != seq) {
        print("Invalid or stale partition request\n", 2);
        return 2;
    }
    request.choice.id.assign(argv[2]);
    request.choice.module.assign(argv[3]);
    request.choice.variant = v;
    if (argc >= 10) request.label.assign(argv[9]);
    request.flags = flags;
    Path answer;
    if (auto rc = request.execute(answer, false)) {
        print(describe(rc), 2);
        print("\n", 2);
        return 1;
    }
    print(answer.ch('\n'));
    return 0;
}
} // namespace files
