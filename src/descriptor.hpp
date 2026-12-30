// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files::os {
// Linux x86-64 sendmsg/recvmsg ABI. Accept a single SCM_RIGHTS descriptor
// only. Every received descriptor must have an owner even on malformed input.
struct Vector {
    void *base;
    size_t bytes;
};
struct Ancillary {
    size_t length;
    int level, type;
    int fds[2];
};
struct SocketMessage {
    void *name;
    unsigned length;
    Vector *vector;
    size_t count;
    Ancillary *control;
    size_t bytes;
    int flags;
};
static_assert(sizeof(SocketMessage) == 56 && sizeof(Ancillary) == 24);
inline long exchange_fd(int socket, void *buffer, size_t size, Fd &fd, bool sending) {
    Vector v{buffer, size};
    Ancillary control{20, 1, 1, {fd.n, -1}};
    SocketMessage message{nullptr, 0, &v, 1, &control, sizeof control, 0};
    if (sending) return sys(__NR_sendmsg, socket, &message, 0x4000);
    long rc = sys(__NR_recvmsg, socket, &message, 0x40000000);
    if (rc <= 0) return rc;
    if (message.bytes >= 20 && control.level == 1 && control.type == 1) {
        Fd first(control.fds[0]);
        if (control.length >= 24) {
            Fd second(control.fds[1]);
            return -EBADMSG;
        }
        if (fd || control.length != 20 || (message.flags & 8)) return -EBADMSG;
        fd.reset(first.release());
    } else if (message.bytes || (message.flags & 8))
        return -EBADMSG;
    return rc;
}
} // namespace files::os
