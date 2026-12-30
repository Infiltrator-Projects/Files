// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
#include <infiltratr/filesystem_media_v2.h>

namespace files {
// Generic Common v2 partition adapter. The provider alone chooses offsets
// and bytes. The caller can run a formatter and ask the provider to verify it.
class FormatIO {
    IfsFsHostRuntimeV2 host{};
    int fd;
    U64 size;
    bool wrote{};
    bool valid(U64 at, U32 n) const { return at <= size && n <= size - at && size <= INT64_MAX; }
    static int read_at(void *p, U64 at, void *buf, U32 n) {
        auto &b = *static_cast<FormatIO *>(p);
        return buf && b.valid(at, n) && os::pread(b.fd, buf, n, at) ? 0 : -1;
    }
    static int write_at(void *p, U64 at, const void *buf, U32 n) {
        auto &b = *static_cast<FormatIO *>(p);
        if (!buf || !b.valid(at, n)) return -1;
        while (n) {
            long rc = os::sys(__NR_pwrite64, b.fd, buf, n, at);
            if (rc == -EINTR) continue;
            if (rc <= 0) return -1;
            b.wrote = true;
            buf = static_cast<const Byte *>(buf) + rc;
            at += rc;
            n -= rc;
        }
        return 0;
    }
    static int flush(void *p) {
        return os::sys(__NR_fsync, static_cast<FormatIO *>(p)->fd) == 0 ? 0 : -1;
    }
    static void *allocate(void *, size_t n) {
        if (n > SIZE_MAX - 16) return nullptr;
        long mem = os::sys(__NR_mmap, 0, n + 16, 3, 0x22, -1, 0);
        if (mem < 0) return nullptr;
        *reinterpret_cast<size_t *>(mem) = n + 16;
        return reinterpret_cast<void *>(mem + 16);
    }
    static void release(void *, void *p) {
        if (!p) return;
        auto mem = static_cast<Byte *>(p) - 16;
        os::sys(__NR_munmap, mem, *reinterpret_cast<size_t *>(mem));
    }
    static U64 ns(int which) {
        os::Time t{};
        if (os::sys(__NR_clock_gettime, which, &t) || t.sec < 0 ||
            U64(t.sec) > (UINT64_MAX - U64(t.nano)) / 1000000000)
            return 0;
        return U64(t.sec) * 1000000000 + U64(t.nano);
    }
    static int entropy(void *, void *buf, U32 n) {
        while (n) {
            long rc = os::sys(__NR_getrandom, buf, n, 0);
            if (rc == -EINTR) continue;
            if (rc <= 0) return -1;
            n -= rc;
            buf = static_cast<Byte *>(buf) + rc;
        }
        return 0;
    }

  public:
    FormatIO(int descriptor, U64 bytes, U32 logical, U32 physical) : fd(descriptor), size(bytes) {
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
    }
    FormatIO(const FormatIO &) = delete;
    FormatIO &operator=(const FormatIO &) = delete;
    U64 capacity() const { return size; }
    long apply(const IfsFsVolumeOpsV2 &volume, U32 variant, const char *label, U32 flags) {
        if (!host.write_at || !ifs_fs_host_v2_valid(&host)) return -EINVAL;
        int rc = volume.format(&host, variant, label, flags);
        host.capabilities = IFS_FS_HOST_READ_ONLY | IFS_FS_HOST_CLOCK;
        host.write_at = nullptr;
        host.flush = nullptr;
        return wrote && !flush(this) && rc == IFS_FS_OK ? 0 : -EIO;
    }
    bool probe(const IfsFsCoreOpsV2 &core, U32 &detected) const {
        return !host.write_at && core.probe(&host, &detected) == IFS_FS_OK;
    }
    bool confirm(const IfsFsVolumeMediaOpsV2 *media, U32 variant) const {
        IfsFsMediaTargetV2 target{&host, variant};
        IfsFsMediaInfoV2 result{};
        result.structure_bytes = sizeof result;
        return !host.write_at && media && media->inspect &&
               media->inspect(&target, &result) == IFS_FS_OK && result.variant == variant;
    }
    bool check(const IfsFsCoreOpsV2 &core, const IfsFsVolumeOpsV2 &volume) const {
        void *mounted = nullptr;
        IfsFsVolumeInfoV2 info{};
        info.structure_bytes = sizeof info;
        if (host.write_at || core.mount(&host, &mounted, &info) != IFS_FS_OK || !mounted)
            return false;
        uint64_t errors = 0;
        auto checked = volume.check(mounted, 0, &errors);
        return core.unmount(mounted) == IFS_FS_OK && checked == IFS_FS_OK && !errors;
    }
};
} // namespace files
