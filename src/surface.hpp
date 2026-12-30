// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "images.hpp"
#include "typeface.hpp"
#include "wayland.hpp"
#include <infiltratr/design.h>
namespace files {
enum Key {
    None = 0,
    Esc = 27,
    Enter = 13,
    TabKey = 9,
    Back = 8,
    Up = 256,
    Down,
    Left,
    Right,
    PgUp,
    PgDown,
    Home,
    End,
    DeleteKey,
    Insert,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    Click,
    Motion,
    Release,
    WindowDrop,
    WaylandTabDrop,
    IncomingDrop,
    Received,
    Typed,
    Composition,
    PasteFailed,
    WheelUp,
    WheelDown,
    Redraw,
    Close
};
constexpr int control = 1 << 16, alt = 2 << 16, shift = 4 << 16;
struct Event {
    int key{}, x{}, y{}, button{};
    U32 scalar{};
};
enum class Paint : Byte {
    Body,
    Muted,
    Panel,
    Heading,
    Accent,
    Tab,
    Selected,
    Mark,
    Bar,
    Field,
    Warning,
    Hint,
    Focus
};
struct Cell {
    U16 ch;
    Paint paint;
    int hit;
    U16 visual{};
    U16 glyph() const { return visual ? visual : ch; }
};
void visual_run(const U16 *input, unsigned n, U16 *order, U16 *glyphs);
struct Surface {
    static constexpr int columns = 288, lines = 96;
    int w = 132, h = 36;
    struct Picture {
        int x, y, w, h;
        const Raster *image;
    };
    Picture pictures[Images::slots]{};
    bool graphical{}, active{}, native_wayland{};
    unsigned used{};
    void picture(int x, int y, int width, int height, const Raster *r) {
        if (used < Images::slots && r && x >= 0 && y >= 0 && width > 0 && height > 0 &&
            x + width <= w && y + height <= h)
            pictures[used++] = {x, y, width, height, r};
    }
    Cell grid[lines][columns]{};
    const InfiltratrThemePalette *theme{};
    void resize(int x, int y) {
        w = min(columns, max(1, x));
        h = min(lines, max(1, y));
    }
    void bar(int x, int y, int width, Paint paint, int hit = 0) {
        if (y < 0 || y >= h) return;
        for (int i = max(x, 0); i < min(w, x + width); i++) grid[y][i] = {' ', paint, hit};
    }
    void draw(int x, int y, View text, Paint paint = Paint::Body, int hit = 0, int width = columns);
    U32 ink(Paint p) const;
    U32 paper(Paint p) const;
    void dump() const;
};
struct Exchange {
    static constexpr unsigned limit = 256 * 1024;
    Text<limit + 1> plain, paths, gnome, received;
    bool text_request{}, enabled{}, owned{}, publish{}, request{}, sending_files{}, release{},
        allow_drop{};
};
class Display {
    Wayland wayland;
    Exchange *exchange{};
    U32 selection{}, targets{}, utf{}, uris{}, gnome{}, property_atom{}, wanted{};
    U64 deadline{};
    bool fetching{}, incremental{};
    U32 incr{}, wm_state{}, wm_horizontal{}, wm_vertical{};
    U16 wm_reply{};
    bool wm_pending{};
    Workspace *workspace{};
    unsigned pending_width{}, pending_height{};
    void inspect_geometry();
    unsigned serial{};
    U16 reply_id{}, drop_sequence{};
    U32 desktop_root{}, frame_id{};
    int drop_modifiers{};
    bool drop_pending{};
    struct Drag {
        enum State { Idle, Checking, Offering, Sent, Visiting, Receiving } state{};
        U32 aware{}, enter{}, position{}, leave{}, drop{}, status{}, finished{}, selection{},
            copy{};
        U32 where{}, stamp{}, peer{};
        U16 serial{};
        U64 until{};
        bool supported{}, accept{};
        Text<Exchange::limit + 1> files;
    } drag;
    Event drag_reply(Byte *p);
    void drag_event(Byte *p);
    void drag_message(U32 type, U32 a, U32 b, U32 c, U32 d);
    void end_drag(bool accepted);
    void convert(U32 target);
    Event selection_event(Byte *p);
    void sync_exchange();
    os::Fd socket;
    U32 win{}, gc{}, close_atom{}, protocols{};
    Byte keys[256][8]{};
    Byte buffer[65536]{};
    size_t length{};
    U32 colours[2]{~0U, ~0U};
    int pw{}, ph{};
    int cell_w = 6, cell_h = 21;
    Typography fonts;
    void draw_text(const Surface &screen, int x, int y, int end, Paint role, U32 background);
    bool flush();
    Byte *request(unsigned op, size_t size, unsigned arg = 0);
    bool reply(Byte *head);
    U32 atom(View name);
    void paint(U32 foreground, U32 background);
    bool terminal_init();
    void terminal_render(const Surface &s);
    Event terminal_event(int timeout);
    bool tty = false, connected = false, linear = false;
    alignas(8) Byte saved[128]{};

  public:
    Wayland &native_transport() { return wayland; }
    void restore_geometry(Workspace &state);
    bool offer(U32 peer, View paths);
    bool represents(U32 window) const { return window && (window == win || window == frame_id); }
    int descriptor() const { return wayland.native ? wayland.socket.n : (tty ? 0 : socket.n); }
    bool open(bool force_tty, Surface &s, Exchange &clip, bool spoken = false);
    Event next(int timeout, Surface &s);
    bool render(const Surface &s);
    ~Display();
};
} // namespace files
