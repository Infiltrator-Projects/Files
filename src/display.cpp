// SPDX-License-Identifier: GPL-3.0-or-later
#include "surface.hpp"

// Local X11 transport. No Xlib, XCB, toolkit, TCP connection or shell.
// All server-provided lengths are bounded before indexing a reply.
namespace files {
using namespace os;
void terminal_size(Surface &);
namespace {
void store(Byte *p, U32 value, int bytes = 4) {
    while (bytes--) {
        *p++ = Byte(value);
        value >>= 8;
    }
}
unsigned load(const Byte *p, int bytes = 4) {
    unsigned value = 0;
    while (bytes--) value = value * 256 + p[bytes];
    return value;
}
size_t pad(size_t n) { return (n + 3) & ~size_t(3); }
bool cookie(View display, Byte *dest) {
    auto auth = env("XAUTHORITY");
    auto source = os::open(auth.empty() ? join(home(), ".Xauthority").view() : auth);
    Info s{};
    if (!source || !inspect(source.n, s) || !regular(s) || !owned(s) || s.st_size < 1 ||
        s.st_size > 1024 * 1024)
        return false;
    Map m(size_t(s.st_size));
    if (!m.p || !pread(source.n, m.p, m.size, 0)) return false;
    size_t cursor = 0;
    auto word = [&] {
        unsigned n = m.p[cursor] * 256u + m.p[cursor + 1];
        cursor += 2;
        return n;
    };
    while (cursor + 2 <= m.size) {
        unsigned family = word();
        View fields[4];
        for (auto &f : fields) {
            if (cursor + 2 > m.size) return false;
            unsigned n = word();
            if (n > m.size - cursor) return false;
            f = View(reinterpret_cast<char *>(m.p + cursor), n);
            cursor += n;
        }
        if ((family == 256 || family == 65535) && fields[1] == display &&
            fields[2] == "MIT-MAGIC-COOKIE-1" && fields[3].size() == 16) {
            __builtin_memcpy(dest, fields[3].data(), 16);
            return true;
        }
    }
    return false;
}
int key(unsigned value) {
    if (value >= 32 && value < 256) return int(value);
    if (value >= 0xffbe && value <= 0xffc9) return F1 + int(value - 0xffbe);
    switch (value) {
    case 0xff08:
        return Back;
    case 0xff09:
    case 0xfe20:
        return TabKey;
    case 0xff0d:
    case 0xff8d:
        return Enter;
    case 0xff1b:
        return Esc;
    case 0xff50:
        return Home;
    case 0xff51:
        return Left;
    case 0xff52:
        return Up;
    case 0xff53:
        return Right;
    case 0xff54:
        return Down;
    case 0xff55:
        return PgUp;
    case 0xff56:
        return PgDown;
    case 0xff57:
        return End;
    case 0xffff:
        return DeleteKey;
    case 0xff63:
        return Insert;
    default:
        return 0;
    }
}
} // namespace
bool Display::flush() {
    bool ok = connected && write(socket.n, buffer, length);
    length = 0;
    connected = ok;
    return ok;
}
Byte *Display::request(unsigned op, size_t size, unsigned arg) {
    ++serial;
    size = pad(size);
    if (size > sizeof buffer) quit(2);
    if (size + length > sizeof buffer) flush();
    Byte *p = buffer + length;
    length += size;
    __builtin_memset(p, 0, size);
    p[0] = Byte(op);
    p[1] = Byte(arg);
    store(p + 2, U32(size / 4), 2);
    return p;
}
bool Display::reply(Byte *h) { return flush() && exact(socket.n, h, 32) && h[0] == 1; }
U32 Display::atom(View name) {
    auto p = request(16, 8 + name.size());
    store(p + 4, U32(name.size()), 2);
    __builtin_memcpy(p + 8, name.data(), name.size());
    Byte response[32];
    return reply(response) && load(response + 4) == 0 ? load(response + 8) : 0;
}
bool Display::open(bool force, Surface &s, Exchange &clip, bool spoken) {
    linear = spoken;
    if (!force && !env("WAYLAND_DISPLAY").empty()) {
        if (wayland.open(s, clip)) return true;
        wayland.socket.reset();
    }
    View display = env("DISPLAY");
    if (force || display.empty()) {
        if (!terminal_init()) return false;
        if (!linear) terminal_size(s);
        return true;
    }
    if (display.starts_with("unix:")) display.remove_prefix(4);
    if (!display.starts_with(':')) return false;
    display.remove_prefix(1);
    View number = field(display, '.');
    U64 index = 0;
    if (!parse(number, index) || index > 65535) return false;
    socket.reset(int(sys(__NR_socket, 1, 1 | O_CLOEXEC, 0)));
    if (!socket) return false;
    struct Address {
        U16 family;
        char path[108];
    } a{1, {}};
    Line route("/tmp/.X11-unix/X");
    route.number(index);
    __builtin_memcpy(a.path, route.c(), route.used + 1);
    if (sys(__NR_connect, socket.n, &a, route.used + 3)) return false;
    Byte hello[48] = {'l', 0, 11};
    bool use_cookie = cookie(number, hello + 32);
    if (use_cookie) {
        hello[6] = 18;
        hello[8] = 16;
        __builtin_memcpy(hello + 12, "MIT-MAGIC-COOKIE-1", 18);
    }
    Byte response[32];
    if (!write(socket.n, hello, use_cookie ? 48 : 12) || !exact(socket.n, response, 8) ||
        response[0] != 1)
        return false;
    size_t len = load(response + 6, 2) * 4;
    if (len < 32 || len > sizeof buffer || !exact(socket.n, buffer, len)) return false;
    auto root_start = 32 + pad(load(buffer + 16, 2)) + 8 * buffer[21];
    if (root_start + 40 > len || !buffer[20]) return false;
    auto root = buffer + root_start;
    U32 root_id = load(root), id = load(buffer + 4);
    if (root[38] == 24 && buffer[22] == 0) {
        for (unsigned i = 0; i < buffer[21]; ++i) {
            auto entry = buffer + 32 + pad(load(buffer + 16, 2)) + i * 8;
            if (entry[0] == 24 && entry[1] == 32 && entry[2] == 32) s.graphical = true;
        }
    }
    auto metrics = infiltratr_design_metrics();
    if (infiltratr_design_metrics_is_valid(metrics))
        cell_h = int(metrics->section_spacing + metrics->compact_spacing / 2);
    // Keep the physical target independent of text scaling. A three-cell
    // control must remain at least 24 by 24 display pixels.
    int line_height = cell_h;
    cell_h = max(cell_h, 24);
    cell_w = max(cell_w, 8);
    desktop_root = root_id;
    win = id | 1;
    gc = id | 2;
    unsigned first = buffer[26], last = buffer[27];
    if (first < 1 || last < first) return false;
    pw = min(1152, max(int(load(root + 20, 2)) - 80, 480));
    ph = min(798, max(int(load(root + 22, 2)) - 100, 280));
    s.resize(pw / cell_w, ph / cell_h);
    connected = true;
    auto k = request(101, 8);
    k[4] = Byte(first);
    k[5] = Byte(last - first + 1);
    if (!reply(response)) return false;
    size_t width = response[1];
    len = load(response + 4) * 4;
    if (width < 1 || len != 4 * width * (last - first + 1) || len > sizeof buffer ||
        !exact(socket.n, buffer, len))
        return false;
    for (unsigned i = first; i <= last; i++)
        __builtin_memcpy(keys[i], buffer + 4 * (i - first) * width, min(width, size_t(2)) * 4);
    if (s.graphical) {
        // RESOURCE_MANAGER is a predefined root property. Query it before
        // mapping the window, when the server cannot yet send input events.
        auto resource = request(20, 24);
        store(resource + 4, root_id);
        store(resource + 8, 23);
        store(resource + 12, 31);
        store(resource + 20, 16384);
        if (!reply(response)) return false;
        size_t bytes = size_t(load(response + 4)) * 4;
        if (bytes > sizeof buffer || (bytes && !exact(socket.n, buffer, bytes))) return false;
        size_t count = load(response + 16);
        View properties;
        if (response[1] == 8 && count <= bytes)
            properties = View(reinterpret_cast<const char *>(buffer), count);
        if (fonts.open(properties, line_height)) {
            cell_w = max(8, fonts.width);
            cell_h = max(24, fonts.height);
            s.resize(pw / cell_w, ph / cell_h);
        }
    }
    protocols = atom("WM_PROTOCOLS");
    close_atom = atom("WM_DELETE_WINDOW");
    selection = atom("CLIPBOARD");
    targets = atom("TARGETS");
    utf = atom("UTF8_STRING");
    uris = atom("text/uri-list");
    gnome = atom("x-special/gnome-copied-files");
    property_atom = atom("_FILES_PASTE");
    incr = atom("INCR");
    wm_state = atom("_NET_WM_STATE");
    wm_horizontal = atom("_NET_WM_STATE_MAXIMIZED_HORZ");
    wm_vertical = atom("_NET_WM_STATE_MAXIMIZED_VERT");
    drag.aware = atom("XdndAware");
    drag.enter = atom("XdndEnter");
    drag.leave = atom("XdndLeave");
    drag.position = atom("XdndPosition");
    drag.status = atom("XdndStatus");
    drag.drop = atom("XdndDrop");
    drag.finished = atom("XdndFinished");
    drag.selection = atom("XdndSelection");
    drag.copy = atom("XdndActionCopy");
    if (!drag.aware || !drag.enter || !drag.leave || !drag.position || !drag.status || !drag.drop ||
        !drag.finished || !drag.selection || !drag.copy)
        return false;
    if (!protocols || !close_atom || !selection || !targets || !utf || !uris || !gnome ||
        !property_atom)
        return false;
    exchange = &clip;
    clip.enabled = true;
    auto w = request(1, 40);
    store(w + 4, win);
    store(w + 8, root_id);
    store(w + 16, pw, 2);
    store(w + 18, ph, 2);
    store(w + 22, 1, 2);
    store(w + 28, 2 | 2048);
    store(w + 32, 0x101318);
    store(w + 36, 1 | 4 | 8 | 256 | 32768 | 131072 | (1u << 21) | (1u << 22));
    auto pen = request(55, 20);
    store(pen + 4, gc);
    store(pen + 8, win);
    store(pen + 12, 1u << 16);
    store(pen + 16, 0);
    auto property = [&](U32 prop, U32 type, int format, const void *data, unsigned bytes) {
        auto p = request(18, 24 + bytes);
        store(p + 4, win);
        store(p + 8, prop);
        store(p + 12, type);
        p[16] = Byte(format);
        store(p + 20, bytes * 8 / unsigned(format));
        __builtin_memcpy(p + 24, data, bytes);
    };
    U32 version = 5;
    property(drag.aware, 4, 32, &version, 4);
    property(39, 31, 8, "Files", 5);
    property(67, 31, 8, "files\0Files\0", 12);
    property(protocols, 4, 32, &close_atom, 4);
    store(request(8, 8) + 4, win);
    return flush();
}
void Display::paint(U32 fg, U32 bg) {
    if (colours[0] == fg && colours[1] == bg) return;
    colours[0] = fg;
    colours[1] = bg;
    auto p = request(56, 20);
    store(p + 4, gc);
    store(p + 8, 12);
    store(p + 12, fg);
    store(p + 16, bg);
}
void Display::draw_text(const Surface &s, int x, int y, int end, Paint role, U32 background) {
    const int batch = 15000 / (cell_w * cell_h);
    const auto foreground = s.ink(role);
    auto shade = [&](unsigned v) {
        unsigned pixel = 0;
        for (unsigned i = 0; i < 24; i += 8) {
            unsigned fg = (foreground >> i) & 255, bg = (background >> i) & 255;
            pixel |= ((fg * v + bg * (16 - v) + 8) / 16) << i;
        }
        return pixel;
    };
    while (x < end) {
        while (x < end && s.grid[y][x].glyph() == ' ') ++x;
        if (x == end) break;
        int next = min(x + batch, end);
        while (next > x && s.grid[y][next - 1].glyph() == ' ') --next;
        int width = (next - x) * cell_w;
        auto pixels = request(72, 24 + 4 * width * cell_h, 2);
        store(pixels + 4, win);
        store(pixels + 8, gc);
        store(pixels + 12, width, 2);
        store(pixels + 14, cell_h, 2);
        store(pixels + 16, x * cell_w, 2);
        store(pixels + 18, y * cell_h, 2);
        pixels[21] = 24;
        unsigned face = role == Paint::Heading && y == 1 && x <= 2
                            ? 2
                            : (role == Paint::Heading || role == Paint::Bar || role == Paint::Tab ||
                                       role == Paint::Focus
                                   ? 1
                                   : 0);
        for (int i = x; i < next; ++i) {
            auto alpha = fonts.mask(s.grid[y][i].glyph(), face);
            for (int row = 0; row < cell_h; ++row) {
                auto dst = pixels + 24 + 4 * (row * width + (i - x) * cell_w);
                for (int col = 0; col < cell_w; ++col) {
                    int dx = col - (cell_w - fonts.width) / 2;
                    int dy = row - (cell_h - fonts.height) / 2;
                    bool ink = alpha && dx >= 0 && dy >= 0 && dx < fonts.width && dy < fonts.height;
                    unsigned colour = ink ? shade(alpha[dy * fonts.width + dx]) : background;
                    store(dst + 4 * col, colour);
                }
            }
        }
        x = next;
    }
}
bool Display::render(const Surface &s) {
    if (wayland.native) return wayland.render(s);
    if (tty) {
        terminal_render(s);
        return true;
    }
    auto rectangle = [&](int x, int y, int width, int height, U32 colour) {
        paint(colour, colour);
        auto p = request(70, 20);
        store(p + 4, win);
        store(p + 8, gc);
        store(p + 12, x, 2);
        store(p + 14, y, 2);
        store(p + 16, width, 2);
        store(p + 18, height, 2);
    };
    rectangle(0, 0, pw, ph, s.theme->background_rgb);
    for (int y = 0; y < s.h; y++) {
        for (int x = 0; x < s.w;) {
            auto role = s.grid[y][x].paint;
            int stop = x + 1;
            while (stop < s.w && stop - x < 240 && s.grid[y][stop].paint == role) ++stop;
            auto bg = s.paper(role);
            rectangle(x * cell_w, y * cell_h, (stop - x) * cell_w, cell_h, bg);
            if (role == Paint::Selected || role == Paint::Mark)
                rectangle(x * cell_w, y * cell_h, 3, cell_h, s.theme->neutral_accent_rgb);
            int end = stop;
            while (end > x && s.grid[y][end - 1].glyph() == ' ') --end;
            if (end > x && fonts.cache.p)
                draw_text(s, x, y, end, role, bg);
            else if (end > x) {
                paint(s.ink(role), bg);
                // The X server's fixed font may have a different advance.
                for (int j = x; j < end; ++j) {
                    auto c = s.grid[y][j].glyph();
                    if (c == ' ') continue;
                    auto p = request(77, 18, 1);
                    store(p + 4, win);
                    store(p + 8, gc);
                    store(p + 12, j * cell_w, 2);
                    store(p + 14, y * cell_h + cell_h / 2 + 5, 2);
                    p[16] = Byte(c >> 8);
                    p[17] = Byte(c);
                }
            }
            x = stop;
        }
    }
    for (unsigned i = 0; i < s.used && s.graphical; ++i) {
        const auto &slot = s.pictures[i];
        const auto &src = *slot.image;
        unsigned w = unsigned(slot.w * cell_w), h = unsigned(slot.h * cell_h);
        if (w * src.height > h * src.width)
            w = max(1u, h * src.width / src.height);
        else
            h = max(1u, w * src.height / src.width);
        auto left = slot.x * cell_w + (slot.w * cell_w - int(w)) / 2;
        auto top = slot.y * cell_h + (slot.h * cell_h - int(h)) / 2;
        for (unsigned first = 0; first < h;) {
            unsigned n = min(h - first, 15000 / w);
            auto b = request(72, 24 + 4 * w * n, 2);
            store(b + 4, win);
            store(b + 8, gc);
            store(b + 12, w, 2);
            store(b + 14, n, 2);
            store(b + 16, U32(left), 2);
            store(b + 18, U32(top) + first, 2);
            b[21] = 24;
            for (unsigned y = 0; y < n; ++y) {
                unsigned offset = (first + y) * src.height / h * src.width;
                for (unsigned x = 0; x < w; ++x)
                    store(b + 24 + 4 * (y * w + x), src.pixels[offset + x * src.width / w]);
            }
            first += n;
        }
    }
    return flush();
}
void Display::restore_geometry(Workspace &state) {
    if (wayland.native) {
        wayland.restore(state);
        return;
    }
    if (tty || !connected) return;
    workspace = &state;
    if (state.window_width && state.window_height) {
        auto resize = request(12, 20);
        store(resize + 4, win);
        store(resize + 8, 12, 2);
        store(resize + 12, state.window_width);
        store(resize + 16, state.window_height);
    }
    if (state.maximized) {
        auto send = request(25, 44);
        store(send + 4, desktop_root);
        store(send + 8, (1u << 19) | (1u << 20));
        send[12] = 33;
        send[13] = 32;
        store(send + 16, win);
        store(send + 20, wm_state);
        store(send + 24, 1);
        store(send + 28, wm_horizontal);
        store(send + 32, wm_vertical);
        store(send + 36, 1);
    }
    flush();
}
void Display::inspect_geometry() {
    if (!workspace || wm_pending) return;
    auto get = request(20, 24);
    store(get + 4, win);
    store(get + 8, wm_state);
    store(get + 12, 4);
    store(get + 20, 128);
    wm_reply = U16(serial);
    wm_pending = flush();
}
Event Display::next(int timeout, Surface &s) {
    if (wayland.native) return wayland.next(timeout, s);
    if (tty) {
        int x = s.w, y = s.h;
        if (!linear) terminal_size(s);
        if (x != s.w || y != s.h) return {Redraw};
        return terminal_event(timeout);
    }
    sync_exchange();
    if (drag.state != Drag::Idle && now() > drag.until) end_drag(false);
    if (wanted && now() > deadline) {
        incremental = false;
        wanted = 0;
        return {PasteFailed};
    }
    Poll poll{socket.n, 1, 0};
    if (wait(&poll, 1, timeout) < 1) return {};
    Byte p[32];
    if (!exact(socket.n, p, sizeof p)) return {Close};
    auto type = p[0] & 127;
    if (drop_pending && (type == 1 || type == 0) && load(p + 2, 2) == drop_sequence) {
        drop_pending = false;
        if (!type || !p[1] || load(p + 4)) return {Release, -1, -1};
        return {WindowDrop | drop_modifiers, 0, 0, 1, load(p + 8)};
    }
    if ((type == 9 || type == 10) && !(p[0] & 128) && load(p + 4) == win && p[1] != 2) {
        // An X focus transition to an inferior keeps focus inside the frame.
        s.active = type == 9;
        return {Redraw};
    }
    if (type == 21 && !(p[0] & 128) && load(p + 8) == win) {
        auto parent_id = load(p + 12);
        frame_id = parent_id == desktop_root ? 0 : parent_id;
        return {};
    }
    if ((type == 1 || type == 0) && drag.state == Drag::Checking && load(p + 2, 2) == drag.serial)
        return drag_reply(p);
    if (type == 28 && p[0] == 28 && load(p + 4) == win && load(p + 8) == wm_state) {
        inspect_geometry();
        return {};
    }
    if (type == 1 && wm_pending && load(p + 2, 2) == wm_reply) {
        wm_pending = false;
        Byte states[512];
        size_t bytes = size_t(load(p + 4)) * 4;
        if (bytes > sizeof states || (bytes && !exact(socket.n, states, bytes))) return {Close};
        bool x = false, y = false;
        if (p[1] == 32 && load(p + 8) == 4)
            for (size_t i = 0; i < bytes; i += 4) {
                x |= load(states + i) == wm_horizontal;
                y |= load(states + i) == wm_vertical;
            }
        workspace->maximized = x && y;
        if (!x && !y && pending_width >= 240 && pending_height >= 160 && pending_width <= 8192 &&
            pending_height <= 8192) {
            workspace->window_width = pending_width;
            workspace->window_height = pending_height;
        }
        pending_width = pending_height = 0;
        return {Redraw};
    }
    if (type == 1 || (type >= 29 && type <= 31) ||
        (type == 28 && p[0] == 28 && incremental && !fetching && !p[16] && load(p + 4) == win &&
         load(p + 8) == property_atom)) {
        bool receiving = drag.state == Drag::Receiving;
        auto event = selection_event(p);
        if (receiving && (event.key == Received || event.key == PasteFailed)) {
            View paths = exchange->received;
            bool accept = event.key == Received && exchange->allow_drop &&
                          (paths.starts_with("file:///") || paths.starts_with("#"));
            end_drag(accept);
            return {accept ? IncomingDrop : PasteFailed};
        }
        return event;
    }
    if (type == 0) {
        if (p[1] == 3 && (p[10] == 18 || p[10] == 25)) return {};
        print("Files received an X11 protocol error.\n", 2);
        return {Close};
    }
    if (type == 33 && load(p + 8) == protocols && load(p + 12) == close_atom) return {Close};
    if (type == 33) {
        drag_event(p);
        return {};
    }
    if (type == 12 && !load(p + 16, 2)) return {Redraw};
    if (type == 22) {
        pw = int(load(p + 20, 2));
        ph = int(load(p + 22, 2));
        pending_width = pw;
        pending_height = ph;
        inspect_geometry();
        s.resize(pw / cell_w, ph / cell_h);
        return {Redraw};
    }
    // Synthesised key and pointer events never confirm a destructive action.
    if (p[0] & 128) return {};
    unsigned state = load(p + 28, 2);
    int mods = (state & 4 ? control : 0) | (state & 8 ? alt : 0) | (state & 1 ? shift : 0);
    if (type == 5 || type == 6) {
        if (type == 5 && p[1] != 1) return {};
        // During an implicit pointer grab the release belongs to the source
        // window. Ask the X server which top-level window was under that
        // screen coordinate. Match the asynchronous result by sequence.
        if (type == 5 && !drop_pending &&
            (load(p + 24, 2) >= unsigned(pw) || load(p + 26, 2) >= unsigned(ph))) {
            drag.where = (load(p + 20, 2) << 16) | load(p + 22, 2);
            drag.stamp = load(p + 4);
            auto query = request(40, 16);
            store(query + 4, desktop_root);
            store(query + 8, desktop_root);
            store(query + 12, load(p + 20, 2), 2);
            store(query + 14, load(p + 22, 2), 2);
            drop_sequence = U16(serial);
            drop_modifiers = mods;
            drop_pending = flush();
            return drop_pending ? Event{} : Event{Close};
        }
        return {(type == 5 ? Release : Motion) | mods, int(load(p + 24, 2)) / cell_w,
                int(load(p + 26, 2)) / cell_h, p[1]};
    }
    if (type == 4)
        return {(p[1] == 4   ? WheelUp
                 : p[1] == 5 ? WheelDown
                             : Click) |
                    mods,
                int(load(p + 24, 2)) / cell_w, int(load(p + 26, 2)) / cell_h, p[1]};
    if (type == 2) {
        auto map = keys[p[1]];
        auto sym = load(map, 4);
        if ((state & 1) && !(state & 12) && load(map + 4, 4)) sym = load(map + 4, 4);
        if (!(mods & (alt | control)) &&
            ((sym >= 160 && sym < 256) || (sym & 0xff000000) == 0x01000000))
            return {Typed, 0, 0, 0, sym & 0xffffff};
        int code = key(sym);
        if (code > 31 && code < 256 && !(mods & (control | alt))) mods = 0;
        return {code | mods};
    }
    return {};
}
} // namespace files
namespace files {

// External drags always negotiate Copy. A URI list can propose a transfer
// but cannot bypass the receiving browser's normal confirmation and checks.
bool Display::offer(U32 peer, View paths) {
    if (wayland.native || !peer || peer == win || drag.state != Drag::Idle || wanted || fetching ||
        paths.empty() || paths.size() > Exchange::limit)
        return false;
    drag.peer = peer;
    drag.files.assign(paths);
    drag.state = Drag::Checking;
    auto query = request(20, 24);
    store(query + 4, peer);
    store(query + 8, drag.aware);
    store(query + 12, 4);
    store(query + 20, 1);
    drag.serial = U16(serial);
    drag.until = now() + 2500;
    return flush();
}
void Display::drag_message(U32 type, U32 a, U32 b, U32 c, U32 d) {
    auto send = request(25, 44);
    store(send + 4, drag.peer);
    send[12] = 33;
    send[13] = 32;
    store(send + 16, drag.peer);
    store(send + 20, type);
    store(send + 24, win);
    store(send + 28, a);
    store(send + 32, b);
    store(send + 36, c);
    store(send + 40, d);
    flush();
}
void Display::end_drag(bool accepted) {
    if (drag.state == Drag::Receiving)
        drag_message(drag.finished, accepted, accepted ? drag.copy : 0, 0, 0);
    if (drag.state == Drag::Offering || drag.state == Drag::Sent) {
        if (drag.state == Drag::Offering) drag_message(drag.leave, 0, 0, 0, 0);
        auto release = request(22, 16);
        store(release + 8, drag.selection);
        store(release + 12, drag.stamp);
        flush();
    }
    drag.state = Drag::Idle;
    drag.peer = 0;
    drag.files.reset();
    drag.accept = false;
}
Event Display::drag_reply(Byte *p) {
    if (!p[0]) {
        end_drag(false);
        return {};
    }
    size_t count = size_t(load(p + 4)) * 4;
    if (count > sizeof buffer || (count && !exact(socket.n, buffer, count))) return {Close};
    if (count != 4 || p[1] != 32 || load(p + 8) != 4 || load(buffer) < 3) {
        end_drag(false);
        return {PasteFailed};
    }
    auto version = min(5u, load(buffer));
    auto owner = request(22, 16);
    store(owner + 4, win);
    store(owner + 8, drag.selection);
    store(owner + 12, drag.stamp);
    drag.state = Drag::Offering;
    drag_message(drag.enter, version << 24, uris, 0, 0);
    drag_message(drag.position, 0, drag.where, drag.stamp, drag.copy);
    return {};
}
void Display::drag_event(Byte *p) {
    if (p[1] != 32 || load(p + 4) != win) return;
    U32 type = load(p + 8), peer = load(p + 12);
    if (wayland.native || !peer || peer == win) return;
    if (type == drag.enter && (drag.state == Drag::Idle || drag.state == Drag::Visiting)) {
        auto flags = load(p + 16);
        if ((flags >> 24) < 3) return;
        drag.peer = peer;
        drag.until = now() + 5000;
        drag.state = Drag::Visiting;
        // With an extended type list, conversion to the exact required type
        // may still fail. Never accept a text fallback or an incremental stream.
        drag.supported =
            (flags & 1) || load(p + 20) == uris || load(p + 24) == uris || load(p + 28) == uris;
        drag.accept = false;
        return;
    }
    if (peer != drag.peer) return;
    if (drag.state == Drag::Visiting) {
        if (type == drag.leave)
            end_drag(false);
        else if (type == drag.position) {
            drag.until = now() + 5000;
            drag.accept = drag.supported && !wanted && !fetching && !exchange->request &&
                          exchange->allow_drop;
            drag_message(drag.status, drag.accept ? 3 : 2, 0, 0, drag.accept ? drag.copy : 0);
        } else if (type == drag.drop) {
            drag.state = Drag::Receiving;
            if (!drag.accept || wanted || fetching || !exchange->allow_drop) {
                end_drag(false);
                return;
            }
            drag.until = now() + 2500;
            wanted = uris;
            deadline = drag.until;
            auto get = request(24, 24);
            store(get + 4, win);
            store(get + 8, drag.selection);
            store(get + 12, uris);
            store(get + 16, property_atom);
            store(get + 20, load(p + 20));
            flush();
        }
    } else if (drag.state == Drag::Offering && type == drag.status) {
        if (!(load(p + 16) & 1) || load(p + 28) != drag.copy) {
            end_drag(false);
            return;
        }
        drag.state = Drag::Sent;
        drag.until = now() + 5000;
        drag_message(drag.drop, 0, drag.stamp, 0, 0);
    } else if (drag.state == Drag::Sent && type == drag.finished)
        end_drag(false);
}
void Display::convert(U32 target) {
    incremental = false;
    wanted = target;
    deadline = now() + 2200;
    auto p = request(24, 24);
    store(p + 4, win);
    store(p + 8, selection);
    store(p + 12, target);
    store(p + 16, property_atom);
    flush();
}
void Display::sync_exchange() {
    auto &c = *exchange;
    if (c.publish || c.release) {
        auto p = request(22, 16);
        store(p + 4, c.publish ? win : 0);
        store(p + 8, selection);
        flush();
        c.owned = c.publish;
        c.publish = c.release = false;
    }
    if (c.request) {
        c.request = false;
        if (!wanted && !fetching) convert(c.text_request ? utf : targets);
    }
}
Event Display::selection_event(Byte *p) {
    auto &c = *exchange;
    auto kind = p[0] & 127;
    if (kind == 29) {
        if (p[0] == 29 && load(p + 8) == win && load(p + 12) == selection) c.owned = false;
        if (p[0] == 29 && load(p + 8) == win && load(p + 12) == drag.selection &&
            (drag.state == Drag::Offering || drag.state == Drag::Sent)) {
            drag.state = Drag::Idle;
            end_drag(false);
        }
        return {};
    }
    if (kind == 30) {
        const auto which = load(p + 16);
        bool external = which == drag.selection && drag.state == Drag::Sent;
        if (p[0] != 30 || load(p + 8) != win || (!external && (!c.owned || which != selection)))
            return {};
        U32 actor = load(p + 12), target = load(p + 20), property = load(p + 24);
        if (!actor || actor == win) return {};
        if (!property) property = target;
        U32 supported[]{targets, utf, uris, gnome};
        bool list = target == targets;
        View bytes;
        if (external) {
            if (list) {
                supported[1] = uris;
                bytes = View(reinterpret_cast<char *>(supported), 8);
            } else if (target == uris)
                bytes = drag.files;
        } else if (list)
            bytes =
                View(reinterpret_cast<char *>(supported), c.sending_files ? sizeof supported : 8);
        else if (target == utf)
            bytes = c.plain;
        else if (c.sending_files && target == uris)
            bytes = c.paths;
        else if (c.sending_files && target == gnome)
            bytes = c.gnome;
        if (!bytes.empty()) {
            unsigned mode = 0;
            while (!bytes.empty()) {
                size_t n = min<size_t>(bytes.size(), 60000);
                auto b = request(18, 24 + n, mode);
                store(b + 4, actor);
                store(b + 8, property);
                store(b + 12, list ? 4 : target);
                b[16] = list ? 32 : 8;
                store(b + 20, U32(n / (list ? 4 : 1)));
                __builtin_memcpy(b + 24, bytes.data(), n);
                bytes.remove_prefix(n);
                mode = 2;
            }
        } else
            property = 0;
        auto notify = request(25, 44);
        store(notify + 4, actor);
        notify[12] = 31;
        store(notify + 16, load(p + 4));
        store(notify + 20, actor);
        store(notify + 24, which);
        store(notify + 28, target);
        store(notify + 32, property);
        flush();
        return {};
    }
    if (kind == 31) {
        if (!wanted || fetching || load(p + 8) != win ||
            load(p + 12) != (drag.state == Drag::Receiving ? drag.selection : selection) ||
            load(p + 16) != wanted)
            return {};
        if (load(p + 20) != property_atom) {
            if (wanted == gnome || wanted == targets) {
                convert(uris);
                return {};
            }
            wanted = 0;
            return {PasteFailed};
        }
    }
    if (kind == 31 || kind == 28) {
        auto b = request(20, 24, 1);
        store(b + 4, win);
        store(b + 8, property_atom);
        store(b + 20, Exchange::limit / 4);
        fetching = true;
        reply_id = U16(serial);
        flush();
        return {};
    }
    size_t bytes = size_t(load(p + 4)) * 4;
    Map large;
    if (bytes > Exchange::limit || (bytes > sizeof buffer && !large.get(bytes))) return {Close};
    Byte *payload = large.p ? large.p : buffer;
    if (bytes && !exact(socket.n, payload, bytes)) return {Close};
    if (!fetching || load(p + 2, 2) != reply_id) return {};
    fetching = false;
    if (!wanted) return {};
    auto goal = wanted;
    wanted = 0;
    auto n = load(p + 16);
    if (goal == targets) {
        if (p[1] == 32 && load(p + 8) == 4 && !load(p + 12) && bytes == size_t(n) * 4) {
            bool has_native = false;
            for (unsigned i = 0; i < n; ++i)
                if (load(payload + 4 * i) == gnome) has_native = true;
            convert(has_native ? gnome : uris);
        } else
            convert(uris);
        return {};
    }
    if (!incremental && p[1] == 32 && load(p + 8) == incr && n == 1 && bytes == 4 &&
        !load(p + 12)) {
        if (load(payload) > Exchange::limit) return {PasteFailed};
        c.received.reset();
        incremental = true;
        wanted = goal;
        deadline = now() + 3000;
        return {};
    }
    if (p[1] != 8 || load(p + 8) != goal || load(p + 12) || n > Exchange::limit ||
        pad(n) != bytes) {
        incremental = false;
        return {PasteFailed};
    }
    if (!incremental) c.received.reset();
    if (n) c.received.add(View(reinterpret_cast<char *>(payload), n));
    if (incremental && n && c.received.good) {
        wanted = goal;
        deadline = now() + 3000;
        return {};
    }
    incremental = false;
    return {c.received.empty() ? PasteFailed : Received};
}
} // namespace files
