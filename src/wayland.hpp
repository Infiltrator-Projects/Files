// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "typeface.hpp"
namespace files {
struct Event;
struct Surface;
struct Exchange;
struct Workspace;
// One connection per toplevel. Buffers remain immutable until wl_buffer.release.
struct Wayland {
    os::Fd socket, incoming, transfer;
    Typography fonts;
    unsigned id_next = 2, available[128]{}, free_count{};
    unsigned registry{}, sync{}, compositor{}, shm{}, shell{}, seat{}, pointer{}, keyboard{},
        surface{}, xdg{}, toplevel{};
    unsigned manager{}, device{}, offer{}, selection{}, source{}, input_serial{}, cursor{};
    bool native{}, failed{}, initial{}, configured{}, dirty{}, maximized{}, has_uri{}, has_gnome{},
        incoming_gnome{};
    int w = 1152, h = 798, next_w{}, next_h{}, cw = 9, ch = 24, px{}, py{}, modifiers{};
    bool caps{};
    Workspace *workspace{};
    Exchange *clip{};
    U64 paste_timeout{};
    struct Slot {
        os::Map memory;
        U32 id{};
        int width{}, height{};
        bool busy{};
    } slots[2], arrow;
    U32 allocate();
    bool message(U32 object, U32 opcode, const U32 *args, unsigned count, os::Fd *fd = nullptr);
    template <class... Values> bool send(U32 object, U32 opcode, Values... values) {
        U32 args[]{0, U32(values)...};
        return message(object, opcode, args + 1, sizeof...(values));
    }
    bool string(U32 object, U32 opcode, View value, os::Fd *fd = nullptr);
    bool open(Surface &screen, Exchange &exchange);
    void restore(Workspace &state);
    Event next(int timeout, Surface &screen);
    Event read_event(int timeout, Surface &screen);
    bool render(const Surface &screen);
    bool buffer(Slot &slot, int width, int height, bool alpha = false);
    void cursor_image(U32 serial);
    void clipboard();
    Event key(unsigned code);
};
} // namespace files
