// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include <cstdio>
#include <cstdlib>
#include <new>
// Hosted test and PGO harness only. This object never enters /Programs/files.
extern "C" {
[[gnu::used, gnu::externally_visible]] uintptr_t __stack_chk_guard = 0x5a531a71u;
}
char **files::os::environment;
int run(int, char **);
namespace {
using namespace files;
void expect(bool value, const char *why) {
    if (!value) {
        std::fprintf(stderr, "Failed: %s\n", why);
        std::exit(1);
    }
}
void settle(Browser &app) {
    U64 end = os::now() + 15000;
    while (app.lists[0].loading || app.lists[1].loading || app.worker) {
        app.poll();
        expect(os::now() < end, "background operation timeout");
        os::wait(nullptr, 0, 2);
    }
    app.paint();
}
void enter(Browser &app, View value) {
    for (auto c : value)
        app.input_event({Byte(c)});
    app.input_event({Enter});
    settle(app);
}
int interaction(int argc, char **argv) {
    os::Map memory(sizeof(Browser));
    expect(memory.p != nullptr, "browser allocation");
    auto &app = *::new (memory.p) Browser{};
    app.init(argc, argv, 2, false);
    settle(app);
    auto cwd = os::cwd();
    auto location = join(cwd, "source");
    expect(app.path() == location.view(), "initial path");
    auto press = [&](int k) {
        app.input_event({k});
        settle(app);
    };
    press(F7);
    enter(app, "alpha");
    expect(app.list().select("alpha"), "new folder selected");
    press(Enter);
    expect(app.path() == join(location, "alpha").view(), "open");
    press(meta(Left));
    expect(app.path() == location.view() && app.list().name(app.list().cursor) == "alpha",
           "history selection");
    press(meta(Right));
    press(Back);
    press(ctrl('n'));
    enter(app, "item10");
    press(ctrl('n'));
    enter(app, "item2");
    expect(app.list().name(1) == "item2", "natural numeric filename order");
    press(ctrl('5'));
    press(ctrl('2'));
    press(ctrl('3'));
    press(ctrl('1'));
    expect(app.list().select("item10"), "sorted selection");
    press(F2);
    press(ctrl('u'));
    enter(app, "newname");
    expect(app.list().select("newname") && app.list().select("item2"), "rename after sort");
    press(ctrl('c'));
    press(F9);
    press(TabKey);
    expect(app.tab().active == 1, "split view focus");
    expect(app.list().select("alpha"), "folder in second pane");
    press(Enter);
    press(ctrl('v'));
    expect(app.list().select("item2"), "paste on opposite side");
    press(ctrl('v'));
    expect(app.dialog == Dialog::Conflict, "explicit conflict");
    press('k');
    expect(app.list().select("item2 (copy)"), "keep both");
    press(F8);
    press(Esc);
    expect(app.list().select("item2 (copy)"), "cancel before trash");
    press(F3);
    expect(app.dialog == Dialog::Preview, "preview");
    press(Esc);
    press(ctrl('d'));
    press(ctrl('t'));
    press(ctrl('w'));
    press(F4);
    enter(app, "*copy*");
    expect(app.list().size == 1, "filtered result");
    press(Enter);
    expect(!app.pane().recursive && app.list().name(app.list().cursor) == "item2 (copy)",
           "reveal hit");
    press(F10);
    press(F10);
    press(F12);
    press(Esc);
    press(F1);
    press(Esc);
    app.save_view();
    expect(app.state.store(), "atomic session");
    os::Map other(sizeof(Workspace));
    expect(other.p, "workspace allocation");
    auto &restored = *::new (other.p) Workspace{};
    expect(restored.restore() && restored.tab().split && restored.tab().active == 1 &&
               restored.pinned == 1 && restored.pane().history.path() == app.path(),
           "session round trip");
    app.~Browser();
    std::puts(
        "Passed workspace, selection, alerts, split panes, journalled paste and session restoration");
    return 0;
}
} // namespace
int main(int argc, char **argv, char **env) {
    files::os::environment = env;
    if (argc == 3 && files::View(argv[1]) == "--qualify") return interaction(argc, argv);
    return run(argc, argv);
}
