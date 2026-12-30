// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include "access.hpp"

namespace files {
using namespace os;
namespace {
// Each connection owns a top-level window, event stream and transfer engine.
// Only the browsing state of the chosen tab is moved between windows.
struct Window {
    Browser app;
    Display display;
    Access access;
    bool present(bool terminal) {
        auto &screen = app.screen;
        if (!display.open(terminal, screen, app.exchange, access.spoken)) return false;
        screen.theme =
            infiltratr_theme_resolve(InfiltratrThemeMode(0), env("COLORFGBG").ends_with(";0"));
        for (int y = 0; y < screen.h; ++y) screen.bar(0, y, screen.w, Paint::Body);
        screen.draw(2, 1, "FILES", Paint::Heading);
        screen.draw(2, 3, "Opening workspace...", Paint::Muted);
        return access.spoken || display.render(screen);
    }
};

struct Windows {
    static constexpr unsigned limit = 8;
    Map buffers[limit];
    Window *rows[limit]{};
    bool independent{};

    void discard(unsigned i) {
        rows[i]->~Window();
        rows[i] = nullptr;
        buffers[i].release();
    }
    Window *create(unsigned i, bool tty, bool snapshot, bool spoken = false) {
        if (i >= limit || rows[i] || !buffers[i].get(sizeof(Window))) return nullptr;
        rows[i] = ::new (buffers[i].p) Window{};
        rows[i]->access.spoken = spoken;
        if (!snapshot && !rows[i]->present(tty)) discard(i);
        return rows[i];
    }
    void route(unsigned from, Window *destination = nullptr) {
        Browser &sender = rows[from]->app;
        auto path = sender.target_window;
        sender.target_window.reset();
        bool move = sender.transfer_tab;
        sender.transfer_tab = false;
        if (!path.good || (!path.view().starts_with('/') && !valid_remote(path))) {
            sender.notice("Select a valid folder.");
            return;
        }
        Browser *receiver = nullptr;
        if (move) {
            for (unsigned n = 1; n < limit; n++) {
                auto peer = rows[(from + n) % limit];
                if (!peer || !peer->app.running || (destination && peer != destination)) continue;
                auto &candidate = peer->app;
                if (candidate.dialog != Dialog::None || candidate.worker || candidate.waiting ||
                    candidate.state.count >= Workspace::limit || candidate.awaiting_paste)
                    continue;
                receiver = &candidate;
                break;
            }
            if (!receiver && (destination || sender.state.count == 1)) {
                sender.notice("Open another tab or an available window first.");
                return;
            }
        }
        // Do not remove the sending tab until its destination is live.
        if (receiver) {
            receiver->save_view();
            auto &s = receiver->state;
            s.tabs[s.count] = sender.tab();
            s.active = s.count++;
            receiver->refresh(true);
        } else {
            unsigned slot = 0;
            while (slot < limit && rows[slot]) ++slot;
            auto window = create(slot, false, false);
            if (!window) {
                sender.notice(slot == limit ? "Eight windows are already open."
                                            : "Cannot open a new window.");
                return;
            }
            receiver = &window->app;
            receiver->secondary = true;
            auto &s = receiver->state;
            s = sender.state;
            while (s.count) s.tabs[--s.count] = {};
            s.active = 0;
            if (move) {
                s.tabs[0] = sender.tab();
                s.count = 1;
            } else if (!s.add(path)) {
                discard(slot);
                sender.notice("Cannot open this folder in a window.");
                return;
            }
            if (!move && !sender.target_focus.empty())
                s.pane().history.visits[0].refocus(sender.target_focus);
            receiver->init(0, nullptr, 0, false);
        }
        if (move) {
            for (unsigned i = 0; i <= unsigned(sender.tab().split); ++i) {
                auto &a = sender.lists[i];
                auto &b = receiver->lists[i];
                if (a.marked() && a.catalogue) {
                    auto &pane = receiver->tab().panes[i];
                    b.start(pane.history.path(), pane.filter, receiver->state.options,
                            pane.recursive, receiver->monitor.n, &pane.scope, a.catalogue);
                }
            }
            sender.close_tab();
            receiver->schedule();
            receiver->notice("Tab moved here.");
            sender.notice("Tab moved to another window.");
        }
    }
    void finish(unsigned i) {
        auto &app = rows[i]->app;
        app.save_view();
        if (!app.secondary) {
            Browser *next = nullptr;
            for (auto peer : rows)
                if (peer && peer != rows[i] && peer->app.running) {
                    next = &peer->app;
                    break;
                }
            if (next) {
                next->secondary = false;
                next->schedule();
            } else if (!independent)
                (void)app.state.store(&app.volumes);
        }
        discard(i);
    }
    void drop(unsigned index, const Event &event) {
        Window &from = *rows[index];
        auto &source = from.app;
        bool tab = source.down == tab_hit + int(source.state.active) &&
                   source.dialog == Dialog::None && !source.worker;
        bool active = source.down >= row_hit && source.down < crumb_hit &&
                      source.dialog == Dialog::None && !source.worker;
        source.down = 0;
        source.band = source.dragging = source.deferred = false;
        source.last_click = 0;
        if (tab) {
            for (auto *peer : rows) {
                if (!peer || peer == &from || !peer->display.represents(event.scalar)) continue;
                source.request_window(source.path(), true);
                if (!source.target_window.empty()) route(index, peer);
                return;
            }
            source.notice("Drop on an available Files window.");
            return;
        }
        if (!active) return;
        for (auto *peer : rows) {
            if (!peer || peer == &from || !peer->display.represents(event.scalar)) continue;
            auto &target = peer->app;
            auto &l = target.list();
            if (!target.running || target.dialog != Dialog::None || target.pane().recursive ||
                l.loading || l.error || !l.catalogue || !l.catalogue->directory_id.st_ino)
                break;
            auto op = drop_operation(event.key);
            if (!source.gather(source.work, op)) return;
            auto &job = source.work;
            if (op == Op::SymLink && job.count != 1) {
                source.notice("Select one item to link.");
                return;
            }
            job.bound = true;
            job.directory = l.catalogue->directory_id;
            job.destination = op == Op::SymLink ? join(target.path(), base(job.items[0].path))
                                                : Path(target.path());
            if (job.destination.empty()) break;
            source.transfer_prompt();
            source.redraw = true;
            return;
        }
        if (event.scalar && source.gather(source.work, Op::Copy)) {
            Text<Exchange::limit + 1> paths;
            for (unsigned i = 0; i < source.work.count; ++i) {
                auto uri = file_uri(source.work.items[i].path);
                if (!uri.good || uri.empty()) {
                    paths.reset();
                    break;
                }
                paths.add(uri).add("\r\n");
            }
            if (from.display.offer(event.scalar, paths)) return;
        }
        source.notice("Drop on an available Files window.");
    }
    void receive_tab(Window &target) {
        auto &token = target.display.native_transport().accepted_token;
        if (token.empty()) return;
        for (unsigned i = 0; i < limit; ++i) {
            auto *peer = rows[i];
            if (!peer) continue;
            auto &transport = peer->display.native_transport();
            if (!transport.drag_source || transport.drag_token.view() != token.view()) continue;
            auto &sender = peer->app;
            bool eligible = peer != &target && sender.running && sender.dialog == Dialog::None &&
                            sender.down == tab_hit + int(sender.state.active) && sender.dragging;
            transport.finish_tab_drag();
            sender.down = 0;
            sender.dragging = false;
            if (eligible) {
                sender.request_window(sender.path(), true);
                if (!sender.target_window.empty()) route(i, &target);
            }
            break;
        }
        token.reset();
    }
    void share_preferences(Browser &app, unsigned pins, unsigned views) {
        auto &from = app.state;
        if (pins == from.pins_changed && views == from.views_changed) return;
        for (auto peer : rows) {
            if (!peer || &peer->app == &app || !peer->app.running) continue;
            auto &to = peer->app.state;
            if (pins != from.pins_changed) {
                // Do not apply an in-progress label edit to a different pin.
                if (peer->app.dialog == Dialog::Label || peer->app.dialog == Dialog::Bookmark) {
                    auto &which = peer->app.edited_pin;
                    unsigned found = 0;
                    while (found < from.pinned && which < to.pinned &&
                           to.bookmarks[which].view() != from.bookmarks[found].view())
                        ++found;
                    if (found == from.pinned || which >= to.pinned)
                        peer->app.dismiss();
                    else
                        which = found;
                }
                if (peer->app.down >= pin_hit && peer->app.down < pin_hit + 128) peer->app.down = 0;
                to.pinned = from.pinned;
                for (unsigned i = 0; i < to.pinned; ++i) {
                    to.bookmarks[i] = from.bookmarks[i];
                    to.labels[i] = from.labels[i];
                    to.pinned_ids[i] = from.pinned_ids[i];
                }
                peer->app.redraw = true;
            }
            if (views != from.views_changed) {
                to.remembered = from.remembered;
                for (unsigned i = 0; i < to.remembered; ++i) to.views[i] = from.views[i];
            }
            peer->app.schedule();
        }
    }
    void run() {
        for (;;) {
            Poll descriptors[limit]{};
            unsigned count = 0;
            bool active = false;
            int delay = 100;
            for (unsigned i = 0; i < limit; ++i) {
                if (!rows[i]) continue;
                auto &window = *rows[i];
                auto &app = window.app;
                app.poll();
                if (app.running && app.redraw) {
                    app.paint();
                    window.display.native_transport().update_input(app);
                    if (window.access.spoken || app.screen.graphical) window.access.publish(app);
                    if (!window.access.spoken && !window.display.render(app.screen))
                        app.running = false;
                }
                if (app.running) {
                    app.exchange.allow_drop = app.dialog == Dialog::None && !app.worker &&
                                              !app.pane().recursive && !app.list().loading &&
                                              !app.list().error && !app.awaiting_paste &&
                                              !app.probe.pid;
                    auto event = window.display.next(0, app.screen);
                    if (event.key) {
                        auto pins = app.state.pins_changed, views = app.state.views_changed;
                        if (event.key == Composition)
                            window.display.native_transport().apply_input(app);
                        else if ((event.key & 65535) == WindowDrop)
                            drop(i, event);
                        else if (event.key == WaylandTabDrop)
                            receive_tab(window);
                        else {
                            app.input_event(event);
                            if ((event.key & 65535) == Motion && app.dragging &&
                                app.down == tab_hit + int(app.state.active) && !app.worker &&
                                !app.waiting)
                                window.display.native_transport().begin_tab_drag();
                        }
                        share_preferences(app, pins, views);
                        delay = 0;
                    }
                    if (!app.target_window.empty()) route(i);
                }
                if (!app.running && !app.worker) {
                    finish(i);
                    continue;
                }
                active = true;
                if (window.display.native_transport().repeat_code) delay = min(delay, 10);
                if (window.display.native_transport().transfer ||
                    window.display.native_transport().outgoing)
                    delay = min(delay, 2);
                if (app.running) descriptors[count++] = {window.display.descriptor(), 1, 0};
                if (app.lists[0].loading || app.lists[1].loading || app.images.pid ||
                    app.probe.pid || app.worker)
                    delay = min(delay, 12);
            }
            if (!active) return;
            if (delay) wait(descriptors, count, delay);
        }
    }
};
} // namespace
int desktop(int argc, char **argv) {
    bool spoken = argc > 1 && View(argv[1]) == "--accessible";
    bool tree = argc > 1 && View(argv[1]) == "--accessibility-tree";
    bool tty = spoken || (argc > 1 && View(argv[1]) == "--terminal");
    bool snapshot = tree || (argc > 1 && View(argv[1]) == "--snapshot");
    Windows windows;
    windows.independent = argc > 1 && View(argv[1]) == "--window";
    auto root = windows.create(0, tty, snapshot, spoken);
    if (!root) {
        print("Cannot create the Files window. Check memory and local Wayland, X11 or terminal "
              "access.\n",
              2);
        return 1;
    }
    auto &app = root->app;
    app.secondary = windows.independent;
    app.init(argc, argv, (tty || snapshot || app.secondary) ? 2 : 1, snapshot);
    if (!snapshot) root->display.restore_geometry(app.state);
    if (snapshot) {
        while (app.list().loading) {
            app.poll();
            wait(nullptr, 0, 2);
        }
        app.paint();
        if (tree) {
            Map data(sizeof(Tree));
            if (!data.p) return 1;
            auto &out = *::new (data.p) Tree{};
            out.read(app);
            out.dump();
        } else
            app.screen.dump();
        int rc = app.list().error ? 1 : 0;
        windows.discard(0);
        return rc;
    }
    windows.run();
    return 0;
}
} // namespace files
