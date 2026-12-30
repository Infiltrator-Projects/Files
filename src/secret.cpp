// SPDX-License-Identifier: GPL-3.0-or-later
#include "secret.hpp"
#include <asm/termbits.h>
#include <asm/ioctls.h>
namespace files {
using namespace os;
bool Secret::relock() {
    return pages.p && !sys(__NR_mlock, pages.p, pages.size) &&
           !sys(__NR_madvise, pages.p, pages.size, 16); // MADV_DONTDUMP
}
bool Secret::create() {
    clear();
    if (pages.get(4096) && relock() && !sys(__NR_madvise, pages.p, pages.size, 10))
        return true; // MADV_DONTFORK
    clear();
    return false;
}
bool Secret::pass_to_worker() {
    return !used ||
           !sys(__NR_madvise, pages.p, pages.size, 11); // MADV_DOFORK only for the extract worker
}
bool Secret::append(U32 scalar) {
    size_t n = 0;
    if (!pages.p || scalar < 32 || scalar == 127 ||
        !infiltratr_utf8_encode_codepoint(scalar, reinterpret_cast<char *>(pages.p) + used,
                                          1024 - used, &n))
        return false;
    used += unsigned(n);
    return true;
}
void Secret::back() {
    while (used) {
        auto c = pages.p[--used];
        pages.p[used] = 0;
        if ((c & 192) != 128) break;
    }
}
void Secret::clear() {
    if (pages.p)
        for (size_t i = 0; i < pages.size; ++i)
            static_cast<volatile Byte *>(pages.p)[i] = 0;
    pages.release();
    used = 0;
}
bool Secret::prompt() {
    auto tty = os::open("/dev/tty", O_RDWR);
    termios saved{};
    if (!tty || sys(__NR_ioctl, tty.n, TCGETS, &saved) || !create()) return false;
    termios hidden = saved;
    hidden.c_lflag &= ~(ECHO | ECHONL | ISIG | ICANON | IEXTEN);
    hidden.c_cc[VMIN] = 1;
    hidden.c_cc[VTIME] = 0;
    U64 blocked = ~U64(0), prior{};
    if (sys(__NR_rt_sigprocmask, 0, &blocked, &prior, sizeof prior)) return false;
    bool changed = !sys(__NR_ioctl, tty.n, TCSETSF, &hidden);
    bool ok = false;
    if (changed && print("Archive password (hidden, Esc cancels) ", tty.n)) {
        for (;;) {
            Poll item{tty.n, 1, 0};
            if (wait(&item, 1, 120000) <= 0) break;
            Byte &c = pages.p[used];
            if (read(tty.n, &c, 1) != 1) break;
            if (c == '\n' || c == '\r') {
                ok = used > 0;
                break;
            }
            if (c == 127 || c == 8) {
                back();
                continue;
            }
            if (c < 32 || used >= 1024) break;
            ++used;
        }
        print("\n", tty.n);
    }
    if (changed && sys(__NR_ioctl, tty.n, TCSETSF, &saved)) ok = false;
    sys(__NR_rt_sigprocmask, 2, &prior, nullptr, sizeof prior);
    if (!ok) clear();
    return ok;
}
} // namespace files
