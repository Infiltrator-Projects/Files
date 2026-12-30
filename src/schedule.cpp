// SPDX-License-Identifier: GPL-3.0-or-later
#include "schedule.hpp"
namespace files {
using namespace os;
bool DeviceSchedule::add(U64 device) {
    unsigned i = 0;
    while (i < used && keys[i] < device)
        ++i;
    if (i < used && keys[i] == device) return true;
    if (used == limit) return false;
    for (unsigned n = used; n > i; --n)
        keys[n] = keys[n - 1];
    keys[i] = device;
    ++used;
    return true;
}
long DeviceSchedule::claim(Channel &job, bool block) {
    if (!used) return 0;
    auto root = join(state(), "schedule");
    if (!private_dir(root)) return -EACCES;
    auto dir = directory(root);
    if (!dir) return dir.n;
    auto owner_pid = sys(__NR_getppid);
    for (unsigned i = 0; i < used; ++i) {
        Name name("volume-");
        name.number(keys[i], 16);
        auto &file = locks[i];
        file = openat(dir.n, name.c(), O_RDWR | O_CREAT);
        Info id{};
        if (!file || !inspect(file.n, id) || !regular(id) || !owned(id) || id.st_nlink != 1 ||
            (id.st_mode & 0077))
            return -EACCES;
        for (;;) {
            if (job.cancelled() || sys(__NR_getppid) != owner_pid) return -ECANCELED;
            auto rc = sys(__NR_flock, file.n, 6);
            if (!rc) break;
            if (rc != -EAGAIN && rc != -EINTR) return rc;
            if (!block) return -EBUSY;
            __atomic_store_n(&job.scheduled, 1, __ATOMIC_RELEASE);
            wait(nullptr, 0, 40);
        }
    }
    __atomic_store_n(&job.scheduled, 0, __ATOMIC_RELEASE);
    return 0;
}
} // namespace files
