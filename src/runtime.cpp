// SPDX-License-Identifier: GPL-3.0-or-later
#include "system.hpp"
// The kernel supplies argc, argv and envp on the initial amd64 stack.
// There is no dynamic loader, constructor array or C runtime startup.
char **files::os::environment;
extern "C" {
[[gnu::used, gnu::externally_visible]] uintptr_t __stack_chk_guard;
[[gnu::used, gnu::externally_visible, noreturn]] void __stack_chk_fail() {
    files::os::quit(127);
}
[[gnu::used, gnu::externally_visible]] void *memcpy(void *dest, const void *src, size_t n) noexcept {
    auto a = static_cast<unsigned char *>(dest);
    auto b = static_cast<const unsigned char *>(src);
    for (size_t i = 0; i < n; ++i)
        a[i] = b[i];
    return dest;
}
[[gnu::used, gnu::externally_visible]] void *memmove(void *dest, const void *src, size_t n) noexcept {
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
    while (n--)
        *a++ = static_cast<unsigned char>(value);
    return dest;
}
[[gnu::used, gnu::externally_visible]] int memcmp(const void *a, const void *b, size_t n) noexcept {
    auto x = static_cast<const unsigned char *>(a);
    auto y = static_cast<const unsigned char *>(b);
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
    while (s[n])
        ++n;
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
    while (*aux)
        ++aux;
    auto words = reinterpret_cast<uintptr_t *>(aux + 1);
    for (; words[0]; words += 2)
        if (words[0] == 25)
            memcpy(&__stack_chk_guard, reinterpret_cast<void *>(words[1]), sizeof(__stack_chk_guard));
    if (!__stack_chk_guard) files::os::quit(126);
    files::os::quit(run(argc, argv));
}
asm(".global _start\n.type _start,@function\n_start:\n"
    "xor %ebp,%ebp\nmov %rsp,%rdi\nand $-16,%rsp\ncall enter\nud2\n");
