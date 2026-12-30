// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "typeface.hpp"
namespace files {
struct Event;
struct Surface;
struct Browser;
struct Exchange;
struct Workspace;
// One connection per toplevel. Buffers remain immutable until wl_buffer.release.
struct Wayland {
    os::Fd socket, incoming, transfer, outgoing;
    os::Map sending;
    size_t sent{};
    U64 send_timeout{}, drag_timeout{};
    Name drag_token, offered_token, accepted_token;
    U32 drag_source{}, drag_offer{}, button_serial{};
    bool offered_uri{}, offered_gnome{}, drop_uri{}, dropping{};
    bool begin_tab_drag();
    void finish_tab_drag();
    bool request_data(U32 object, View mime, bool drop);
    void send_data();
    void accept(U32 serial, View type);
    Typography fonts;
    unsigned id_next = 2, available[128]{}, free_count{};
    unsigned registry{}, sync{}, compositor{}, shm{}, shell{}, seat{}, pointer{}, keyboard{},
        surface{}, xdg{}, toplevel{};
    unsigned manager{}, device{}, offer{}, selection{}, source{}, input_serial{}, cursor{};
    bool native{}, failed{}, initial{}, configured{}, dirty{}, maximized{}, has_uri{}, has_gnome{},
        incoming_gnome{};
    int w = 1152, h = 798, next_w{}, next_h{}, cw = 9, ch = 24, px{}, py{}, modifiers{};
    bool caps{}, level_three{};
    U32 symbols[256][4][4]{}, group{}, repeat_code{}, repeat_rate{}, repeat_delay{};
    U64 repeat_at{};
    void keymap(View text);
    Workspace *workspace{};
    Exchange *clip{};
    U64 paste_timeout{};
    struct Slot {
        os::Map memory;
        U32 id{};
        int width{}, height{};
        bool busy{};
    } slots[2], arrow;
    // zwp_text_input_v3 has a separate commit serial per object. A batch
    // only becomes an edit when the compositor sends done.
    U32 input_manager{}, input_method{}, input_serial_sent{}, editor{};
    bool input_focus{}, synchronised = true, from_method{};
    int cursor_x{}, cursor_y{};
    Path context;
    size_t caret{}, anchor{};
    struct Pending {
        Path commit, preedit;
        U32 before{}, after{}, begin{}, end{}, serial{};
        bool bad{}, insert{};
    } pending;
    void update_input(Browser &app);
    void apply_input(Browser &app);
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
