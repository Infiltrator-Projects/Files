// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files::desktop_bus {
// Small, deliberately bounded subset of the D-Bus wire types, little endian.
struct Message {
    Byte data[65536];
    size_t used{};
    bool good = true;
    void raw(const void *p, size_t n);
    void align(unsigned n);
    void byte(Byte b) { raw(&b, 1); }
    void word(U32 v) {
        align(4);
        raw(&v, 4);
    }
    void str(View v);
    void sig(View v);
    void dict() {
        word(0);
        align(8);
    }
    void set(size_t at, U32 v);
};
struct Reader {
    const Byte *data;
    size_t size;
    size_t pos{};
    bool good = true;
    void align(unsigned n) {
        pos = (pos + n - 1) & ~size_t(n - 1);
        if (pos > size) good = false;
    }
    template <class T> T take() {
        align(sizeof(T));
        T v{};
        if (!good || sizeof(T) > size - pos)
            good = false;
        else {
            __builtin_memcpy(&v, data + pos, sizeof v);
            pos += sizeof v;
        }
        return v;
    }
    View str(bool sig = false);
    bool done() const { return good && pos == size; }
};
struct Reply {
    View sender, path, interface, member, signature, error;
    U32 serial{}, reply{};
    Byte kind{};
    Reader body{nullptr, 0};
};
struct Bus {
    os::Fd fd, received;
    bool descriptors{};
    Message wire;
    U32 serial{};
    U64 deadline{};
    Name unique;
    long connect(bool system, unsigned timeout = 5000, View override_address = {});
    long send(Byte kind, View destination, View path, View interface, View method, View signature,
              const Message &payload, U32 returning = 0, bool interactive = false);
    long call(View destination, View path, View interface, View method, View signature,
              const Message &payload, Reply &reply, bool interactive = false);
    long receive(Reply &reply);

  private:
    long transfer(void *p, size_t n, bool send);
};
long error_code(View name);
} // namespace files::desktop_bus
