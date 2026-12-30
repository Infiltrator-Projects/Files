// SPDX-License-Identifier: GPL-3.0-or-later
// CI-only Common v2 provider. No filesystem implementation. Accept only
// the small, prefilled loop fixture and change one unaligned 4-byte field.
#include <infiltratr/filesystem_module_v2.h>
namespace {
using Host = IfsFsHostRuntimeV2;
constexpr uint64_t bytes = 4u << 20, marker = 123457;
int profile(IfsFsFormatProfileV2 *p) {
    *p = {sizeof(*p), IFS_FS_FORMAT_REQUIRE_CHECK, 701, 8888, 0, 0, bytes, bytes, bytes, 0};
    return IFS_FS_OK;
}
int format(const Host *host, uint32_t variant, const char *, uint32_t) {
    uint32_t sentinel{};
    if (!ifs_fs_host_v2_valid(host) || !host->write_at || host->volume_bytes != bytes ||
        host->read_at(host->context, 0, &sentinel, sizeof sentinel) || sentinel != 0x5a5a5a5a)
        return IFS_FS_INVALID;
    if (variant == 951) return IFS_FS_OK; // Success without any write.
    if (host->write_at(host->context, marker, &variant, sizeof variant) || variant == 950)
        return IFS_FS_IO_ERROR;
    return IFS_FS_OK;
}
bool read_marker(const Host *host, uint32_t &value) {
    return ifs_fs_host_v2_valid(host) && (host->capabilities & IFS_FS_HOST_READ_ONLY) &&
           !host->write_at && !host->flush &&
           !host->read_at(host->context, marker, &value, sizeof value);
}
int probe(const Host *host, uint32_t *variant) {
    if (!read_marker(host, *variant)) return IFS_FS_IO_ERROR;
    if (*variant == 701)
        *variant = 8888;
    else if (*variant == 948)
        *variant = 949; // Mismatched result with no inspector.
    return IFS_FS_OK;
}
int mount(const Host *host, void **volume, IfsFsVolumeInfoV2 *) {
    *volume = const_cast<Host *>(host);
    return IFS_FS_OK;
}
int check(void *volume, uint32_t, uint64_t *errors) {
    uint32_t value{};
    if (!read_marker(static_cast<const Host *>(volume), value)) return IFS_FS_IO_ERROR;
    *errors = value == 947; // An edited variant must still run this check.
    return IFS_FS_OK;
}
int unmount(void *) { return IFS_FS_OK; }
constexpr IfsFsCoreOpsV2 core{.header = {IFS_FS_GROUP_ABI_V2, sizeof(core), IFS_FS_GROUP_CORE, 0,
                                         IFS_FS_CORE_PROBE | IFS_FS_CORE_MOUNT},
                              .probe = probe,
                              .mount = mount,
                              .unmount = unmount};
constexpr IfsFsVolumeOpsV2 volume{.header = {IFS_FS_GROUP_ABI_V2, sizeof(volume),
                                             IFS_FS_GROUP_VOLUME, 0,
                                             IFS_FS_VOLUME_FORMAT | IFS_FS_VOLUME_CHECK},
                                  .check = check,
                                  .format = format};
constexpr IfsFsFormatProfileOpsV2 defaults{{IFS_FS_GROUP_ABI_V2, sizeof(defaults),
                                            IFS_FS_GROUP_FORMAT_PROFILE, 0,
                                            IFS_FS_FORMAT_PROFILE_DEFAULT},
                                           profile};
const IfsFsGroupHeaderV2 *group(uint32_t id, uint32_t, uint32_t) {
    if (id == IFS_FS_GROUP_CORE) return &core.header;
    if (id == IFS_FS_GROUP_VOLUME) return &volume.header;
    if (id == IFS_FS_GROUP_FORMAT_PROFILE) return &defaults.header;
    return nullptr;
}
constexpr IfsFsModuleApiV2 api{IFS_FS_COMMON_ABI_V2,
                               sizeof(api),
                               "fixture_73",
                               IFS_FS_PROFILE_HOSTED,
                               IFS_FS_GROUP_BIT(IFS_FS_GROUP_CORE) |
                                   IFS_FS_GROUP_BIT(IFS_FS_GROUP_VOLUME) |
                                   IFS_FS_GROUP_BIT(IFS_FS_GROUP_FORMAT_PROFILE),
                               group};
} // namespace
extern "C" __attribute__((visibility("default"))) const IfsFsModuleApiV2 *
infiltrator_filesystem_api_v2() {
    return &api;
}
