// SPDX-License-Identifier: GPL-3.0-or-later
#include "system.hpp"
namespace files::os {
namespace {
// Only retired read-only children enter this list. Never reap a live
// mutation or a subprocess owned by another part of the application.
long waiting[64]{};
} // namespace
bool reap_readers() {
    bool free = false;
    for (auto &pid : waiting) {
        if (pid) {
            auto r = sys(__NR_wait4, pid, 0, 1, 0);
            if (r == pid || r == -ECHILD) pid = 0;
        }
        free |= !pid;
    }
    return free;
}
void retire_reader(long pid) {
    if (pid <= 0) return;
    sys(__NR_kill, pid, 9);
    auto r = sys(__NR_wait4, pid, 0, 1, 0);
    if (r == pid || r == -ECHILD) return;
    reap_readers();
    for (auto &slot : waiting)
        if (!slot) {
            slot = pid;
            return;
        }
}
} // namespace files::os
