// SPDX-License-Identifier: GPL-3.0-or-later
#include "format.hpp"
#include "desktop.hpp"
#include <infiltratr/filesystem_format_choices_v2.h>
#include <infiltratr/filesystem_media_v2.h>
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
            if (defaults && defaults->get_default &&
                defaults->get_default(&item.profile) == IFS_FS_OK &&
                ifs_fs_format_profile_v2_valid(&item.profile)) {
                kind = "default";
                item.alternate_probe_variant = item.profile.probe_variant;
            } else {
                item.profile = {};
                kind = "manual";
            }
        }
        return 1;
    }
};
struct Block {
    int fd;
    U64 size;
    bool wrote{};
    bool valid(U64 at, U32 n) const { return at <= size && n <= size - at && size <= INT64_MAX; }
    static int read_at(void *p, U64 at, void *buf, U32 n) {
        auto &b = *static_cast<Block *>(p);
        return buf && b.valid(at, n) && pread(b.fd, buf, n, at) ? 0 : -1;
    }
    static int write_at(void *p, U64 at, const void *buf, U32 n) {
        auto &b = *static_cast<Block *>(p);
        if (!buf || !b.valid(at, n)) return -1;
        while (n) {
            long rc = sys(__NR_pwrite64, b.fd, buf, n, at);
            if (rc == -EINTR) continue;
            if (rc <= 0) return -1;
            b.wrote = true;
            buf = static_cast<const Byte *>(buf) + rc;
            at += rc;
            n -= rc;
        }
        return 0;
    }
    static int flush(void *p) { return sys(__NR_fsync, static_cast<Block *>(p)->fd) == 0 ? 0 : -1; }
    static void *allocate(void *, size_t n) {
        if (n > SIZE_MAX - 16) return nullptr;
        long mem = sys(__NR_mmap, 0, n + 16, 3, 0x22, -1, 0);
        if (mem < 0) return nullptr;
        *reinterpret_cast<size_t *>(mem) = n + 16;
        return reinterpret_cast<void *>(mem + 16);
    }
    static void release(void *, void *p) {
        if (!p) return;
        auto mem = static_cast<Byte *>(p) - 16;
        sys(__NR_munmap, mem, *reinterpret_cast<size_t *>(mem));
    }
    static U64 ns(int which) {
        Time t{};
        if (sys(__NR_clock_gettime, which, &t) || t.sec < 0 ||
            U64(t.sec) > (UINT64_MAX - U64(t.nano)) / 1000000000)
            return 0;
        return U64(t.sec) * 1000000000 + U64(t.nano);
    }
    static int entropy(void *, void *buf, U32 n) {
        while (n) {
            long rc = sys(__NR_getrandom, buf, n, 0);
            if (rc == -EINTR) continue;
            if (rc <= 0) return -1;
            n -= rc;
            buf = static_cast<Byte *>(buf) + rc;
        }
        return 0;
    }
    long format(const Module &m, const FormatRequest &request, U32 logical, U32 physical) {
        auto variant = request.choice.variant;
        IfsFsFormatChoiceV2 item{};
        bool found = false;
        for (unsigned i = 0; i < FormatList::limit; ++i) {
            View kind;
            if (m.option(i, item, kind) != 1) break;
            auto &profile = item.profile;
            if (kind == "manual" || (kind == "default" && profile.format_variant != variant)) {
                profile.probe_variant = item.alternate_probe_variant = variant;
                profile.flags = IFS_FS_FORMAT_ACCEPTS_LABEL;
            } else if (profile.format_variant != variant)
                continue;
            // A default profile describes the qualification image. Only explicit
            // advertised choices impose hard volume bounds.
            if ((kind == "choice" && (size < profile.minimum_bytes ||
                                      (profile.maximum_bytes && size > profile.maximum_bytes))) ||
                (request.flags & ~item.supported_format_flags) || !request.label.good ||
                !valid_utf8(request.label) ||
                (!request.label.empty() && !(profile.flags & IFS_FS_FORMAT_ACCEPTS_LABEL)))
                return -EINVAL;
            found = true;
            break;
        }
        if (!found) return -EOPNOTSUPP;
        bool require_check = item.profile.flags & IFS_FS_FORMAT_REQUIRE_CHECK;
        if (require_check && (!m.core->mount || !m.core->unmount || !m.volume->check ||
                              !(m.core->header.capabilities & IFS_FS_CORE_MOUNT) ||
                              !(m.volume->header.capabilities & IFS_FS_VOLUME_CHECK)))
            return -EOPNOTSUPP;
        IfsFsHostRuntimeV2 host{};
        host.abi_version = IFS_FS_HOST_ABI_V2;
        host.structure_bytes = sizeof host;
        host.capabilities = IFS_FS_HOST_EXCLUSIVE | IFS_FS_HOST_DURABLE | IFS_FS_HOST_CLOCK;
        host.volume_bytes = size;
        host.logical_sector_bytes = logical;
        host.physical_sector_bytes = physical;
        host.maximum_transfer_bytes = 65536;
        host.context = this;
        host.read_at = read_at;
        host.write_at = write_at;
        host.flush = flush;
        host.allocate = allocate;
        host.release = release;
        host.monotonic_ns = [](void *) { return ns(1); };
        host.realtime_ns = [](void *) { return ns(0); };
        host.random_bytes = entropy;
        if (!ifs_fs_host_v2_valid(&host)) return -EINVAL;
        // EXT reserves the first 1024 bytes. A previous FAT boot record
        // survives there and can leave Linux unable to identify the volume.
        // Record only a positively identified FAT BPB, before the provider
        // runs. An unsuccessful format must never trigger any cleanup.
        Byte prior[512]{};
        View format_id(m.api->format_id);
        bool reserved_prefix = format_id == "ext2" || format_id == "ext3" || format_id == "ext4";
        bool had_fat = reserved_prefix && !read_at(this, 0, prior, sizeof prior) &&
                       prior[510] == 0x55 && prior[511] == 0xaa &&
                       (prior[0] == 0xeb || prior[0] == 0xe9) && !prior[11] &&
                       (prior[12] == 2 || prior[12] == 4 || prior[12] == 8 || prior[12] == 16) &&
                       prior[13] && !(prior[13] & (prior[13] - 1)) && (prior[14] || prior[15]) &&
                       (prior[16] == 1 || prior[16] == 2) &&
                       (!__builtin_memcmp(prior + 82, "FAT32   ", 8) ||
                        !__builtin_memcmp(prior + 54, "FAT16   ", 8) ||
                        !__builtin_memcmp(prior + 54, "FAT12   ", 8));
        int rc = m.volume->format(&host, variant, request.label.c(), request.flags);
        if (!wrote || flush(this) || rc != IFS_FS_OK) return -EIO;
        host.capabilities = IFS_FS_HOST_READ_ONLY | IFS_FS_HOST_CLOCK;
        host.write_at = nullptr;
        host.flush = nullptr;
        U32 detected{};
        if (m.core->probe(&host, &detected) != IFS_FS_OK) return -EIO;
        if (detected != item.profile.probe_variant) {
            if (detected != item.alternate_probe_variant) return -EIO;
            auto media = ifs_fs_volume_media_v2(m.api);
            IfsFsMediaTargetV2 target{&host, variant};
            IfsFsMediaInfoV2 result{};
            result.structure_bytes = sizeof result;
            if (!media || !media->inspect || media->inspect(&target, &result) != IFS_FS_OK ||
                result.variant != variant)
                return -EIO;
        }
        if (had_fat) {
            Byte first_sector[512];
            if (read_at(this, 0, first_sector, sizeof first_sector)) return -EIO;
            if (!__builtin_memcmp(first_sector, prior, sizeof prior)) {
                // Leave boot code and nonempty partition entries untouched.
                auto end = !__builtin_memcmp(prior + 82, "FAT32   ", 8) ? 90 : 62;
                __builtin_memset(first_sector + 11, 0, end - 11);
                bool table = false;
                for (unsigned n = 446; n < 510; n++) table |= prior[n] != 0;
                if (!table) first_sector[510] = first_sector[511] = 0;
                if (write_at(this, 0, first_sector, sizeof first_sector) || flush(this))
                    return -EIO;
                U32 confirmed{};
                if (m.core->probe(&host, &confirmed) != IFS_FS_OK || confirmed != detected)
                    return -EIO;
            }
        }
        if (require_check) {
            void *volume = nullptr;
            IfsFsVolumeInfoV2 info{};
            info.structure_bytes = sizeof info;
            if (m.core->mount(&host, &volume, &info) != IFS_FS_OK || !volume) return -EIO;
            uint64_t errors = 0;
            auto checked = m.volume->check(volume, 0, &errors);
            if (m.core->unmount(volume) != IFS_FS_OK || checked != IFS_FS_OK || errors) return -EIO;
        }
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
    Block b{fd.n, capacity};
    auto rc = b.format(m, *this, logical, physical);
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
