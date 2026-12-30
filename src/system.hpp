// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "base.hpp"
#include <infiltratr/posix_io.h>
#include <infiltratr/posix.h>
#include <asm/unistd.h>
#include <linux/fcntl.h>
#include <asm/stat.h>
#include <asm/errno.h>

// Older amd64 UAPI header sets predate this Linux 6.5 call.
#ifndef __NR_fchmodat2
#define __NR_fchmodat2 452
#endif

namespace files::os {
// The only ABI boundary for the hosted Linux amd64 build.
inline long call(long number, long a = 0, long b = 0, long c = 0, long d = 0, long e = 0,
                 long f = 0) {
    register long fourth asm("r10") = d;
    register long fifth asm("r8") = e;
    register long sixth asm("r9") = f;
    asm volatile("syscall"
                 : "+a"(number)
                 : "D"(a), "S"(b), "d"(c), "r"(fourth), "r"(fifth), "r"(sixth)
                 : "rcx", "r11", "memory", "cc");
    return number;
}
template <class... Args> inline long sys(long n, Args... args) { return call(n, long(args)...); }
[[noreturn]] inline void quit(int code) {
    sys(__NR_exit_group, code);
    __builtin_unreachable();
}
extern char **environment;
bool reap_readers();
void retire_reader(long pid);
inline View env(View key) {
    for (auto p = environment; p && *p; ++p) {
        View s(*p);
        if (s.starts_with(key) && s.size() > key.size() && s[key.size()] == '=')
            return part(s, key.size() + 1);
    }
    return {};
}
struct Time {
    long sec, nano;
};
inline U64 now(int clock = 1) {
    Time t{};
    sys(__NR_clock_gettime, clock, &t);
    return U64(t.sec) * 1000 + U64(t.nano) / 1000000;
}
inline bool write(int fd, const void *data, size_t bytes) {
    return infiltratr_write_full(fd, data, bytes) == 0;
}
inline long read(int fd, void *p, size_t n) {
    long r;
    do {
        r = sys(__NR_read, fd, p, n);
    } while (r == -EINTR);
    return r;
}
inline bool exact(int fd, void *data, size_t bytes) {
    return infiltratr_read_full(fd, data, bytes) == 0;
}
inline bool print(View s, int fd = 1) { return write(fd, s.data(), s.size()); }
inline bool pread(int fd, void *data, size_t bytes, U64 at) {
    return infiltratr_pread_full(fd, data, bytes, at) == 0;
}
struct Fd {
    int n = -1;
    Fd() = default;
    explicit Fd(long value) : n(int(value)) {}
    Fd(const Fd &) = delete;
    Fd(Fd &&x) noexcept : n(x.release()) {}
    Fd &operator=(Fd &&other) noexcept {
        reset(other.release());
        return *this;
    }
    void reset(int value = -1) {
        if (n >= 0) sys(__NR_close, n);
        n = value;
    }
    int release() {
        int saved = n;
        n = -1;
        return saved;
    }
    ~Fd() { reset(); }
    explicit operator bool() const { return n >= 0; }
    bool sync() const {
        long rc;
        do {
            rc = sys(__NR_fsync, n);
        } while (rc == -EINTR);
        return rc == 0;
    }
};
inline Fd openat(int dir, const char *name, int flags = O_RDONLY, unsigned mode = 0600) {
    return Fd(sys(__NR_openat, dir, name, flags | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, mode));
}
inline Fd open(View path, int flags = O_RDONLY, unsigned mode = 0600) {
    Path p(path);
    return openat(AT_FDCWD, p.c(), flags, mode);
}
inline Fd directory(View p) { return open(p, O_RDONLY | O_DIRECTORY); }
using Info = struct stat;
constexpr unsigned type(const Info &s) { return s.st_mode & 0170000; }
constexpr bool folder(const Info &s) { return type(s) == 0040000; }
constexpr bool regular(const Info &s) { return type(s) == 0100000; }
constexpr bool link(const Info &s) { return type(s) == 0120000; }
inline bool same(const Info &a, const Info &b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}
inline bool stable(const Info &a, const Info &b) {
    return same(a, b) && a.st_mode == b.st_mode && a.st_size == b.st_size &&
           a.st_mtime == b.st_mtime && a.st_mtime_nsec == b.st_mtime_nsec;
}
inline long info(int dir, const char *name, Info &out) {
    return sys(__NR_newfstatat, dir, name, &out, AT_SYMLINK_NOFOLLOW);
}
inline long stat(View path, Info &out) { return info(AT_FDCWD, Path(path).c(), out); }
inline bool inspect(int fd, Info &out) { return sys(__NR_fstat, fd, &out) == 0; }
inline bool owned(const Info &s) { return s.st_uid == unsigned(sys(__NR_geteuid)); }
inline bool private_dir(View path) {
    Path p(path);
    if (!p.good || !path.starts_with('/') || path == "/") return false;
    for (size_t i = 1; i <= p.used; ++i)
        if (p.data[i] == '/' || !p.data[i]) {
            char save = p.data[i];
            p.data[i] = 0;
            long rc = sys(__NR_mkdirat, AT_FDCWD, p.c(), 0700);
            p.data[i] = save;
            if (rc && rc != -EEXIST) return false;
            if (!rc) {
                // Persist each new directory entry, including ancestors of a
                // first-use journal. Flushing its contents alone is insufficient.
                auto container = directory(parent(View(p.data, i)));
                if (!container || !container.sync()) return false;
            }
        }
    Info s{};
    return !stat(path, s) && folder(s) && owned(s) && !(s.st_mode & 0077);
}
inline Path platform_path(bool (*get)(char *, size_t)) {
    Path p;
    if (!get(p.data, sizeof p.data) || p.data[0] != '/') return {};
    p.used = View(p.data).size();
    return p;
}
inline Path home() { return platform_path(infiltratr_posix_home_directory); }
inline Path config_home() { return platform_path(infiltratr_xdg_config_home); }
inline Path data_home() { return platform_path(infiltratr_xdg_data_home); }
inline Path state() {
    View v = env("XDG_STATE_HOME");
    if (v.starts_with('/')) return join(v, "files");
    return join(join(join(home(), ".local"), "state"), "files");
}
struct Directory {
    Fd fd;
    alignas(8) Byte bytes[8192];
    long length{}, cursor{};
    long error{};
    Byte kind{}; // Linux getdents64 d_type, zero if unknown
    explicit Directory(Fd root) : fd(static_cast<Fd &&>(root)) {
        if (!fd) error = fd.n;
    }
    bool next(View &name) {
        while (!error) {
            if (cursor == length) {
                do {
                    length = sys(__NR_getdents64, fd.n, bytes, sizeof bytes);
                } while (length == -EINTR);
                if (length <= 0) {
                    error = length;
                    return false;
                }
                cursor = 0;
            }
            auto p = bytes + cursor;
            long n = p[16] | (p[17] << 8);
            if (n < 20 || n > length - cursor) {
                error = -EIO;
                return false;
            }
            cursor += n;
            kind = p[18];
            auto text = reinterpret_cast<const char *>(p + 19);
            long count = 0;
            while (count < n - 19 && text[count]) ++count;
            if (count == n - 19) {
                error = -EIO;
                return false;
            }
            name = View(text, size_t(count));
            if (name != "." && name != "..") return true;
        }
        return false;
    }
};
struct Poll {
    int fd;
    short events, ready;
};
inline long wait(Poll *list, size_t count, int ms) { return sys(__NR_poll, list, count, ms); }
struct Map {
    Byte *p{};
    size_t size{};
    Map() = default;
    Map(const Map &) = delete;
    explicit Map(size_t n) { get(n); }
    bool get(size_t n) {
        release();
        long a = sys(__NR_mmap, 0, n, 3, 0x22, -1, 0);
        if (a < 0) return false;
        p = reinterpret_cast<Byte *>(a);
        size = n;
        return true;
    }
    void release() {
        if (p) sys(__NR_munmap, p, size);
        p = nullptr;
        size = 0;
    }
    ~Map() { release(); }
};
inline U64 random() {
    U64 value{};
    return sys(__NR_getrandom, &value, sizeof value, 0) == sizeof value ? value : 0;
}
inline Path cwd() {
    Path path;
    if (sys(__NR_getcwd, path.data, sizeof(path.data)) > 0)
        path.used = View(path.data).size();
    else
        path.assign("/");
    return path;
}
} // namespace files::os
