// SPDX-License-Identifier: GPL-3.0-or-later
// Test only. Ask a Common v2 provider for its expected prefix without
// invoking Files. The same 2 GB geometry as the loop fixtures lives entirely
// in anonymous memory. No path to a device or code from the application.
#include <infiltratr/filesystem_module_v2.h>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <time.h>
namespace {
constexpr uint64_t size = 2ull << 30;
constexpr size_t prefix = 1024;
bool valid(uint64_t at, uint32_t n) { return at <= size && n <= size - at; }
uint64_t ns(clockid_t which) {
    timespec t{};
    return clock_gettime(which, &t) ? 0 : uint64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}
} // namespace
int main(int argc, char **argv) {
    if (argc != 4) return 1;
    uint32_t variant{};
    auto end = argv[2] + std::strlen(argv[2]);
    auto result = std::from_chars(argv[2], end, variant);
    if (result.ec != std::errc{} || result.ptr != end) return 1;
    auto library = dlopen(argv[1], RTLD_LOCAL | RTLD_NOW);
    if (!library) return 2;
    auto get =
        reinterpret_cast<IfsFsModuleApiEntryV2>(dlsym(library, "infiltrator_filesystem_api_v2"));
    if (!get) return 3;
    auto volume =
        reinterpret_cast<const IfsFsVolumeOpsV2 *>(ifs_fs_group_v2(get(), IFS_FS_GROUP_VOLUME));
    if (!volume || volume->header.structure_bytes < sizeof(*volume) || !volume->format) return 4;
    auto memory = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED || std::fread(memory, 1, prefix, stdin) != prefix) return 5;
    IfsFsHostRuntimeV2 host{};
    host.abi_version = IFS_FS_HOST_ABI_V2;
    host.structure_bytes = sizeof host;
    host.capabilities = IFS_FS_HOST_EXCLUSIVE | IFS_FS_HOST_DURABLE | IFS_FS_HOST_CLOCK;
    host.volume_bytes = size;
    host.logical_sector_bytes = host.physical_sector_bytes = 512;
    host.maximum_transfer_bytes = 65536;
    host.context = memory;
    host.read_at = [](void *p, uint64_t at, void *out, uint32_t n) {
        if (!valid(at, n) || !out) return -1;
        std::memcpy(out, static_cast<char *>(p) + at, n);
        return 0;
    };
    host.write_at = [](void *p, uint64_t at, const void *in, uint32_t n) {
        if (!valid(at, n) || !in) return -1;
        std::memcpy(static_cast<char *>(p) + at, in, n);
        return 0;
    };
    host.flush = [](void *) { return 0; };
    host.allocate = [](void *, size_t n) { return std::calloc(1, n); };
    host.release = [](void *, void *p) { std::free(p); };
    host.realtime_ns = [](void *) { return ns(CLOCK_REALTIME); };
    host.monotonic_ns = [](void *) { return ns(CLOCK_MONOTONIC); };
    host.random_bytes = [](void *, void *p, uint32_t n) {
        return getrandom(p, n, 0) == n ? 0 : -1;
    };
    if (volume->format(&host, variant, argv[3], 0) != IFS_FS_OK) return 6;
    if (std::fwrite(memory, 1, prefix, stdout) != prefix || std::fflush(stdout)) return 7;
    munmap(memory, size);
    return dlclose(library) != 0;
}
