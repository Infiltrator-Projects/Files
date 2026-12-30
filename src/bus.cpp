// SPDX-License-Identifier: GPL-3.0-or-later
#include "bus.hpp"
#include "descriptor.hpp"
namespace files::desktop_bus {
using namespace os;
void Message::raw(const void *p, size_t n) {
    if (!good || n > sizeof data - used) {
        good = false;
        return;
    }
    if (n) __builtin_memcpy(data + used, p, n);
    used += n;
}
void Message::align(unsigned n) {
    while (good && used % n) byte(0);
}
void Message::set(size_t at, U32 v) {
    if (at > used || used - at < 4)
        good = false;
    else
        __builtin_memcpy(data + at, &v, 4);
}
void Message::str(View v) {
    if (v.size() > sizeof data || v.find('\0') != View::npos || !valid_utf8(v)) {
        good = false;
        return;
    }
    word(U32(v.size()));
    raw(v.data(), v.size());
    byte(0);
}
void Message::sig(View v) {
    if (v.size() > 255) {
        good = false;
        return;
    }
    byte(Byte(v.size()));
    raw(v.data(), v.size());
    byte(0);
}
View Reader::str(bool sig) {
    auto n = sig ? U32(take<Byte>()) : take<U32>();
    if (!good || n >= size - pos || data[pos + n]) {
        good = false;
        return {};
    }
    View result(reinterpret_cast<const char *>(data + pos), n);
    pos += n + 1;
    if (result.find('\0') != View::npos || !valid_utf8(result)) good = false;
    return good ? result : View{};
}
long error_code(View name) {
    auto last = part(name, name.rfind('.') + 1);
    if (last == "DeviceBusy" || last == "Busy") return -EBUSY;
    if (last == "Cancelled" || last == "NotAuthorizedDismissed" || last == "Canceled")
        return -ECANCELED;
    if (last == "AuthFailed" || last == "AuthenticationFailed" || last == "LoginFailed" ||
        last == "AuthenticationRequired")
        return -EKEYREJECTED;
    if (last == "AccessDenied" || last.starts_with("NotAuthorized") || last == "NotAllowed")
        return -EACCES;
    if (last == "TimedOut" || last == "Timeout" || last == "NoReply") return -ETIMEDOUT;
    if (last == "Disconnected" || last == "ConnectionFailed" || last == "HostUnreachable" ||
        last == "NetworkUnreachable")
        return -ENETUNREACH;
    if (last == "NotMounted") return -ENODEV;
    if (last == "AlreadyMounted") return -EALREADY;
    if (last == "UnknownObject") return -ENXIO;
    if (last == "ServiceUnknown" || last == "UnknownInterface" || last == "UnknownMethod" ||
        last == "NotSupported")
        return -EOPNOTSUPP;
    return -EIO;
}
long Bus::transfer(void *p, size_t n, bool send) {
    auto bytes = static_cast<Byte *>(p);
    while (n) {
        auto tick = now();
        if (tick >= deadline) return -ETIMEDOUT;
        Poll item{fd.n, short(send ? 4 : 1), 0};
        long rc = wait(&item, 1, int(deadline - tick));
        if (rc == -EINTR) continue;
        if (rc <= 0) return rc ? rc : -ETIMEDOUT;
        rc = send          ? sys(__NR_sendto, fd.n, bytes, n, 0x4000, nullptr, 0)
             : descriptors ? exchange_fd(fd.n, bytes, n, received, false)
                           : read(fd.n, bytes, n);
        if (rc == -EINTR || rc == -EAGAIN) continue;
        if (rc <= 0) return rc ? rc : -ECONNRESET;
        n -= size_t(rc);
        bytes += rc;
    }
    return 0;
}
long Bus::connect(bool system, unsigned timeout, View override_address) {
    deadline = now() + timeout;
    View address = env(system ? "DBUS_SYSTEM_BUS_ADDRESS" : "DBUS_SESSION_BUS_ADDRESS");
    Line path;
    if (!override_address.empty()) address = override_address;
    if (address.empty()) {
        if (system)
            path.assign("/run/dbus/system_bus_socket");
        else {
            auto runtime = env("XDG_RUNTIME_DIR");
            if (!runtime.starts_with('/')) return -EOPNOTSUPP;
            path.add(runtime).add("/bus");
        }
    } else {
        if (!address.starts_with("unix:path=")) return -EOPNOTSUPP;
        address.remove_prefix(10);
        if (!decode(path, field(address, ','))) return -EINVAL;
    }
    struct Address {
        U16 family;
        char bytes[108];
    } target{1, {}};
    if (!path.view().starts_with('/') || path.used >= sizeof target.bytes) return -EINVAL;
    __builtin_memcpy(target.bytes, path.c(), path.used + 1);
    fd.reset(int(sys(__NR_socket, 1, 1 | O_CLOEXEC | O_NONBLOCK, 0)));
    if (!fd) return fd.n;
    long rc = sys(__NR_connect, fd.n, &target, path.used + 3);
    if (rc) return rc == -ENOENT ? -EOPNOTSUPP : rc;
    Line uid, auth("AUTH EXTERNAL ");
    uid.number(sys(__NR_geteuid));
    for (char c : uid.view()) auth.number(Byte(c), 16, 2);
    auth.add("\r\n");
    Byte zero{};
    if ((rc = transfer(&zero, 1, true)) || (rc = transfer(auth.data, auth.used, true))) return rc;
    Line response;
    while (response.good && !response.view().ends_with("\r\n")) {
        char ch;
        if ((rc = transfer(&ch, 1, false))) return rc;
        response.ch(ch);
    }
    if (!response.view().starts_with("OK ")) return -EACCES;
    if (descriptors) {
        char request[] = "NEGOTIATE_UNIX_FD\r\n";
        if ((rc = transfer(request, sizeof request - 1, true))) return rc;
        response.reset();
        while (response.good && !response.view().ends_with("\r\n")) {
            char ch;
            if ((rc = transfer(&ch, 1, false))) return rc;
            response.ch(ch);
        }
        if (response.view() != "AGREE_UNIX_FD\r\n") return -EOPNOTSUPP;
    }
    char begin[] = "BEGIN\r\n";
    if ((rc = transfer(begin, 7, true))) return rc;
    Message empty;
    Reply result;
    rc = call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "Hello", "",
              empty, result);
    if (rc) return rc;
    unique.assign(result.body.str());
    if (result.signature != "s" || !unique.view().starts_with(':') || !result.body.done())
        return -EBADMSG;
    return 0;
}
long Bus::receive(Reply &reply) {
    reply = {};
    received.reset();
    U32 expected_fds = 0;
    auto rc = transfer(wire.data, 16, false);
    if (rc) return rc;
    Reader head{wire.data, 16};
    if (head.take<Byte>() != 'l') return -EBADMSG;
    reply.kind = head.take<Byte>();
    head.take<Byte>();
    if (head.take<Byte>() != 1) return -EBADMSG;
    auto length = head.take<U32>();
    reply.serial = head.take<U32>();
    auto fields = head.take<U32>();
    size_t skip = (size_t(fields) + 7) & ~size_t(7);
    if (skip + length > sizeof wire.data - 16) return -E2BIG;
    if ((rc = transfer(wire.data + 16, skip + length, false))) return rc;
    head.size += fields;
    while (head.pos < head.size) {
        head.align(8);
        auto id = head.take<Byte>();
        auto type = head.str(true);
        if (!head.good) return -EBADMSG;
        if (type == "u") {
            auto n = head.take<U32>();
            if (id == 5) reply.reply = n;
            if (id == 9) expected_fds = n;
        } else if (type == "s" || type == "o" || type == "g") {
            auto value = head.str(type == "g");
            if (id == 1) reply.path = value;
            if (id == 2) reply.interface = value;
            if (id == 3) reply.member = value;
            if (id == 4) reply.error = value;
            if (id == 7) reply.sender = value;
            if (id == 8) reply.signature = value;
        } else
            return -EBADMSG;
        if (!head.good) return -EBADMSG;
    }
    if (expected_fds != (received ? 1u : 0u)) return -EBADMSG;
    reply.body = {wire.data + 16 + skip, length};
    return 0;
}
long Bus::send(Byte kind, View dest, View path, View iface, View method, View signature,
               const Message &payload, U32 returning, bool interactive) {
    if (!payload.good || (!returning && !path.starts_with('/'))) return -EINVAL;
    auto &w = wire;
    w.used = 0;
    w.good = true;
    w.byte('l');
    w.byte(kind);
    w.byte(interactive ? 4 : 0);
    w.byte(1);
    w.word(U32(payload.used));
    w.word(++serial);
    w.word(0);
    auto add = [&](Byte tag, View type, View value) {
        w.align(8);
        w.byte(tag);
        w.sig(type);
        if (type == "g")
            w.sig(value);
        else
            w.str(value);
    };
    if (returning) {
        if (kind == 3) add(4, "s", method);
        w.align(8);
        w.byte(5);
        w.sig("u");
        w.word(returning);
    } else {
        add(1, "o", path);
        add(2, "s", iface);
        add(3, "s", method);
    }
    if (!dest.empty()) add(6, "s", dest);
    if (!signature.empty()) add(8, "g", signature);
    w.set(12, U32(w.used - 16));
    w.align(8);
    w.raw(payload.data, payload.used);
    if (!w.good) return -E2BIG;
    return transfer(w.data, w.used, true);
}
long Bus::call(View dest, View path, View iface, View method, View signature,
               const Message &payload, Reply &reply, bool interactive) {
    if (auto rc = send(1, dest, path, iface, method, signature, payload, 0, interactive)) return rc;
    for (unsigned i = 0; i < 64; i++) {
        if (auto rc = receive(reply)) return rc;
        if (reply.reply != serial) continue;
        if (reply.kind == 3) return error_code(reply.error);
        if (reply.kind == 2) return 0;
    }
    return -EBADMSG;
}
} // namespace files::desktop_bus
