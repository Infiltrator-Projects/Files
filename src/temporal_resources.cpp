// SPDX-License-Identifier: GPL-3.0-or-later
// The clock and calendar packages are optional, first-party Linux resources.
// Fixed temporal ABI-1 and filesystem ABI-2 symbols in protected system trees
// are accepted. No application path, search path, dependency resolution,
// initialisers, text relocations or executable anonymous pages are involved.
#include "presentation.hpp"
#include "format.hpp"
#include <infiltratr/filesystem_module_v2.h>
#include "../common/src/temporal_module_internal.h"
#include <elf.h>
namespace files {
using namespace os;
namespace {
constexpr size_t limit = 4 * 1024 * 1024;
constexpr U64 page = 4096;

bool installed(int fd, bool dir) {
    Info s{};
    return fd >= 0 && inspect(fd, s) && (dir ? folder(s) : regular(s)) && s.st_uid == 0 &&
           !(s.st_mode & 0022);
}
Fd resource_directory(bool clock) {
    View path = clock ? INFILTRATR_TEMPORAL_NATIVE_CLOCK_DIRECTORY
                      : INFILTRATR_TEMPORAL_NATIVE_CALENDAR_DIRECTORY;
    Fd dir = directory("/");
    path.remove_prefix(1);
    while (!path.empty()) {
        Name child(field(path, '/'));
        if (!installed(dir.n, true) || !leaf(child)) return {};
        dir = openat(dir.n, child.c(), O_RDONLY | O_DIRECTORY);
    }
    if (!installed(dir.n, true)) return {};
    return dir;
}
// Calendars can request the locale. Other environment values have no
// meaning at this boundary. An absent weak nl_langinfo selects their own
// locale fallback.
char *locale_environment(const char *name) {
    View key(name);
    if (key != "LANG" && key != "LANGUAGE" && key != "LC_ALL" && key != "LC_MESSAGES" &&
        key != "LC_TIME")
        return nullptr;
    View value = env(key);
    return value.empty() ? nullptr : const_cast<char *>(value.data());
}
struct Resource {
    Map file;
    const Elf64_Phdr *code{}, *data{}, *relro{};
    const Elf64_Sym *symbols{};
    size_t count{};
    View strings;
    const Elf64_Shdr *relocations{};
    U64 metadata{}, provider{};
    size_t extent{};
    template <class T> const T *at(U64 offset, U64 n = 1) const {
        if (!n || offset > file.size || n > (file.size - offset) / sizeof(T) || offset % alignof(T))
            return nullptr;
        return reinterpret_cast<const T *>(file.p + offset);
    }
    View name(const Elf64_Sym &sym) const {
        auto tail = part(strings, sym.st_name);
        auto end = tail.find('\0');
        return end == View::npos ? View{} : part(tail, 0, end);
    }
    bool headers(int fd, bool clock, bool filesystem = false) {
        Info info{};
        if (!installed(fd, false) || !inspect(fd, info) || info.st_size < 4096 ||
            U64(info.st_size) > limit || !file.get(size_t(info.st_size)) ||
            !pread(fd, file.p, file.size, 0))
            return false;
        const auto *h = at<Elf64_Ehdr>(0);
        if (!h || __builtin_memcmp(h->e_ident, ELFMAG, SELFMAG) ||
            h->e_ident[EI_CLASS] != ELFCLASS64 || h->e_ident[EI_DATA] != ELFDATA2LSB ||
            h->e_machine != EM_X86_64 || h->e_type != ET_DYN || h->e_entry ||
            h->e_phentsize != sizeof(Elf64_Phdr) || h->e_shentsize != sizeof(Elf64_Shdr) ||
            h->e_phnum > 32 || h->e_shnum > 128)
            return false;
        auto ph = at<Elf64_Phdr>(h->e_phoff, h->e_phnum);
        auto sh = at<Elf64_Shdr>(h->e_shoff, h->e_shnum);
        if (!ph || !sh) return false;
        for (unsigned i = 0; i < h->e_phnum; ++i) {
            auto &s = ph[i];
            if (s.p_type == PT_INTERP || s.p_type == PT_TLS ||
                (s.p_type == PT_GNU_STACK && (s.p_flags & PF_X)))
                return false;
            if (s.p_type == PT_GNU_RELRO) relro = &s;
            if (s.p_type != PT_LOAD) continue;
            if (!s.p_memsz || s.p_filesz > s.p_memsz || s.p_vaddr > limit ||
                s.p_memsz > limit - s.p_vaddr || s.p_vaddr < extent ||
                !at<Byte>(s.p_offset, s.p_filesz))
                return false;
            extent = (s.p_vaddr + s.p_memsz + page - 1) & ~(page - 1);
            if (s.p_flags == (PF_R | PF_X)) {
                if (code || s.p_vaddr % page || s.p_offset % page || s.p_filesz != s.p_memsz)
                    return false;
                code = &s;
            } else if (s.p_flags == (PF_R | PF_W)) {
                if (data) return false;
                data = &s;
            } else if (s.p_flags != PF_R)
                return false;
        }
        if (!code || !data || !relro || relro->p_vaddr != data->p_vaddr ||
            relro->p_memsz > extent - data->p_vaddr || (relro->p_vaddr + relro->p_memsz) % page ||
            !relro->p_memsz)
            return false;
        for (unsigned i = 0; i < h->e_shnum; ++i) {
            auto &s = sh[i];
            switch (s.sh_type) {
            case SHT_DYNSYM: {
                if (symbols || s.sh_link >= h->e_shnum || s.sh_entsize != sizeof(Elf64_Sym) ||
                    s.sh_size % sizeof(Elf64_Sym))
                    return false;
                count = s.sh_size / sizeof(Elf64_Sym);
                symbols = at<Elf64_Sym>(s.sh_offset, count);
                auto &names = sh[s.sh_link];
                auto p = at<char>(names.sh_offset, names.sh_size);
                if (!symbols || !p || names.sh_type != SHT_STRTAB) return false;
                strings = View(p, names.sh_size);
                break;
            }
            case SHT_DYNAMIC: {
                auto n = s.sh_size / sizeof(Elf64_Dyn);
                auto d = at<Elf64_Dyn>(s.sh_offset, n);
                if (!d || s.sh_size % sizeof(Elf64_Dyn)) return false;
                for (size_t j = 0; j < n; ++j) switch (d[j].d_tag) {
                    case DT_NEEDED:
                    case DT_INIT:
                    case DT_FINI:
                    case DT_INIT_ARRAY:
                    case DT_FINI_ARRAY:
                    case DT_TEXTREL:
                    case DT_JMPREL:
                    case DT_RELR:
                        return false;
                    }
                break;
            }
            case SHT_RELA:
                if (relocations || s.sh_entsize != sizeof(Elf64_Rela) ||
                    s.sh_size % sizeof(Elf64_Rela))
                    return false;
                relocations = &s;
                break;
            case SHT_REL:
            case SHT_INIT_ARRAY:
            case SHT_FINI_ARRAY:
            case SHT_PREINIT_ARRAY:
                return false;
            }
        }
        if (!symbols || !relocations || count > 8) return false;
        for (size_t i = 1; i < count; ++i) {
            auto &sym = symbols[i];
            auto id = name(sym);
            if (sym.st_shndx == SHN_UNDEF) {
                if (filesystem || clock || ELF64_ST_BIND(sym.st_info) != STB_WEAK ||
                    (id != "getenv" && id != "nl_langinfo"))
                    return false;
                continue;
            }
            if (sym.st_shndx == SHN_ABS && id == "CLOCK_RESOURCE_1") continue;
            if (ELF64_ST_TYPE(sym.st_info) != STT_FUNC || sym.st_value < code->p_vaddr ||
                sym.st_value >= code->p_vaddr + code->p_filesz ||
                sym.st_size > code->p_vaddr + code->p_filesz - sym.st_value)
                return false;
            if (filesystem) {
                if (id != IFS_FS_COMMON_EXPORT_V2 || provider) return false;
                provider = sym.st_value;
            } else if (id == INFILTRATR_TEMPORAL_RESOURCE_METADATA_SYMBOL && !metadata)
                metadata = sym.st_value;
            else if (id == (clock ? INFILTRATR_TEMPORAL_CLOCK_PROVIDER_SYMBOL
                                  : INFILTRATR_TEMPORAL_CALENDAR_PROVIDER_SYMBOL) &&
                     !provider)
                provider = sym.st_value;
            else
                return false;
        }
        return (filesystem || metadata) && provider;
    }
    bool attach(int fd, Map &image) const {
        if (!image.get(extent)) return false;
        auto h = at<Elf64_Ehdr>(0);
        auto ph = at<Elf64_Phdr>(h->e_phoff, h->e_phnum);
        // Only non-executable, private data needs relocation. Executable
        // pages come directly from the same held, read-only system file.
        for (unsigned i = 0; i < h->e_phnum; ++i) {
            auto &s = ph[i];
            if (s.p_type == PT_LOAD && &s != code)
                __builtin_memcpy(image.p + s.p_vaddr, file.p + s.p_offset, s.p_filesz);
        }
        auto n = relocations->sh_size / sizeof(Elf64_Rela);
        auto rel = at<Elf64_Rela>(relocations->sh_offset, n);
        if (!rel) return false;
        for (size_t i = 0; i < n; ++i) {
            auto &item = rel[i];
            auto offset = item.r_offset;
            if (offset % sizeof(U64) || offset < data->p_vaddr || data->p_memsz < sizeof(U64) ||
                offset > data->p_vaddr + data->p_memsz - sizeof(U64))
                return false;
            auto index = ELF64_R_SYM(item.r_info);
            U64 value{};
            if (ELF64_R_TYPE(item.r_info) == R_X86_64_RELATIVE && !index &&
                U64(item.r_addend) < extent) {
                value = U64(image.p + item.r_addend);
            } else if (ELF64_R_TYPE(item.r_info) == R_X86_64_GLOB_DAT && index && index < count &&
                       symbols[index].st_shndx == SHN_UNDEF && !item.r_addend) {
                if (name(symbols[index]) == "getenv") value = U64(&locale_environment);
            } else
                return false;
            __builtin_memcpy(image.p + offset, &value, sizeof(value));
        }
        if (sys(__NR_mprotect, image.p, extent, 1)) return false;
        auto writable = (relro->p_vaddr + relro->p_memsz) & ~(page - 1);
        auto end = data->p_vaddr + data->p_memsz;
        if (writable < end && sys(__NR_mprotect, image.p + writable, end - writable, 3))
            return false;
        auto text = image.p + code->p_vaddr;
        return sys(__NR_mmap, text, code->p_filesz, 5, 0x12, fd, code->p_offset) == long(text);
    }
};
bool select(Presentation &v, bool clock) {
    View wanted = clock ? v.policy.clock_mode : v.policy.calendar;
    Map &image = clock ? v.clock_resource : v.calendar_resource;
    image.release();
    if (wanted.empty() || (clock && wanted == "standard")) return false;
    Directory dir(resource_directory(clock));
    View name;
    unsigned scanned = 0;
    while (dir.fd && scanned < 128 && dir.next(name)) {
        if (!name.ends_with(".so") || !leaf(name)) continue;
        ++scanned;
        Fd fd = openat(dir.fd.n, name.data());
        Resource r;
        if (!r.headers(fd.n, clock) || !r.attach(fd.n, image)) continue;
        auto meta =
            reinterpret_cast<InfiltratrTemporalResourceMetadataEntry>(image.p + r.metadata)();
        if (!temporal_module_metadata_valid(meta, clock ? INFILTRATR_TEMPORAL_RESOURCE_CLOCK
                                                        : INFILTRATR_TEMPORAL_RESOURCE_CALENDAR) ||
            wanted != meta->id)
            continue;
        if (clock) {
            auto api =
                reinterpret_cast<InfiltratrTemporalClockProviderEntry>(image.p + r.provider)();
            if (!temporal_clock_provider_valid(meta, api)) continue;
            v.clock = api;
            v.needs_location = meta->requires_latitude || meta->requires_longitude;
        } else {
            auto api =
                reinterpret_cast<InfiltratrTemporalCalendarProviderEntry>(image.p + r.provider)();
            if (!temporal_calendar_provider_valid(meta, api)) continue;
            v.calendar = api;
        }
        return true;
    }
    image.release();
    return false;
}
} // namespace
void *bind_formatter(int fd, Map &image) {
    Resource resource;
    if (!resource.headers(fd, false, true) || !resource.attach(fd, image)) return nullptr;
    return image.p + resource.provider;
}
void Presentation::select_resources() {
    clock = nullptr;
    calendar = nullptr;
    needs_location = false;
    bool has_clock = select(*this, true);
    bool has_calendar = select(*this, false);
    View mode = policy.clock_mode;
    fallback =
        (!has_clock && mode != "standard" && mode != "standard-12" && mode != "standard-24") ||
        (!has_calendar && View(policy.calendar) != "gregorian") ||
        (needs_location && !policy.location_configured);
}
} // namespace files
