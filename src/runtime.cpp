// SPDX-License-Identifier: GPL-3.0-or-later
#include "system.hpp"
// The kernel supplies argc, argv and envp on the initial amd64 stack.
// There is no dynamic loader, constructor array or C runtime startup.
char **files::os::environment;
extern "C" {
[[gnu::used, gnu::externally_visible]] uintptr_t __stack_chk_guard;
[[gnu::used, gnu::externally_visible, noreturn]] void __stack_chk_fail() { files::os::quit(127); }
[[gnu::used, gnu::externally_visible]] void *memcpy(void *dest, const void *src,
                                                    size_t n) noexcept {
    auto a = static_cast<unsigned char *>(dest);
    auto b = static_cast<const unsigned char *>(src);
    for (size_t i = 0; i < n; ++i) a[i] = b[i];
    return dest;
}
[[gnu::used, gnu::externally_visible]] void *memmove(void *dest, const void *src,
                                                     size_t n) noexcept {
    if (uintptr_t(dest) <= uintptr_t(src)) return memcpy(dest, src, n);
    auto a = static_cast<unsigned char *>(dest);
    auto b = static_cast<const unsigned char *>(src);
    while (n) {
        --n;
        a[n] = b[n];
    }
    return dest;
}
[[gnu::used, gnu::externally_visible]] void *memset(void *dest, int value, size_t n) noexcept {
    auto a = static_cast<unsigned char *>(dest);
    while (n--) *a++ = static_cast<unsigned char>(value);
    return dest;
}
// Optimised Common code may retain the compiler's checked copy when the
// destination size is known only at run time.
[[gnu::used, gnu::externally_visible]] void *__memcpy_chk(void *dest, const void *src, size_t n,
                                                          size_t capacity) noexcept {
    if (n > capacity) __stack_chk_fail();
    return memcpy(dest, src, n);
}
[[gnu::used, gnu::externally_visible]] int memcmp(const void *a, const void *b, size_t n) noexcept {
    auto x = static_cast<const unsigned char *>(a);
    auto y = static_cast<const unsigned char *>(b);
    // Compare complete words only. Byte order matters at the first unequal
    // word, so let the byte loop below resolve it in address order.
    using Word [[gnu::may_alias, gnu::aligned(1)]] = std::uint64_t;
    while (n >= 32) {
        auto u = reinterpret_cast<const Word *>(x);
        auto v = reinterpret_cast<const Word *>(y);
        if (((u[0] ^ v[0]) | (u[1] ^ v[1]) | (u[2] ^ v[2]) | (u[3] ^ v[3])) != 0) break;
        x += 32;
        y += 32;
        n -= 32;
    }
    for (size_t i = 0; i < n; ++i)
        if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}
[[gnu::used, gnu::externally_visible]] int strcmp(const char *x, const char *y) noexcept {
    while (*x && *x == *y) {
        ++x;
        ++y;
    }
    return static_cast<unsigned char>(*x) - static_cast<unsigned char>(*y);
}
[[gnu::used, gnu::externally_visible]] char *strchr(const char *x, int value) noexcept {
    do {
        if (*x == char(value)) return const_cast<char *>(x);
    } while (*x++);
    return nullptr;
}
[[gnu::used, gnu::externally_visible]] size_t strlen(const char *s) noexcept {
    size_t n = 0;
    while (s[n]) ++n;
    return n;
}
[[gnu::used, gnu::externally_visible]] void *memchr(const void *p, int value, size_t n) noexcept {
    auto x = static_cast<const unsigned char *>(p);
    for (size_t i = 0; i < n; ++i)
        if (x[i] == static_cast<unsigned char>(value)) return const_cast<unsigned char *>(x + i);
    return nullptr;
}
}
int run(int, char **);
extern "C" [[gnu::used, gnu::externally_visible, gnu::no_stack_protector, noreturn]] void
enter(long *stack) {
    int argc = int(stack[0]);
    auto argv = reinterpret_cast<char **>(stack + 1);
    files::os::environment = argv + argc + 1;
    auto aux = files::os::environment;
    while (*aux) ++aux;
    auto words = reinterpret_cast<uintptr_t *>(aux + 1);
    for (; words[0]; words += 2)
        if (words[0] == 25)
            memcpy(&__stack_chk_guard, reinterpret_cast<void *>(words[1]),
                   sizeof(__stack_chk_guard));
    if (!__stack_chk_guard) files::os::quit(126);
    // The optional first-party time resources use the Linux amd64 TLS
    // stack-guard ABI. Files itself uses the global guard above. There is
    // one thread per process, and fork inherits this private guard.
    alignas(16) static uintptr_t thread[8];
    thread[0] = uintptr_t(thread);
    thread[5] = __stack_chk_guard;
    if (files::os::sys(__NR_arch_prctl, 0x1002, thread)) files::os::quit(126);
    files::os::quit(run(argc, argv));
}
asm(".global _start\n.type _start,@function\n_start:\n"
    "xor %ebp,%ebp\nmov %rsp,%rdi\nand $-16,%rsp\ncall enter\nud2\n");

// Common's POSIX adapters run in a single-threaded process. The libc-facing
// subset below translates Linux results only at that boundary.
namespace {
int file_errno;
long posix_result(long n) {
    if (n >= 0) return n;
    file_errno = int(-n);
    return -1;
}
} // namespace
#include <pwd.h>
#include <unistd.h>
extern "C" {
[[gnu::used]] int *__errno_location() noexcept { return &file_errno; }
[[gnu::used]] int strncmp(const char *a, const char *b, size_t n) noexcept {
    for (size_t i = 0; i < n; ++i) {
        int d = int((unsigned char)a[i]) - int((unsigned char)b[i]);
        if (d || !a[i]) return d;
    }
    return 0;
}
[[gnu::used]] char *strrchr(const char *p, int ch) noexcept {
    const char *last = nullptr;
    do {
        if (*p == char(ch)) last = p;
    } while (*p++);
    return const_cast<char *>(last);
}
[[gnu::used]] long write(int f, const void *b, size_t n) {
    return posix_result(files::os::sys(__NR_write, f, b, n));
}
[[gnu::used]] long read(int f, void *b, size_t n) {
    return posix_result(files::os::sys(__NR_read, f, b, n));
}
[[gnu::used]] long pread(int f, void *b, size_t n, long off) {
    return posix_result(files::os::sys(__NR_pread64, f, b, n, off));
}
[[gnu::used]] long pwrite(int f, const void *b, size_t n, long off) {
    return posix_result(files::os::sys(__NR_pwrite64, f, b, n, off));
}
[[gnu::used]] int fsync(int f) { return int(posix_result(files::os::sys(__NR_fsync, f))); }
[[gnu::used]] int close(int f) { return int(posix_result(files::os::sys(__NR_close, f))); }
[[gnu::used]] int fstat(int f, struct stat *st) {
    return int(posix_result(files::os::sys(__NR_fstat, f, st)));
}
[[gnu::used]] int open(const char *p, int flags, ...) {
    unsigned mode = 0;
    if (flags & O_CREAT) {
        __builtin_va_list v;
        __builtin_va_start(v, flags);
        mode = __builtin_va_arg(v, unsigned);
        __builtin_va_end(v);
    }
    return int(posix_result(files::os::sys(__NR_openat, AT_FDCWD, p, flags, mode)));
}
[[gnu::used]] int unlinkat(int f, const char *p, int flags) {
    return int(posix_result(files::os::sys(__NR_unlinkat, f, p, flags)));
}
[[gnu::used]] char *getenv(const char *p) noexcept {
    auto s = files::os::env(p);
    return s.empty() ? nullptr : const_cast<char *>(s.data());
}
[[gnu::used]] void *malloc(size_t n) noexcept {
    if (n > size_t(-1) - 16) {
        file_errno = ENOMEM;
        return nullptr;
    }
    long address = posix_result(files::os::sys(__NR_mmap, 0, n + 16, 3, 0x22, -1, 0));
    if (address < 0) return nullptr;
    auto p = reinterpret_cast<size_t *>(address);
    p[0] = n;
    return p + 2;
}
[[gnu::used]] void free(void *p) noexcept {
    if (p) {
        auto a = static_cast<size_t *>(p) - 2;
        files::os::sys(__NR_munmap, a, *a + 16);
    }
}
[[gnu::used]] void *realloc(void *p, size_t n) noexcept {
    void *q = malloc(n);
    if (p && q) {
        memcpy(q, p, files::min(n, static_cast<size_t *>(p)[-2]));
        free(p);
    }
    return q;
}
[[gnu::used]] char *strdup(const char *s) noexcept {
    size_t n = strlen(s) + 1;
    auto p = static_cast<char *>(malloc(n));
    if (p) memcpy(p, s, n);
    return p;
}
[[gnu::used]] unsigned getuid() noexcept { return unsigned(files::os::sys(__NR_getuid)); }
[[gnu::used]] long sysconf(int key) noexcept {
    if (key == _SC_GETPW_R_SIZE_MAX) return 16384;
    file_errno = EINVAL;
    return -1;
}
[[gnu::used]] int getpwuid_r(unsigned uid, struct passwd *record, char *buf, size_t cap,
                             struct passwd **res) {
    using namespace files;
    *res = nullptr;
    auto fd = os::open("/etc/passwd");
    if (!fd) return -fd.n;
    size_t n = 0;
    while (n < cap) {
        long got = os::read(fd.n, buf + n, cap - n);
        if (got < 0) return int(-got);
        if (!got) break;
        n += size_t(got);
    }
    if (n == cap) return cap >= 1048576 ? EOVERFLOW : ERANGE;
    View input(buf, n);
    while (!input.empty()) {
        auto line = field(input, '\n');
        field(line, ':');
        field(line, ':');
        U64 id;
        if (!parse(field(line, ':'), id) || id != uid) continue;
        field(line, ':');
        field(line, ':');
        auto home = field(line, ':');
        if (!home.starts_with('/')) return EINVAL;
        *record = {};
        record->pw_uid = uid;
        record->pw_dir = const_cast<char *>(home.data());
        record->pw_dir[home.size()] = 0;
        *res = record;
        break;
    }
    return 0;
}
}

// Common's POSIX atomic writer uses one unbuffered output stream. These
// adapters implement the required subset inside the static executable.
namespace {
struct OutputStream {
    int fd;
    bool failed;
};
} // namespace
extern "C" {
[[gnu::used]] int fstatat(int fd, const char *name, struct stat *st, int flags) noexcept {
    return int(posix_result(files::os::sys(__NR_newfstatat, fd, name, st, flags)));
}
[[gnu::used]] int fchmod(int fd, unsigned mode) noexcept {
    return int(posix_result(files::os::sys(__NR_fchmod, fd, mode)));
}
[[gnu::used]] int renameat(int from, const char *src, int to, const char *dest) noexcept {
    return int(posix_result(files::os::sys(__NR_renameat, from, src, to, dest)));
}
[[gnu::used]] int mkostemp(char *pattern, int flags) {
    size_t n = strlen(pattern);
    if (n < 6 || files::View(pattern + n - 6) != "XXXXXX" || (flags & ~O_CLOEXEC)) {
        file_errno = EINVAL;
        return -1;
    }
    for (unsigned i = 0; i < 64; ++i) {
        auto entropy = files::os::random();
        if (!entropy) {
            file_errno = EIO;
            return -1;
        }
        constexpr char alphabet[] =
            "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
        for (unsigned j = 0; j < 6; ++j) {
            pattern[n - 6 + j] = alphabet[entropy % 62];
            entropy /= 62;
        }
        auto fd = files::os::sys(__NR_openat, AT_FDCWD, pattern,
                                 O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | flags, 0600);
        if (fd != -EEXIST) return int(posix_result(fd));
    }
    file_errno = EEXIST;
    return -1;
}
static int format_fragments(char *out, size_t size, const char *pattern,
                            __builtin_va_list args) noexcept {
    size_t written = 0;
    auto add = [&](char c) {
        if (written + 1 < size) out[written] = c;
        ++written;
    };
    bool ok = true;
    for (; *pattern && ok; ++pattern) {
        if (*pattern != '%') {
            add(*pattern);
            continue;
        }
        if (pattern[1] == '%') {
            ++pattern;
            add('%');
            continue;
        }
        // Common's quantity formatter requests non-negative scaled bytes
        // with zero or one decimal place. Match round-to-nearest, ties to even.
        if (files::View(pattern).starts_with("%.*Lf")) {
            int precision = __builtin_va_arg(args, int);
            long double value = __builtin_va_arg(args, long double);
            if ((precision != 0 && precision != 1) || !(value >= 0 && value <= 1024)) {
                ok = false;
                break;
            }
            auto scaled = precision ? value * 10 : value;
            auto integer = files::U64(scaled);
            auto tail = scaled - integer;
            if (tail > 0.5L || (tail == 0.5L && (integer & 1))) ++integer;
            files::Line digits;
            digits.number(precision ? integer / 10 : integer);
            if (precision) digits.ch('.').number(integer % 10);
            for (char c : digits.view()) add(c);
            pattern += 4;
            continue;
        }
        if (pattern[1] != 's') {
            ok = false;
            break;
        }
        ++pattern;
        auto value = __builtin_va_arg(args, const char *);
        while (*value) add(*value++);
    }
    if (size) out[files::min(written, size - 1)] = 0;
    if (!ok || written > 0x7fffffff) {
        file_errno = ok ? EOVERFLOW : EINVAL;
        return -1;
    }
    return int(written);
}
[[gnu::used]] int snprintf(char *out, size_t size, const char *pattern, ...) noexcept {
    __builtin_va_list args;
    __builtin_va_start(args, pattern);
    auto rc = format_fragments(out, size, pattern, args);
    __builtin_va_end(args);
    return rc;
}
[[gnu::used]] int __snprintf_chk(char *out, size_t size, int, size_t capacity, const char *pattern,
                                 ...) noexcept {
    if (size > capacity) __stack_chk_fail();
    __builtin_va_list args;
    __builtin_va_start(args, pattern);
    auto rc = format_fragments(out, size, pattern, args);
    __builtin_va_end(args);
    return rc;
}
[[gnu::used]] FILE *fdopen(int fd, const char *mode) noexcept {
    if (fd < 0 || files::View(mode) != "wb") {
        file_errno = EINVAL;
        return nullptr;
    }
    auto s = static_cast<OutputStream *>(malloc(sizeof(OutputStream)));
    if (!s) return nullptr;
    *s = {fd, false};
    return reinterpret_cast<FILE *>(s);
}
[[gnu::used]] int fileno(FILE *stream) noexcept {
    return reinterpret_cast<OutputStream *>(stream)->fd;
}
[[gnu::used]] int ferror(FILE *stream) noexcept {
    return reinterpret_cast<OutputStream *>(stream)->failed;
}
[[gnu::used]] int fflush(FILE *stream) { return stream && ferror(stream) ? -1 : 0; }
[[gnu::used]] int fclose(FILE *stream) {
    int rc = close(fileno(stream));
    free(stream);
    return rc;
}
[[gnu::used]] size_t fwrite(const void *data, size_t n, size_t count, FILE *stream) {
    auto s = reinterpret_cast<OutputStream *>(stream);
    if (!n || !count) return 0;
    if (count > size_t(-1) / n) {
        file_errno = EOVERFLOW;
        s->failed = true;
        return 0;
    }
    auto ptr = static_cast<const files::Byte *>(data);
    size_t done = 0;
    while (done < n * count) {
        auto rc = write(s->fd, ptr + done, n * count - done);
        if (rc < 0 && file_errno == EINTR) continue;
        if (rc <= 0) {
            if (!rc) file_errno = EIO;
            s->failed = true;
            break;
        }
        done += size_t(rc);
    }
    return done / n;
}
}
