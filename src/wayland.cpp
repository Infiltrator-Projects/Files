// SPDX-License-Identifier: GPL-3.0-or-later
#include "surface.hpp"
#include "descriptor.hpp"

namespace files {
using namespace os;
namespace {
constexpr View file_mime = "text/uri-list", native_mime = "x-special/gnome-copied-files";
struct Packet {
    U32 words[16384];
    unsigned size{};
    View string(unsigned at) const {
        if (at >= size || !words[at] || words[at] > 4 * (size - at - 1)) return {};
        auto bytes = reinterpret_cast<const char *>(words + at + 1);
        if (bytes[words[at] - 1]) return {};
        return {bytes, words[at] - 1};
    }
};
bool read_part(int fd, void *buffer, size_t size, Fd &descriptor) {
    while (size) {
        Poll poll{fd, 1, 0};
        if (wait(&poll, 1, 1500) <= 0) return false;
        long rc = exchange_fd(fd, buffer, size, descriptor, false);
        if (rc == -EINTR) continue;
        if (rc <= 0) return false;
        buffer = static_cast<Byte *>(buffer) + rc;
        size -= rc;
    }
    return true;
}
} // namespace
U32 Wayland::allocate() { return free_count ? available[--free_count] : id_next++; }
bool Wayland::message(U32 object, U32 opcode, const U32 *args, unsigned count, Fd *fd) {
    if (failed || !object || count > 256) return false;
    U32 data[258]{object, ((count + 2) << 18) | opcode};
    if (count) __builtin_memcpy(data + 2, args, count * 4);
    size_t total = (count + 2) * 4;
    auto bytes = reinterpret_cast<Byte *>(data);
    while (total) {
        auto n = fd ? exchange_fd(socket.n, bytes, total, *fd, true)
                    : sys(__NR_sendto, socket.n, bytes, total, 0x4000, nullptr, 0);
        if (n == -EINTR) continue;
        if (n <= 0) {
            failed = true;
            return false;
        }
        fd = nullptr;
        total -= n;
        bytes += n;
    }
    return true;
}
bool Wayland::string(U32 object, U32 opcode, View value, Fd *fd) {
    U32 data[128]{};
    if (value.size() > 500) return false;
    data[0] = value.size() + 1;
    __builtin_memcpy(data + 1, value.data(), value.size());
    return message(object, opcode, data, 1 + (data[0] + 3) / 4, fd);
}
bool Wayland::open(Surface &screen, Exchange &exchange) {
    auto display = env("WAYLAND_DISPLAY");
    auto runtime = env("XDG_RUNTIME_DIR");
    if (!display.starts_with('/') && (!runtime.starts_with('/') || !leaf(display))) return false;
    auto path = display.starts_with('/') ? Path(display) : join(runtime, display);
    struct Address {
        U16 family;
        char name[108];
    } address{1, {}};
    if (path.empty() || path.used >= sizeof address.name || !fonts.open({}, 21)) return false;
    __builtin_memcpy(address.name, path.c(), path.used);
    socket.reset(sys(__NR_socket, 1, 1 | O_CLOEXEC, 0));
    if (!socket || sys(__NR_connect, socket.n, &address, path.used + 3)) return false;
    clip = &exchange;
    cw = max(8, fonts.width);
    ch = max(24, fonts.height);
    registry = allocate();
    sync = allocate();
    if (!send(1, 1, registry) || !send(1, 0, sync)) return false;
    auto until = now() + 3000;
    while (!initial && !failed && now() < until) read_event(100, screen);
    if (!initial || !compositor || !shm || !shell || failed) return false;
    if (manager && seat) {
        device = allocate();
        send(manager, 1, device, seat);
    }
    surface = allocate();
    xdg = allocate();
    toplevel = allocate();
    send(compositor, 0, surface);
    send(shell, 2, xdg, surface);
    send(xdg, 1, toplevel);
    string(toplevel, 2, "Files");
    string(toplevel, 3, "au.com.infiltrator.files");
    send(toplevel, 8, 360, 240);
    send(surface, 6);
    while (!configured && !failed && now() < until) read_event(100, screen);
    if (!configured || failed) return false;
    screen.graphical = true;
    screen.native_wayland = true;
    screen.resize(w / cw, h / ch);
    exchange.enabled = true;
    native = true;
    return true;
}
void Wayland::restore(Workspace &state) {
    workspace = &state;
    if (state.window_width && state.window_height && !maximized) {
        next_w = state.window_width;
        next_h = state.window_height;
        dirty = true;
    }
    if (state.maximized) send(toplevel, 9);
}
bool Wayland::buffer(Slot &slot, int width, int height, bool alpha) {
    if (slot.busy || width < 1 || height < 1 || width > 8192 || height > 8192) return false;
    if (slot.id && slot.width == width && slot.height == height) return true;
    if (slot.id) send(slot.id, 0);
    slot.memory.release();
    size_t bytes = size_t(width) * height * 4;
    Fd fd(sys(__NR_memfd_create, "Files-Wayland", 1));
    if (!fd || sys(__NR_ftruncate, fd.n, bytes)) return false;
    auto ptr = sys(__NR_mmap, 0, bytes, 3, 1, fd.n, 0);
    if (ptr < 0) return false;
    slot.memory.p = reinterpret_cast<Byte *>(ptr);
    slot.memory.size = bytes;
    slot.width = width;
    slot.height = height;
    U32 pool = allocate();
    slot.id = allocate();
    U32 args[]{pool, U32(bytes)};
    return message(shm, 0, args, 2, &fd) &&
           send(pool, 0, slot.id, 0, width, height, width * 4, alpha ? 0 : 1) && send(pool, 1);
}
void Wayland::cursor_image(U32 serial) {
    if (!cursor) {
        cursor = allocate();
        send(compositor, 0, cursor);
        if (!buffer(arrow, 20, 24, true)) return;
        auto pixels = reinterpret_cast<U32 *>(arrow.memory.p);
        for (int y = 0; y < 21; ++y)
            for (int x = 0; x < 17; ++x) {
                if (y <= 16 && 2 * x <= y * 2 && (x < 6 || y < 13))
                    pixels[y * 20 + x] =
                        (!x || x == y || y == 12 || y == 16) ? 0xff171717 : 0xffffffff;
                if (y > 10 && x >= y / 2 - 1 && x <= y / 2 + 2)
                    pixels[y * 20 + x] =
                        (x == y / 2 - 1 || x == y / 2 + 2) ? 0xff171717 : 0xffffffff;
            }
        send(cursor, 1, arrow.id, 0, 0);
        send(cursor, 2, 0, 0, 20, 24);
        send(cursor, 6);
    }
    send(pointer, 0, serial, cursor, 0, 0);
}
bool Wayland::render(const Surface &screen) {
    Slot *slot = !slots[0].busy ? &slots[0] : !slots[1].busy ? &slots[1] : nullptr;
    if (!slot) {
        dirty = true;
        return !failed;
    }
    if (!buffer(*slot, w, h)) return false;
    auto pixels = reinterpret_cast<U32 *>(slot->memory.p);
    auto ground = screen.paper(Paint::Body);
    for (int i = 0; i < w * h; ++i) pixels[i] = ground;
    for (int y = 0; y < screen.h && y * ch < h; ++y)
        for (int x = 0; x < screen.w && x * cw < w; ++x) {
            auto &cell = screen.grid[y][x];
            auto role = cell.paint;
            unsigned face = role == Paint::Heading && y == 1 && x < 7
                                ? 2
                                : role == Paint::Heading || role == Paint::Bar ||
                                      role == Paint::Tab || role == Paint::Focus;
            auto mask = fonts.mask(cell.glyph(), face);
            U32 fg = screen.ink(role), bg = screen.paper(role);
            for (int j = 0; j < ch && y * ch + j < h; ++j) {
                auto dst = pixels + (y * ch + j) * w + x * cw;
                int dy = j - (ch - fonts.height) / 2;
                for (int i = 0; i < cw && x * cw + i < w; ++i) {
                    int dx = i - (cw - fonts.width) / 2;
                    unsigned a = mask && dx >= 0 && dy >= 0 && dx < fonts.width && dy < fonts.height
                                     ? mask[dy * fonts.width + dx]
                                     : 0;
                    if (!a)
                        dst[i] = bg;
                    else {
                        U32 colour = 0;
                        for (unsigned bit = 0; bit <= 16; bit += 8)
                            colour |=
                                ((((fg >> bit) & 255) * a + ((bg >> bit) & 255) * (16 - a) + 8) /
                                 16)
                                << bit;
                        dst[i] = colour;
                    }
                }
            }
        }
    for (unsigned i = 0; i < screen.used; ++i) {
        auto &item = screen.pictures[i];
        auto &src = *item.image;
        int width = item.w * cw, height = item.h * ch;
        if (width * src.height > height * src.width)
            width = max(1, int(height * src.width / src.height));
        else
            height = max(1, int(width * src.height / src.width));
        int left = item.x * cw + (item.w * cw - width) / 2,
            top = item.y * ch + (item.h * ch - height) / 2;
        for (int y = 0; y < height && y + top < h; ++y)
            for (int x = 0; x < width && x + left < w; ++x)
                pixels[(top + y) * w + left + x] =
                    src.pixels[(y * src.height / height) * src.width + x * src.width / width];
    }
    slot->busy = true;
    dirty = false;
    return send(surface, 1, slot->id, 0, 0) && send(surface, 2, 0, 0, w, h) && send(surface, 6);
}
Event Wayland::key(unsigned code) {
    int value = 0;
    if (code >= 59 && code <= 68)
        value = F1 + int(code - 59);
    else if (code == 87 || code == 88)
        value = code == 87 ? F11 : F12;
    else
        switch (code) {
        case 1:
            value = Esc;
            break;
        case 14:
            value = Back;
            break;
        case 15:
            value = TabKey;
            break;
        case 28:
        case 96:
            value = Enter;
            break;
        case 102:
            value = Home;
            break;
        case 103:
            value = Up;
            break;
        case 104:
            value = PgUp;
            break;
        case 105:
            value = Left;
            break;
        case 106:
            value = Right;
            break;
        case 107:
            value = End;
            break;
        case 108:
            value = Down;
            break;
        case 109:
            value = PgDown;
            break;
        case 110:
            value = Insert;
            break;
        case 111:
            value = DeleteKey;
            break;
        default:
            break;
        }
    if (value) return {value | modifiers};
    constexpr View normal = "  1234567890-=  qwertyuiop[]  asdfghjkl;'\x60 \\zxcvbnm,./ *  ";
    constexpr View upper = "  !@#$%^&*()_+  QWERTYUIOP{}  ASDFGHJKL:\"~ |ZXCVBNM<>? *  ";
    if (code >= normal.size() || code < 2 || (normal[code] == ' ' && code != 57)) return {};
    char unshift = normal[code], shifted = upper[code];
    if (modifiers & (alt | control)) return {int(unshift) | modifiers};
    bool use_shift = bool(modifiers & shift) ^ (caps && unshift >= 'a' && unshift <= 'z');
    return {int(use_shift ? shifted : unshift)};
}
void Wayland::clipboard() {
    auto &c = *clip;
    if (!device) {
        c.owned = c.publish;
        c.release = c.publish = false;
        return;
    }
    if ((c.publish || c.release) && input_serial) {
        if (source) {
            send(source, 1);
            source = 0;
        }
        if (c.publish) {
            source = allocate();
            send(manager, 0, source);
            string(source, 0, "text/plain;charset=utf-8");
            string(source, 0, "text/plain");
            if (c.sending_files) {
                string(source, 0, file_mime);
                string(source, 0, native_mime);
            }
        }
        send(device, 1, source, input_serial);
        c.owned = c.publish;
        c.release = c.publish = false;
    }
}
Event Wayland::next(int timeout, Surface &screen) {
    if (failed) return {Close};
    if (dirty && next_w > 0 && next_h > 0) {
        w = next_w;
        h = next_h;
        next_w = next_h = 0;
        send(xdg, 3, 0, 0, w, h);
        screen.resize(w / cw, h / ch);
        return {Redraw};
    }
    clipboard();
    if (clip->request) {
        clip->request = false;
        int pipes[2];
        if (!device || !selection || (!clip->text_request && !has_uri && !has_gnome) ||
            sys(__NR_pipe2, pipes, O_CLOEXEC))
            return {PasteFailed};
        transfer.reset(pipes[0]);
        Fd sink(pipes[1]);
        if (sys(__NR_fcntl, transfer.n, F_SETFL, O_NONBLOCK) ||
            !string(selection, 1,
                    clip->text_request ? View("text/plain;charset=utf-8")
                    : has_gnome        ? native_mime
                                       : file_mime,
                    &sink)) {
            transfer.reset();
            return {PasteFailed};
        }
        paste_timeout = now() + 3000;
        clip->received.reset();
    }
    if (transfer) {
        char part_data[8192];
        for (;;) {
            auto n = read(transfer.n, part_data, sizeof part_data);
            if (n == -EAGAIN && now() < paste_timeout) break;
            if (n <= 0) {
                transfer.reset();
                return {n || clip->received.empty() ? PasteFailed : Received};
            }
            if (!clip->received.add(View(part_data, n)).good) {
                transfer.reset();
                return {PasteFailed};
            }
        }
    }
    return read_event(timeout, screen);
}
Event Wayland::read_event(int timeout, Surface &screen) {
    Poll poll{socket.n, 1, 0};
    if (wait(&poll, 1, timeout) <= 0) return {};
    Packet packet;
    auto data = packet.words;
    auto stop = [&]() {
        failed = true;
        return Event{Close};
    };
    if (!read_part(socket.n, data, 8, incoming)) return stop();
    auto id = data[0], op = data[1] & 65535, bytes = data[1] >> 16;
    if (bytes < 8 || bytes % 4 || !read_part(socket.n, data + 2, bytes - 8, incoming))
        return stop();
    packet.size = bytes / 4;
    auto get = [&](unsigned n) { return n + 2 < packet.size ? data[n + 2] : 0u; };
    if (id == 1) {
        if (!op) return stop();
        if (op == 1 && free_count < 128 && get(0) > 1 && get(0) < id_next)
            available[free_count++] = get(0);
    } else if (id == registry && op == 0) {
        auto name = packet.string(3);
        auto bind = [&](U32 &object, U32 version) {
            if (object || name.empty() || name.size() > 64) return;
            object = allocate();
            U32 args[22]{get(0), U32(name.size() + 1)};
            __builtin_memcpy(args + 2, name.data(), name.size());
            unsigned n = 2 + (args[1] + 3) / 4;
            args[n] = min(version, get(n));
            args[n + 1] = object;
            message(registry, 0, args, n + 2);
        };
        if (name == "wl_compositor")
            bind(compositor, 3);
        else if (name == "wl_shm")
            bind(shm, 1);
        else if (name == "wl_seat")
            bind(seat, 4);
        else if (name == "xdg_wm_base")
            bind(shell, 1);
        else if (name == "wl_data_device_manager")
            bind(manager, 1);
    } else if (id == sync && !op) {
        initial = true;
        sync = 0;
    } else if (id == shell && !op)
        send(shell, 3, get(0));
    else if (id == toplevel) {
        if (op == 1) return stop();
        if (op == 0) {
            next_w = int(get(0));
            next_h = int(get(1));
            maximized = false;
            if (next_w < 0 || next_h < 0 || next_w > 8192 || next_h > 8192 || get(2) > bytes - 8 ||
                get(2) % 4)
                return stop();
            for (unsigned i = 0; i < get(2) / 4; ++i) maximized |= get(i + 3) == 1;
        }
    } else if (id == xdg && !op) {
        send(xdg, 4, get(0));
        if (next_w > 0 && next_h > 0) {
            w = next_w;
            h = next_h;
        } else if (workspace && !maximized && workspace->window_width) {
            w = workspace->window_width;
            h = workspace->window_height;
        }
        next_w = next_h = 0;
        configured = true;
        if (workspace) {
            workspace->maximized = maximized;
            if (!maximized && w >= 240 && h >= 160) {
                workspace->window_width = w;
                workspace->window_height = h;
            }
        }
        screen.resize(w / cw, h / ch);
        return {Redraw};
    } else if (id == seat && !op) {
        if ((get(0) & 1) && !pointer) {
            pointer = allocate();
            send(seat, 0, pointer);
        }
        if ((get(0) & 2) && !keyboard) {
            keyboard = allocate();
            send(seat, 1, keyboard);
        }
    } else if (id == keyboard) {
        if (!op) incoming.reset();
        if (op == 1 || op == 2) {
            screen.active = op == 1;
            modifiers = 0;
            return {Redraw};
        }
        if (op == 4) {
            U32 mods = get(1) | get(2);
            modifiers =
                ((mods & 1) ? shift : 0) | ((mods & 4) ? control : 0) | ((mods & 8) ? alt : 0);
            caps = get(3) & 2;
        }
        if (op == 3 && get(3)) {
            input_serial = get(0);
            return key(get(2));
        }
    } else if (id == pointer) {
        if (op == 0 || op == 2) {
            px = int(get(op ? 1 : 2)) / 256;
            py = int(get(op ? 2 : 3)) / 256;
            if (!op) {
                cursor_image(get(0));
                return {};
            }
            return {Motion | modifiers, px / cw, py / ch};
        }
        if (op == 3) {
            input_serial = get(0);
            int button = get(2) == 272   ? 1
                         : get(2) == 273 ? 3
                         : get(2) == 274 ? 2
                         : get(2) == 275 ? 8
                         : get(2) == 276 ? 9
                                         : 0;
            if (!button) return {};
            if (get(3) && button == 1 && py < ch) {
                if (px > w - 3 * cw) return {Close};
                if (px > w - 7 * cw) {
                    send(toplevel, maximized ? 10 : 9);
                    return {};
                }
                send(toplevel, 5, seat, input_serial);
                return {};
            }
            if (get(3) && button == 1 && (px >= w - 5 || py >= h - 5)) {
                send(toplevel, 6, seat, input_serial,
                     (px >= w - 5 ? 8 : 0) | (py >= h - 5 ? 2 : 0));
                return {};
            }
            return {(get(3) ? Click : Release) | modifiers, px / cw, py / ch, button};
        }
        if (op == 4 && !get(1) && get(2))
            return {int(get(2)) < 0 ? WheelUp : WheelDown, px / cw, py / ch};
    } else if (id == device) {
        if (op == 0) {
            offer = get(0);
            has_uri = has_gnome = false;
        }
        if (op == 5) {
            if (selection && selection != get(0)) send(selection, 2);
            selection = get(0);
            clip->owned = source && clip->owned;
        }
        if (op == 1 || op == 4) {
            if (offer && offer != selection) {
                send(offer, 2);
                offer = 0;
            }
        }
    } else if (id == offer && op == 0) {
        auto mime = packet.string(2);
        has_uri |= mime == file_mime;
        has_gnome |= mime == native_mime;
    } else if (id == source) {
        if (op == 1 && incoming) {
            auto mime = packet.string(2);
            View data_bytes = mime == native_mime ? clip->gnome.view()
                              : mime == file_mime ? clip->paths.view()
                                                  : clip->plain.view();
            if (!data_bytes.empty()) {
                sys(__NR_fcntl, incoming.n, F_SETFL, O_NONBLOCK);
                auto until = now() + 1000;
                while (!data_bytes.empty() && now() < until) {
                    auto rc = sys(__NR_write, incoming.n, data_bytes.data(), data_bytes.size());
                    if (rc == -EAGAIN) {
                        Poll p{incoming.n, 4, 0};
                        wait(&p, 1, 10);
                        continue;
                    }
                    if (rc <= 0) break;
                    data_bytes.remove_prefix(size_t(rc));
                }
            }
            incoming.reset();
        }
        if (op == 2) {
            send(source, 1);
            source = 0;
            clip->owned = false;
        }
    } else {
        for (auto &slot : slots)
            if (slot.id == id && !op) {
                slot.busy = false;
                if (dirty) return {Redraw};
            }
    }
    return {};
}
} // namespace files
