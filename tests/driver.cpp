// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include "access.hpp"
#include <cstdio>
#include <cstdlib>
#include <new>
#include <linux/filter.h>
#include <linux/seccomp.h>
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
    while (app.lists[0].loading || app.lists[1].loading || app.worker || app.probe.pid) {
        app.poll();
        expect(os::now() < end, "background operation timeout");
        os::wait(nullptr, 0, 2);
    }
    app.paint();
}
void enter(Browser &app, View value) {
    for (auto c : value) app.input_event({Byte(c)});
    app.input_event({Enter});
    settle(app);
}
int interaction(int argc, char **argv) {
    os::Map memory(sizeof(Browser));
    expect(memory.p != nullptr, "browser allocation");
    auto &app = *::new (memory.p) Browser{};
    app.init(argc, argv, 2, false);
    settle(app);
    {
        auto config = join(os::config_home(), "infiltrator");
        expect(os::private_dir(config), "policy directory");
        auto path = join(config, "presentation.conf");
        auto apply = [&](View record, bool expected) {
            auto fd = os::open(path, O_CREAT | O_TRUNC | O_WRONLY);
            expect(fd && os::print(record, fd.n), "write independent preference fixture");
            fd.reset();
            app.system_policy.next = 0;
            auto until = os::now() + 6000;
            do {
                app.poll();
                os::wait(nullptr, 0, 4);
                expect(os::now() < until, "system policy update timeout");
            } while (app.system_policy.reader || app.system_policy.next == 0);
            expect(app.presentation.fallback != expected, "policy validation");
        };
        apply("version=3\nclock-mode=standard-24\ncalendar=gregorian\nshow-seconds=true\nlocation-"
              "configured=false\nlatitude=0.000000\nlongitude=0.000000\n",
              true);
        expect(app.presentation.policy.show_seconds &&
                   View(app.presentation.policy.clock_mode) == "standard-24",
               "live Settings policy");
        apply("version=3\nclock-mode=not-a-clock\n", false);
        expect(!os::sys(__NR_unlinkat, AT_FDCWD, path.c(), 0), "remove fixture");
        app.system_policy.next = 0;
        std::puts("Passed live System Settings V3 reload and malformed policy fallback");
    }
    expect(summary(1023).view() == "1023 B" && summary(1536).view() == "1.5 KiB" &&
               summary(1048576).view() == "1.0 MiB" && summary(~U64(0)).view() == "16.0 EiB",
           "Common scale and rounding");
    Presentation seasonal;
    seasonal.civil = true;
    seasonal.future = "AEST-10AEDT,M10.1.0,M4.1.0/3";
    expect(infiltratr_temporal_policy_v3_default(&seasonal.policy), "Common temporal defaults");
    expect(seasonal.show(1704067200).view() == "2024-01-01 11:00" &&
               seasonal.show(1719792000).view() == "2024-07-01 10:00",
           "Melbourne seasonal dates");
    long delta = 0;
    expect(seasonal_offset("AEST-10AEDT,M10.1.0,M4.1.0/3", 1704067200, delta) && delta == 39600,
           "southern summer");
    expect(seasonal_offset("AEST-10AEDT,M10.1.0,M4.1.0/3", 1719792000, delta) && delta == 36000,
           "southern winter");
    expect(seasonal_offset("EST5EDT,M3.2.0,M11.1.0", 1719792000, delta) && delta == -14400,
           "northern summer");
    expect(!seasonal_offset("EST5EDT,M0.2.0,M11.1.0", 1719792000, delta),
           "invalid zone transition");
    Volumes mounts;
    mounts.parse("8 2 0:90 / /mnt/Office\\040files rw - cifs //server/share rw");
    mounts.parse("9 2 0:97 / /media/test ro shared:22 - fuse.sshfs someone@host:/work rw");
    expect(mounts.count == 2 && mounts.rows[1].read_only && mounts.rows[0].remote, "volume flags");
    expect(mounts.local("smb://server/share/a%20b").view() == "/mnt/Office files/a b",
           "mounted SMB mapping");
    expect(mounts.local("sftp://host/work/file").view() == "/media/test/file",
           "mounted SFTP mapping");
    expect(mounts.local("smb://server/share/%2e%2e/escape").empty() &&
               mounts.local("smb://server/share/%2f").empty() &&
               mounts.local("sftp://someone@host/work/file").empty() &&
               mounts.local("smb://server/shares").empty(),
           "no credentials or traversal");
    mounts.parse("14 2 0:91 / /mnt/DAV rw - fuse.davfs https://vault/team rw");
    mounts.parse("15 2 0:92 / /mnt/Phone rw - fuse.jmtpfs jmtpfs rw,user_id=1000,group_id=1000");
    expect(mounts.uri("/mnt/Office files/a b#c").view() == "smb://server/share/a%20b%23c" &&
               mounts.uri("/media/test/file").view() == "sftp://host/work/file" &&
               mounts.local("davs://vault/team/two%20words").view() == "/mnt/DAV/two words" &&
               mounts.uri("/mnt/DAV/two words").view() == "davs://vault/team/two%20words" &&
               mounts.rows[3].removable && !mounts.rows[3].remote &&
               !valid_remote("smb://host/a/%2e%2e") && !valid_remote("sftp://host/a%2fb"),
           "credential-free URI round trips and mounted phone");
    // Change just the driver label. Neither a new name nor a misleading
    // old name may affect discovery, reconnection or transfer policy.
    mounts.parse("8 2 0:90 / /mnt/Office\\040files rw - new.driver //server/share rw");
    mounts.parse("9 2 0:97 / /media/test ro shared:22 - cifs someone@host:/work rw");
    mounts.parse("14 2 0:91 / /mnt/DAV rw - other https://vault/team rw");
    mounts.parse("15 2 0:92 / /mnt/Phone rw - unknown opaque rw,user_id=1000,group_id=1000");
    expect(mounts.count == 4 && mounts.rows[0].type_label.view() == "new.driver" &&
               mounts.uri("/mnt/Office files/file").view() == "smb://server/share/file" &&
               mounts.uri("/media/test/file").view() == "sftp://host/work/file" &&
               mounts.uri("/mnt/DAV/file").view() == "davs://vault/team/file" &&
               mounts.portable_path("/mnt/Phone/DCIM") && !mounts.rows[3].remote,
           "mount classification is independent of driver names");
    mounts.parse("16 2 8:66 / /mnt/Disk rw - fuse.gvfsd-fuse /dev/unit ro");
    mounts.parse("17 2 0:94 / /work rw - unfamiliar host:/data rw");
    mounts.parse("18 2 0:95 / /other rw - whatever opaque rw,_netdev");
    mounts.parse("19 2 0:96 / /camera rw - any gphoto2:host=usb rw");
    mounts.parse("20 2 0:97 / /mnt/local rw - fuse.jmtpfs anonymous rw");
    expect(mounts.count == 9 && !mounts.has_bridge() && !mounts.rows[4].remote &&
               mounts.rows[4].node.view() == "unit" && mounts.rows[4].read_only &&
               mounts.rows[5].remote && mounts.uri("/work/item").empty() && mounts.rows[6].remote &&
               mounts.rows[6].prefix.empty() && mounts.rows[7].portable &&
               !mounts.rows[8].removable,
           "ambiguous export, network flag, camera and ordinary local mount");
    mounts.parse("21 2 0:98 / /team rw - a sftp://host/team rw");
    mounts.parse("22 2 0:99 / /secret rw - b https://user:pass@host/team rw");
    mounts.parse("23 2 0:100 /sub /bind rw - c //host/private rw");
    mounts.parse("24 2 0:101 / /bad rw - d user@alias@host:/data rw");
    expect(mounts.count == 13 && mounts.uri("/team/name").view() == "sftp://host/team/name" &&
               mounts.rows[10].remote && mounts.rows[10].prefix.empty() && mounts.rows[11].remote &&
               mounts.rows[11].prefix.empty() && mounts.rows[12].remote &&
               mounts.rows[12].prefix.empty(),
           "never invent a reconnect URI from credentials or bind roots");
    std::puts("Passed opaque mount type substitutions and endpoint-only reconnection");
    mounts.count = 2;
    auto cwd = os::cwd();
    {
        auto bridge = join(cwd, "phone-bridge");
        auto phone = join(bridge, "mtp:host=Pixel_7a");
        auto camera = join(bridge, "gphoto2:host=Camera");
        auto unrelated = join(bridge, "smb-share:server=example");
        auto alias = join(bridge, "mtp:host=untrusted");
        for (auto path : {bridge, phone, camera, unrelated})
            expect(os::private_dir(path), "phone mount fixture");
        expect(!os::sys(__NR_symlinkat, phone.c(), AT_FDCWD, alias.c()), "phone alias");
        Path record("20 2 0:93 / ");
        // The disposable workspace can have spaces in the parent name.
        for (char c : bridge.view()) {
            if (c == ' ')
                record.add("\\040");
            else
                record.ch(c);
        }
        record.add(" rw - unfamiliar unnamed rw");
        mounts.parse(record, bridge);
        expect(mounts.has_bridge(), "desktop bridge by runtime path");
        Phones found;
        mounts.discover(found);
        expect(found.count == 2 && !found.clipped && mounts.publish(found) && mounts.count == 5 &&
                   mounts.containing(phone)->portable && mounts.containing(phone)->removable &&
                   !mounts.containing(camera)->remote && !mounts.containing(alias)->portable &&
                   mounts.containing(unrelated)->remote && !mounts.publish(found),
               "GVFS phone, camera and isolated bridge");
        expect(os::sys(__NR_unlinkat, AT_FDCWD, phone.c(), AT_REMOVEDIR) == 0, "phone removal");
        mounts.discover(found);
        expect(mounts.publish(found) && mounts.count == 4 && mounts.containing(phone)->remote &&
                   mounts.containing(camera)->portable,
               "removed phone disappears without dropping camera");
        expect(os::sys(__NR_unlinkat, AT_FDCWD, alias.c(), 0) == 0, "remove phone fixture");
        for (auto path : {camera, unrelated, bridge})
            expect(os::sys(__NR_unlinkat, AT_FDCWD, path.c(), AT_REMOVEDIR) == 0, "remove fixture");
        mounts.count = 2;
        expect(!mounts.publish(found) && mounts.count == 2,
               "late scan cannot revive a missing bridge");
        std::puts("Passed mounted MTP and PTP discovery, disappearance and stale scan refusal");
    }
    {
        Text<32768> devices;
        auto attrs = join(cwd, "devices");
        auto aliases = join(cwd, "aliases");
        expect(mounts.report_devices(devices, attrs, aliases) && match(devices, "usb0p1") &&
                   match(devices, "read only") && match(devices, "OUR FILES") &&
                   match(devices, "1048576 bytes") && !match(devices, "empty") &&
                   !match(devices, "fixed") && match(devices, "No matching mount"),
               "detect only present removable media");
        mounts.parse("10 2 8:33 / /media/usb ro - vfat /dev/usb0p1 ro");
        mounts.label_volumes(aliases);
        expect(mounts.count == 3 && mounts.rows[2].named &&
                   mounts.rows[2].label.view() == "OUR FILES" &&
                   mounts.report_devices(devices, attrs, aliases) &&
                   match(devices, "Mounted at /media/usb"),
               "match mounted media by device number and label");
    }
    auto location = join(cwd, "source");
    Applications apps;
    Source preview;
    expect(preview.capture(join(cwd, "inspect.txt")), "inspection fixture");
    apps.discover(preview);
    expect(apps.has_default && apps.count && apps.choices[0].view() == "fixture.desktop",
           "desktop defaults");
    expect(app.special[2].view() == join(cwd, "Office Desktop").view() &&
               app.special[3].view() == join(cwd, "Work Files").view() &&
               app.special[4].view() == join(cwd, "Incoming").view() && app.visible[2] &&
               app.visible[3] && app.visible[4],
           "custom desktop, documents and downloads");
    expect(apps.count == 3 && apps.choices[2].view() == "discovered.desktop" &&
               apps.launch(2, false) == 0 && apps.choices[1].view() == "desktop-choice.desktop" &&
               apps.launch(1, false) == 0,
           "desktop-specific XDG defaults, removals and URI handler");
    expect(apps.launch(0, true) == 0, "launch without shell");
    {
        Applications nested;
        Source custom;
        expect(custom.capture(join(cwd, "custom.SAMPLE")), "custom type fixture");
        nested.discover(custom);
        expect(nested.count == 1 && nested.has_default &&
                   nested.choices[0].view() == "local-tools-view.desktop" &&
                   nested.association.view() == "application/x-fixture" && !nested.launch(0, false),
               "custom MIME globs and nested application discovery");
        expect(custom.capture(join(cwd, "test.derived")), "derived fixture");
        nested.discover(custom);
        expect(nested.count == 1 && nested.has_default &&
                   nested.choices[0].view() == "local-tools-view.desktop" &&
                   !nested.launch(0, false),
               "MIME aliases and transitive inherited default across cycles");
        expect(custom.capture(join(cwd, "test.special")), "specific fixture");
        nested.discover(custom);
        expect(nested.count == 2 && !nested.has_default &&
                   nested.choices[0].view() == "specific.desktop" &&
                   nested.choices[1].view() == "local-tools-view.desktop" &&
                   !nested.launch(0, false),
               "exact application precedes parent default");
    }
    auto choice = apps.choices[0];
    apps.choices[0].assign("missing-app.desktop");
    expect(apps.launch(0, true) == -ENOENT, "missing app surfaced");
    apps.discover(preview);
    expect(apps.has_default && apps.choices[0].view() == choice.view(),
           "failed launch preserves default");
    {
        Applications program;
        Source candidate;
        expect(candidate.capture(join(cwd, "different.txt")), "capture executable text");
        program.discover(candidate);
        expect(!program.error && program.policy.program && program.policy.script &&
                   !program.count && !program.has_default,
               "script never opened as ordinary text");
        expect(program.execute() == -EACCES, "non-executable script view only");
    }
    auto modified = os::open(preview.path, O_WRONLY | O_TRUNC);
    expect(modified && apps.launch(0, false) == -ESTALE, "changed source refused");
    modified.reset();
    expect(open_terminal(location, &preview.id) == -ESTALE, "terminal rejects changed folder");
    expect(open_terminal("relative") == -EINVAL, "terminal rejects relative location");
    expect(!open_terminal(location) && os::cwd().view() == cwd.view(),
           "terminal uses separate working directory");
    expect(app.path() == location.view(), "initial path");
    {
        auto &s = app.screen;
        s.graphical = true;
        s.draw(0, 0, "אבג 123.txt", Paint::Body, 42);
        expect(s.grid[0][0].ch == 0x5d0 && s.grid[0][0].glyph() == '1' &&
                   s.grid[0][4].glyph() == 0x5d2 && s.grid[0][6].glyph() == 0x5d0 &&
                   s.grid[0][7].glyph() == '.' && s.grid[0][8].glyph() == 't' &&
                   s.grid[0][6].hit == 42,
               "Hebrew digits and extension with logical identity");
        s.draw(0, 0, "بت.txt", Paint::Body);
        expect(s.grid[0][0].glyph() == 0xfe96 && s.grid[0][1].glyph() == 0xfe91 &&
                   s.grid[0][0].ch == 0x628,
               "contextual Arabic shaping");
        app.input.assign("אבג 123.txt");
        app.caret = app.anchor = 0;
        app.paint_field(0, 0, 40);
        expect(s.grid[0][7].glyph() == 0x5d0 && s.grid[0][7].paint == Paint::Bar &&
                   s.grid[0][1].glyph() == '1' && s.grid[0][1].paint == Paint::Field,
               "caret follows the logical character after reordering");
        app.input.reset();
        s.graphical = false;
        std::puts("Passed graphic Hebrew ordering and Arabic joining with logical names intact");
    }
    auto press = [&](int k) {
        app.input_event({k});
        settle(app);
    };
    auto luminance = [](U32 colour) {
        auto lin = [](unsigned n) {
            double x = (n & 255) / 255.0;
            return x < 0.04045 ? x / 12.92 : __builtin_pow((x + 0.055) / 1.055, 2.4);
        };
        return 0.05 + 0.2126 * lin(colour >> 16) + 0.7152 * lin(colour >> 8) + 0.0722 * lin(colour);
    };
    for (int t = 0; t < 3; t++)
        for (bool dark : {false, true}) {
            auto &s = app.screen;
            s.theme = infiltratr_theme_resolve(InfiltratrThemeMode(t), dark);
            for (int i = 0; i <= int(Paint::Focus); ++i) {
                auto a = luminance(s.ink(Paint(i))), b = luminance(s.paper(Paint(i)));
                expect(max(a, b) / min(a, b) >= 4.5, "contrast for every theme and role");
            }
        }
    for (int width = 36; width <= 180; ++width) {
        auto &surface = app.screen;
        surface.resize(width, 20);
        app.paint();
        for (int y : {1, 3, 4, 5, surface.h - 2}) {
            for (int x = 0; x < surface.w;) {
                int id = surface.grid[y][x].hit;
                int end = x + 1;
                while (end < surface.w && surface.grid[y][end].hit == id) ++end;
                if (id && end - x < 3) {
                    std::fprintf(stderr, "Narrow target at width %d row %d x %d hit %d\n", width, y,
                                 x, id);
                    expect(false, "three cells per action");
                }
                x = end;
            }
        }
    }
    std::puts("Passed minimum control widths from 36 through 180 columns");
    for (int width : {36, 52, 72, 96, 132}) {
        app.screen.resize(width, 20);
        app.paint();
        press(TabKey);
        auto first_focus = app.key_focus;
        expect(first_focus == meta(Left), "toolbar is reachable by Tab");
        press(TabKey);
        expect(app.key_focus == meta(Right), "Tab moves to next visible control");
        press(TabKey | shift);
        expect(app.key_focus == first_focus, "reverse traversal");
        press(TabKey | shift);
        expect(!app.key_focus, "return to directory");
        press(TabKey | shift);
        expect(app.key_focus == F10, "theme accessible from footer");
        press(Esc);
        expect(!app.key_focus, "focus reset");
    }
    app.screen.resize(132, 36);
    app.paint();
    std::puts("Passed System/Day/Night contrast, narrow layouts and reverse traversal");
    app.work.items[0].id = {};
    {
        EntryText sample;
        sample.set(3, "aé🌎b", 7, 1);
        expect(sample.node == 3 && sample.count == 4 && sample.caret == 3 && sample.anchor == 1 &&
                   sample.slice(1, 3) == "é🌎" && sample.character(1) == 233 &&
                   sample.character(2) == 0x1f30e,
               "AT-SPI offsets in characters, including supplementary planes");
    }
    app.prompt(Dialog::Rename, "Rename", "name.txt");
    app.input_event({Typed, 0, 0, 0, 0xe9});
    expect(app.input.view() == "é.txt", "preserve extension");
    app.input_event({Back});
    app.input_event({'X'});
    app.input_event({End});
    app.input_event({Left | shift});
    app.input_event({'2'});
    expect(app.input.view() == "X.tx2", "edit selection and UTF-8 backspace");
    press(Esc);
    app.exchange.enabled = true;
    {
        Wayland keyboard;
        keyboard.keymap("xkb_keycodes { minimum=8; <AD06> = 29; <AC10> = 47; }; xkb_symbols { key "
                        "<AD06> { [ z, Z ], [ y, Y ] }; key <AC10> { type[Group1]=\"FOUR_LEVEL\", "
                        "symbols[Group1]=[ odiaeresis, Odiaeresis, EuroSign, U2603 ] }; };");
        expect(keyboard.key(21).key == 'z' && keyboard.key(39).scalar == 246,
               "Wayland native layout");
        keyboard.group = 1;
        keyboard.modifiers = control;
        expect(keyboard.key(21).key == ctrl('y'), "Wayland layout group");
        keyboard.level_three = true;
        keyboard.modifiers = shift;
        expect(keyboard.key(39).scalar == 0x2603, "Wayland shifted Unicode level");
    }
    press(ctrl('n'));
    expect(app.target_window.view() == app.path() && !app.transfer_tab,
           "Ctrl+N opens a new window");
    app.target_window.reset();
    app.exchange.enabled = false;
    press(meta('j') | shift);
    expect(app.dialog == Dialog::FormatDevice, "Format Volume prompt");
    enter(app, "not-a-block-device");
    expect(!app.worker && app.dialog == Dialog::None,
           "format refuses invalid device before workers");
    press(meta('t') | shift);
    expect(app.dialog == Dialog::TagExport, "export tag catalogue prompt");
    auto exported = join(cwd, "export.tsv");
    app.input = exported;
    press(Enter);
    os::Info tsv{};
    expect(!os::stat(exported, tsv) && tsv.st_size && !(tsv.st_mode & 077), "private TSV export");
    press(meta('i') | shift);
    expect(app.dialog == Dialog::TagImport, "import tag catalogue prompt");
    app.input = exported;
    press(Enter);
    expect(app.dialog == Dialog::TagReplace, "replace requires explicit confirmation");
    enter(app, "REPLACE");
    expect(app.status.view() == "Tag catalogue imported.", "TSV import");
    press(meta('t') | shift);
    press(ctrl('c'));
    expect(app.exchange.plain.view().starts_with("File URI\tTag\n"), "copy tags");
    press(meta('i') | shift);
    press(ctrl('v'));
    expect(app.dialog == Dialog::TagReplace, "paste tags confirmation");
    press(Esc);
    app.exchange.owned = false;
    press(ctrl('t') | shift);
    expect(app.state.count == 1, "no closed tabs initially");
    press(ctrl('d') | shift);
    expect(app.state.count == 2, "duplicate tab");
    press(ctrl(PgUp) | shift);
    expect(app.state.active == 0, "move tab");
    press(ctrl('w'));
    press(ctrl('t') | shift);
    expect(app.state.count == 2 && app.path() == location.view(), "reopen");
    press(ctrl('w'));
    press(F7);
    expect(app.inline_editor, "inline create");
    {
        Channel job{};
        app.work.destination = join(cwd, "misdirected");
        expect(perform(app.work, job).error == -ESTALE, "reject substituted creation parent");
        app.work.destination = join(location, "unexpected");
        app.work.items[0].id.st_mode ^= 0020;
        expect(perform(app.work, job).error == -ESTALE, "reject changed parent permissions");
        app.work.items[0].id.st_mode ^= 0020;
        app.work.destination.reset();
    }
    app.input_event({'x'});
    press(Esc);
    os::Info cancelled{};
    expect(os::stat(join(location, "x"), cancelled) == -ENOENT, "cancelled draft never published");
    press(F7);
    enter(app, "alpha");
    expect(app.list().name(app.list().cursor) == "alpha", "new folder selected");
    press(F2);
    expect(app.inline_editor && app.input.view() == "alpha" && app.caret == 5 && !app.anchor,
           "new folder immediately available for inline rename");
    press(Esc);
    press(meta('5'));
    unsigned before = app.state.count;
    press(Enter);
    expect(app.state.count == before + 1 && app.path() == join(location, "alpha").view(),
           "folder opening policy");
    press(ctrl('w'));
    press(meta('5'));
    press(meta('5'));
    expect(app.list().select("alpha"), "original tab retained");
    press(Enter);
    expect(app.path() == join(location, "alpha").view(), "open");
    press(meta(Left));
    expect(app.path() == location.view() && app.list().name(app.list().cursor) == "alpha",
           "history selection");
    press(meta(Right));
    press(Back);
    press(meta(ctrl('n')));
    enter(app, "item10");
    press(meta(ctrl('n')));
    enter(app, "item2");
    expect(app.list().name(1) == "item2", "natural numeric filename order");
    expect(app.list().select("alpha"), "choose search scope");
    press(Insert);
    press(meta('f'));
    enter(app, "item");
    expect(app.pane().scope.count == 1 && app.list().size == 0, "exclude siblings in scope");
    press(F4);
    press(Esc);
    press(F5);
    expect(!app.list().size && app.pane().scope.count == 1, "cancel retains scope");
    press(Esc);
    expect(!app.pane().scope.count && app.list().size == 3, "restore all");
    press(ctrl('f'));
    app.input_event({'2'});
    app.filter_deadline = 1;
    app.poll();
    settle(app);
    expect(app.filtering && app.list().size == 1, "incremental filtering");
    press(Esc);
    expect(!app.filtering && app.list().size == 3, "cancel incremental filter");
    press(meta('4'));
    press(ctrl('u'));
    enter(app, "owner:13,mode:7,size:12,date:24");
    expect(app.state.fields.count == 4 && !app.state.fields.read("size:10,size:7"),
           "fields and duplicate refusal");
    press(meta('3'));
    press(ctrl('8'));
    expect(app.state.options.sort == Order::Created, "created-time sort");
    press(meta('s'));
    press(ctrl('u'));
    enter(app, "item*");
    expect(app.list().marked() == 2, "pattern selection");
    press(ctrl('t'));
    expect(!app.list().marked(), "new tab starts without a selection");
    press(ctrl('w'));
    expect(app.list().marked() == 2 && app.list().select("item10") &&
               app.list().item(app.list().cursor).marked && app.list().select("item2") &&
               app.list().item(app.list().cursor).marked,
           "multiple selection restored in listing");

    press(meta('i'));
    expect(app.list().marked() == 1, "invert selection");
    press(Esc);
    press(ctrl('5'));
    press(ctrl('2'));
    press(ctrl('3'));
    press(ctrl('1'));
    expect(app.list().select("item10"), "sorted selection");
    for (int mode : {ctrl('1'), ctrl('2'), ctrl('3'), ctrl('9')}) {
        press(mode);
        expect(app.list().select("item10"), "selection for inline editor");
        press(F2);
        expect(app.inline_editor && app.anchor == 0 && app.caret == 6, "inline rename");
        app.input_event({'x'});
        press(Esc);
        expect(app.list().select("item10") && !app.list().select("x"), "cancel inline rename");
    }
    press(ctrl('1'));
    expect(app.list().select("item10"), "rename after cancellation");
    press(F2);
    enter(app, "item2");
    expect(app.dialog == Dialog::Info && app.list().name(app.list().cursor) == "item10" &&
               match(app.body, "item10") && match(app.body, "item2") && match(app.body, "[17]"),
           "failed inline rename names both items and keeps the original selected");
    press(Esc);
    press(F2);
    press(ctrl('u'));
    enter(app, "newname");
    expect(app.list().select("newname") && app.list().select("item2"), "rename after sort");
    press(ctrl('c'));
    expect(app.exchange.paths.view().ends_with("/item2\r\n") &&
               app.exchange.gnome.view().starts_with("copy\nfile://"),
           "publish file lists");
    app.exchange.enabled = true;
    auto find_hit = [&](int hit, int key) {
        for (int y = 0; y < app.screen.h; y++)
            for (int x = 0; x < app.screen.w; ++x)
                if (app.screen.grid[y][x].hit == hit) return Event{key, x, y, 1};
        expect(false, "no such drop target");
        return Event{};
    };
    press(meta('o'));
    expect(app.dialog == Dialog::Owner, "owner form");
    press(Esc);
    press(meta('j'));
    press('u');
    expect(app.dialog == Dialog::DeviceRequest && app.input.view() == "unmount /dev/",
           "explicit device request");
    press(Esc);
    press(meta('u'));
    press(meta('x'));
    expect(app.dialog == Dialog::Indexed, "index search form");
    press(Esc);
    expect(app.path() == location.view(), "cancel index search stays here");
    press(meta('x'));
    enter(app, "=item2");
    expect(app.pane().recursive && app.list().size == 1 &&
               app.list().full(0).view() == join(location, "item2").view(),
           "indexed result binding");
    press(Enter);
    expect(app.path() == location.view() && app.list().name(app.list().cursor) == "item2",
           "indexed reveal");
    press(meta('u'));
    press(ctrl('z'));
    expect(app.list().select("item2.zip"), "ZIP drop fixture");
    app.paint();
    auto drop_zip = find_hit(row_hit + int(app.list().cursor), Release);
    expect(app.list().select("newname"), "ZIP drop input");
    app.paint();
    auto drag_zip = find_hit(row_hit + int(app.list().cursor), Click);
    app.input_event(drag_zip);
    app.input_event({Motion, drop_zip.x, drop_zip.y, 1});
    app.input_event(drop_zip);
    expect(app.dialog == Dialog::Transfer && app.work.op == Op::Append && !app.worker,
           "ZIP requires drop confirmation");
    press(Enter);
    expect(app.channel && !app.channel->result.error && app.list().select("item2.zip"),
           "ZIP drop confirmed");
    press(meta('a'));
    expect(app.dialog == Dialog::Member, "ZIP member form");
    app.work.destination = join(location, "alpha");
    enter(app, "newname");
    os::Info copied{};
    auto copied_name = join(join(location, "alpha"), "newname");
    expect(!app.channel->result.error && !os::stat(copied_name, copied), "selective member copy");
    expect(!os::sys(__NR_unlinkat, AT_FDCWD, copied_name.c(), 0), "remove scratch member");
    expect(!os::sys(__NR_unlinkat, AT_FDCWD, join(location, "item2.zip").c(), 0),
           "remove scratch ZIP");
    press(F5);
    expect(app.list().select("item2"), "restore drag selection");
    press(ctrl('c'));
    auto start_drag = find_hit(row_hit + int(app.list().cursor), Click);
    auto folder_drop = find_hit(row_hit, Release);
    app.input_event(start_drag);
    app.input_event({Motion, folder_drop.x, folder_drop.y, 1});
    app.input_event(folder_drop);
    auto destination = join(location, "alpha");
    expect(app.dialog == Dialog::Transfer && app.work.destination.view() == destination.view() &&
               !app.worker,
           "confirmed drop only");
    press(Esc);
    for (auto modifier : {control, shift, control | shift}) {
        app.input_event(start_drag);
        auto drop = folder_drop;
        drop.key |= modifier;
        app.input_event(drop);
        auto expected = modifier == control ? Op::Copy : modifier == shift ? Op::Move : Op::SymLink;
        expect(app.dialog == Dialog::Transfer && app.work.op == expected &&
                   (expected == Op::SymLink ? parent(app.work.destination)
                                            : app.work.destination.view()) == destination.view(),
               "explicit copy move and link on drop");
        press(Esc);
    }
    os::Info no_copy{};
    expect(os::stat(join(destination, "item2"), no_copy) == -ENOENT, "drop cancelled");
    app.exchange.owned = false;
    press(ctrl('v'));
    app.exchange.received.assign("file://another-host/report\r\n");
    press(Received);
    expect(app.dialog == Dialog::None && app.work.count == 0, "no remote authority from clipboard");
    press(ctrl('v'));
    app.exchange.received.reset();
    app.exchange.received.add("cut\n").add(file_uri(join(location, "item2")));
    press(Received);
    expect(app.dialog == Dialog::Transfer && app.work.op == Op::Move && app.work.count == 1,
           "review external cut");
    press(Esc);
    app.exchange.enabled = false;
    app.exchange.owned = true;
    app.list().mark(app.list().cursor, true);
    expect(app.list().select("newname"), "compare target");
    app.list().mark(app.list().cursor, true);
    press(F11);
    expect(app.dialog == Dialog::Info && match(app.body, "identical"), "exact comparison");
    press(Esc);
    app.list().clear();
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
    press(ctrl('v'));
    expect(app.dialog == Dialog::Conflict, "second explicit conflict");
    press('r');
    expect(app.dialog == Dialog::Erase, "replacement confirmation");
    auto original = join(app.path(), "item2");
    auto changed = os::open(original, O_WRONLY);
    expect(changed && os::print("other writer", changed.n), "concurrent writer");
    changed.reset();
    press(Enter);
    os::Info guarded{};
    expect(app.dialog == Dialog::Info && !os::stat(original, guarded) && guarded.st_size == 12,
           "replacement refused after destination changed");
    press(Esc);
    expect(app.list().select("item2 (copy)"), "reselect");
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
    press(ctrl('p'));
    for (unsigned i = 0; i < app.state.recents; ++i)
        expect(app.state.recent[i].view() != app.path(), "private location in Recent");
    press(F4);
    enter(app, "*");
    expect(app.list().error == -EACCES && !app.list().size, "private root");
    press(Esc);
    press(ctrl('p'));
    press(F10);
    press(F10);
    press(F12);
    press(Esc);
    press(F1);
    press(Esc);
    press(meta('5'));
    press(meta('p'));
    press(ctrl('9'));
    expect(app.screen.grid[4][app.screen.w - 5].hit == meta('p'), "preview close control");
    app.save_view();
    press(meta('6'));
    press(meta('7'));
    auto stale = app.state.pinned_ids[0];
    expect(stale.inode, "bookmark retains local identity");
    stale.inode++;
    app.jump(location, &stale);
    settle(app);
    expect(app.path() == destination.view() && match(app.status, "another object"),
           "retargeted bookmark refused");
    app.pin("smb://server/share/a%20b", false);
    {
        int old_hit = app.screen.grid[1][2].hit;
        app.screen.grid[1][2].hit = pin_hit;
        app.input_event({Click, 2, 1, 3});
        expect(app.dialog == Dialog::Bookmark && app.action_count == 6, "bookmark context menu");
        app.menu_pos = 4;
        app.input_event({Enter});
        expect(app.state.bookmarks[0].view() == "smb://server/share/a%20b", "move bookmark down");
        app.input_event({Click, 2, 1, 3});
        app.menu_pos = 4;
        app.input_event({Enter});
        expect(app.state.bookmarks[1].view() == "smb://server/share/a%20b",
               "restore bookmark order");
        app.screen.grid[1][2].hit = old_hit;
    }
    {
        auto parent = join(os::config_home(), "infiltrator");
        auto folder = join(parent, "files");
        expect(os::private_dir(parent) && os::private_dir(folder), "main preferences");
        auto legacy = join(folder, "session.ini");
        auto install_config = [&](View name, View text) {
            auto f = os::open(join(folder, name), O_CREAT | O_TRUNC | O_WRONLY);
            expect(f && os::print(text, f.n), "write presentation fixture");
        };
        install_config("preferences.ini", "[Appearance]\nshow-hidden=true\nsingle-click="
                                          "true\nfolder-new-tab=true\nicon-size=96\nview=2\n");
        install_config("bookmarks.ini",
                       "[Bookmarks]\nversion=1\ncount=2\n\n[Bookmark "
                       "0]\nuri=file:///tmp/a%20b\nlabel=\\sMy\\\\Files\n\n[Bookmark "
                       "1]\nuri=sftp://server/folder\nlabel=Remote\n");
        install_config(
            "folder-views.ini",
            "[Folder Views]\nversion=1\ncount=2\n\n[Folder "
            "0]\nuri=file:///tmp/a%20b\nview=3\n\n[Folder 1]\nuri=sftp://server/folder\nview=1\n");
        {
            WorkspaceCandidate early;
            auto &saved = *early.value;
            expect(import_presentation(saved) && saved.pinned == 2 &&
                       saved.bookmarks[0].view() == "/tmp/a b" &&
                       saved.labels[0].view() == " My\\Files" &&
                       saved.labels[1].view() == "Remote" && saved.options.hidden &&
                       saved.single_click && saved.open_policy == 1 && saved.thumbnail == 2 &&
                       saved.default_view == ViewMode::Icons &&
                       saved.view("/tmp/a b") == ViewMode::Compact &&
                       saved.view("sftp://server/folder") == ViewMode::Details,
                   "independent presentation import");
            install_config(
                "bookmarks.ini",
                "[Bookmarks]\nversion=1\ncount=2\n\n[Bookmark 0]\nuri=file:///tmp\nlabel=change\n");
            import_presentation(saved);
            expect(saved.pinned == 2 && saved.labels[1].view() == "Remote" &&
                       saved.labels[0].view() == " My\\Files",
                   "no partial bookmark replacement");
            for (auto name : {"bookmarks.ini", "folder-views.ini", "preferences.ini"})
                expect(!os::sys(__NR_unlinkat, AT_FDCWD, join(folder, name).c(), 0),
                       "remove temporary presentation files");
            install_config("bookmarks", "file:///tmp\nsmb://server/share\n");
            expect(import_presentation(saved) && saved.pinned == 2 &&
                       saved.bookmarks[0].view() == "/tmp" &&
                       saved.bookmarks[1].view() == "smb://server/share",
                   "legacy bookmark line import");
            expect(!os::sys(__NR_unlinkat, AT_FDCWD, join(folder, "bookmarks").c(), 0),
                   "remove temporary legacy pins");
            std::puts("Passed main bookmarks, remote and local folder views, appearance and atomic "
                      "import");
        }
        auto fixture = os::open(legacy, O_WRONLY | O_CREAT | O_EXCL);
        constexpr View record =
            "[Session]\nversion=1\ntabs=2\nactive=1\nwidth=900\nheight=600\nmaximized=false\n\n"
            "[Tab 0]\nuri=file:///tmp\nview=0\nhistory=file:///tmp;\nindex=0\nselection=\n\n"
            "[Tab "
            "1]\nuri=file:///tmp/a;b\nview=2\nhistory=file:///;file:///tmp/a\\;b;file:///tmp/"
            "end;\nindex=1\nselection=ZmlsZQ==;aXRlbTI=;\n";
        expect(fixture && os::print(record, fixture.n), "release session fixture");
        os::Map migration(sizeof(Workspace));
        expect(migration.p, "previous session memory");
        auto &old = *::new (migration.p) Workspace{};
        expect(import_previous(old) && old.count == 2 && old.active == 1 &&
                   old.window_width == 900 && old.window_height == 600 && !old.maximized &&
                   old.pane().mode == ViewMode::Compact && old.pane().history.length == 3 &&
                   old.pane().history.path() == "/tmp/a;b" &&
                   old.pane().history.visits[1].focus() == "file" &&
                   old.pane().selection.view() == View("file\0item2\0", 11) &&
                   old.pane().history.step(1) && old.pane().history.path() == "/tmp/end",
               "previous window and history");
        expect(os::print("[Tab 2]\nuri=smb://unused/\n", fixture.n) && !import_previous(old) &&
                   old.pane().history.path() == "/tmp/end",
               "atomic rejection of trailing tab");
        auto remote_fixture = [&](View uri) {
            fixture.reset();
            fixture = os::open(legacy, O_WRONLY | O_TRUNC);
            Text<2048> f("[Session]\nversion=1\ntabs=1\nactive=0\nwidth=1024\nheight="
                         "768\nmaximized=true\n\n[Tab 0]\nuri=");
            f.add(uri)
                .add("\nview=1\nhistory=file:///tmp;")
                .add(uri)
                .add(";\nindex=1\nselection=ZmlsZQ==;\n");
            expect(fixture && f.good && os::print(f, fixture.n), "remote import fixture");
            return import_previous(old);
        };
        expect(remote_fixture("smb://server/share/a%20b") && old.count == 1 && old.maximized &&
                   old.pane().history.path() == "smb://server/share/a%20b" &&
                   old.pane().history.visits[1].focus() == "file" && old.pane().history.step(-1) &&
                   old.pane().history.path() == "/tmp",
               "mixed local and remote session import");
        expect(!remote_fixture("smb://name:secret@server/share") &&
                   old.pane().history.path() == "/tmp",
               "reject embedded credentials without losing existing tabs");
        fixture.reset();
        fixture = os::open(legacy, O_WRONLY | O_TRUNC);
        expect(fixture && os::print("[Session]\nversion=1\ntabs=128\nactive=127\nwidth=900\n"
                                    "height=600\nmaximized=false\n",
                                    fixture.n),
               "large session");
        for (unsigned i = 0; i < 128; ++i) {
            Text<8192> record128("\n[Tab ");
            record128.number(i).add("]\nuri=file:///tmp/85\nview=0\nhistory=");
            // Exercise both sides of the cursor on the final tab.
            if (i == 127) {
                for (unsigned k = 0; k < 128; ++k) record128.add("file:///tmp/").number(k).ch(';');
                record128.add("\nindex=85\nselection=ZmlsZQ==;aXRlbTI=;\n");
            } else
                record128.add("file:///tmp/85;\nindex=0\nselection=\n");
            expect(record128.good && os::print(record128, fixture.n), "main tab fixture");
        }
        expect(import_previous(old) && old.count == 128 && old.active == 127 && !old.add("/") &&
                   old.pane().history.length == 128 && old.pane().history.pos == 85 &&
                   old.pane().history.step(-85) && old.pane().history.path() == "/tmp/0" &&
                   old.pane().history.step(127) && old.pane().history.path() == "/tmp/127" &&
                   old.pane().history.step(-42),
               "128 tabs and history visits from main");
        for (unsigned i = 0; i < 128; i++) {
            auto &where = old.bookmarks[i];
            where.assign("/tmp/pin-").number(i);
            old.labels[i].assign("name-").number(i);
            old.set_view(where, ViewMode(i % 4));
        }
        expect(!old.set_view("/tmp/extra", ViewMode::Icons) &&
                   old.view("/tmp/pin-1") == ViewMode::Icons && old.remembered == 128,
               "full view list preserves existing preferences");
        old.pinned = 128;
        old.maximized = true;
        expect(old.tabs[1].pane().history.go("smb://server/share/a%20b"), "remote session tab");
        SelectionNames full;
        for (unsigned i = 0; i < 1024; ++i) {
            Name leaf_name("saved-");
            expect(full.add(leaf_name.number(i)), "append selected name");
        }
        expect(!full.add("overflow") && old.tabs[0].pane().selection.assign(full.view()) &&
                   old.store(),
               "save main-sized workspace and selections");
        WorkspaceCandidate check;
        expect(check.value && check.value->restore() && check.value->count == 128 &&
                   check.value->active == 127 && check.value->window_width == 900 &&
                   check.value->window_height == 600 && check.value->maximized &&
                   check.value->pinned == 128 && check.value->remembered == 128 &&
                   check.value->bookmarks[127].view() == "/tmp/pin-127" &&
                   check.value->labels[127].view() == "name-127" &&
                   check.value->view("/tmp/pin-127") == ViewMode::Gallery &&
                   check.value->tabs[1].pane().history.path() == "smb://server/share/a%20b" &&
                   check.value->pane().history.path() == "/tmp/85" &&
                   check.value->pane().history.length == 128 &&
                   check.value->pane().selection.view() == View("file\0item2\0", 11) &&
                   check.value->tabs[0].pane().selection.view() == full.view(),
               "large session round trip");
        auto cloned_history = check.value->pane().history;
        expect(cloned_history.step(42) && cloned_history.go("/tmp/new") &&
                   cloned_history.length == 128 &&
                   cloned_history.visits[0].directory() == "/tmp/1" &&
                   cloned_history.path() == "/tmp/new" &&
                   check.value->pane().history.visits[0].directory() == "/tmp/0",
               "evict oldest visit without modifying the original tab");
        old.~Workspace();
        expect(!os::sys(__NR_unlinkat, AT_FDCWD, legacy.c(), 0), "release fixture cleanup");
        std::puts("Passed 128 tabs, 128 visits, 1024 selected names and independent history");
        std::puts("Passed main window import, escaped URIs, active tab, history and malformed "
                  "state refusal");
    }
    expect(app.state.store(), "atomic session");
    os::Map other(sizeof(Workspace));
    expect(other.p, "workspace allocation");
    auto &restored = *::new (other.p) Workspace{};
    expect(
        restored.restore() && restored.tab().split && restored.tab().active == 1 &&
            restored.pinned == 2 && restored.pinned_ids[0].inode == app.state.pinned_ids[0].inode &&
            restored.bookmarks[1].view() == "smb://server/share/a%20b" && restored.thumbnail == 2 &&
            restored.options.group == 1 && restored.pane().history.path() == app.path() &&
            restored.image_policy == 2 && restored.open_policy == 1 && restored.preview_pane &&
            restored.pane().mode == ViewMode::Gallery &&
            restored.fields.config().view() == "owner:13,mode:7,size:12,date:24",
        "session round trip");
    {
        auto damaged = os::open(join(os::state(), "workspace-v2"), O_WRONLY | O_APPEND);
        expect(damaged && os::print("trailing garbage\n", damaged.n), "damage footer");
        damaged.reset();
        restored.~Workspace();
        ::new (&restored) Workspace{};
        expect(!restored.restore() && !restored.can_save && !restored.pinned && !restored.count &&
                   restored.thumbnail == 1 && !restored.options.group,
               "reject partial state without adopting earlier records");
        expect(app.state.store(), "restore valid fixture");
    }
    press(TabKey);
    press(meta(ctrl('n')));
    enter(app, "queue-one");
    press(meta(ctrl('n')));
    enter(app, "queue-two");
    expect(app.list().select("queue-one"), "select first transfer");
    press(ctrl('c'));
    app.input_event({TabKey});
    app.input_event({ctrl('v')});
    expect(app.worker > 0, "first transfer");
    app.input_event({TabKey});
    expect(app.list().select("queue-two"), "select second transfer");
    app.input_event({ctrl('c')});
    app.input_event({TabKey});
    app.input_event({ctrl('v')});
    app.input_event({ctrl('v')});
    expect(app.waiting == 2, "queue snapshots");
    app.input_event({ctrl('p') | shift});
    expect(app.dialog == Dialog::Queue && match(app.body, "queue-two"),
           "queued transfer inspection");
    app.input_event({DeleteKey});
    expect(app.waiting == 1, "remove last queued transfer");
    app.input_event({Esc});
    settle(app);
    expect(!app.waiting && !app.worker && !os::stat(join(app.path(), "queue-one"), guarded) &&
               !os::stat(join(app.path(), "queue-two"), guarded),
           "serial queue completion");
    {
        auto &work = app.work;
        ::new (&work) Request{};
        work.op = Op::Copy;
        work.count = 1;
        work.destination = join(cwd, "retry-target");
        expect(work.items[0].capture(join(cwd, "measured-data")), "measurement source");
        app.start();
        settle(app);
        auto &measured = *app.channel;
        expect(!measured.result.error && measured.completed == 1 && measured.planned == 1 &&
                   measured.known && measured.total_bytes == 8388608 && measured.bytes == 8388608 &&
                   measured.block_size >= 16384 && measured.block_size <= 262144 &&
                   measured.read_ahead <= 2 && measured.sampled_modes == 7 && !measured.flushing &&
                   progress_report(measured).view() == "8.0 MiB / 8.0 MiB",
               "measured regular transfer includes verification once");
        std::puts("Passed exact measured transfer, bounded buffer, byte and item progress");
        ::new (&work) Request{};
        work.op = Op::Copy;
        work.count = 2;
        work.destination = join(cwd, "retry-target");
        expect(work.items[0].capture(join(cwd, "retry-file")) &&
                   work.items[1].capture(join(cwd, "retry-folder")),
               "retry sources");
        app.start();
        settle(app);
        expect(!app.channel->known && app.channel->bytes >= 5 &&
                   match(progress_report(*app.channel), "so far"),
               "unknown recursive transfer size");
        auto original_copy = join(work.destination, "retry-file");
        os::Info completed{}, unchanged{};
        expect(app.dialog == Dialog::Retry && app.channel->result.next == 1 &&
                   app.channel->result.completed == 1 && app.channel->result.error == -EOPNOTSUPP &&
                   !os::stat(original_copy, completed),
               "retry cursor after one completed copy");
        expect(!os::sys(__NR_unlinkat, AT_FDCWD, "retry-folder/nested/unhandled", 0),
               "remove transient obstacle");
        press('r');
        expect(!app.channel->result.error && app.channel->result.completed == 1 &&
                   !os::stat(original_copy, unchanged) && os::same(completed, unchanged) &&
                   !os::stat(join(work.destination, "retry-folder"), unchanged),
               "retry preserved completed inode");
        ::new (&work) Request{};
        work.op = Op::Delete;
        work.count = 1;
        expect(work.items[0].capture(join(cwd, "remove-target")), "large removal");
        app.start();
        expect(app.worker > 0, "deletion worker");
        auto end = os::now() + 15000;
        while (!__atomic_load_n(&app.channel->removed, __ATOMIC_ACQUIRE) &&
               !__atomic_load_n(&app.channel->ready, __ATOMIC_ACQUIRE) && os::now() < end)
            os::sys(__NR_sched_yield);
        app.input_event({Esc});
        settle(app);
        const auto &result = app.channel->result;
        expect(result.error == -ECANCELED && result.removed > 0 && result.removed < 4096 &&
                   !result.retained.empty() && match(app.body, result.retained) &&
                   os::stat(join(cwd, "remove-target"), unchanged) == -ENOENT,
               "cancel mid-deletion and retain path");
        os::Directory leftovers(os::directory(result.retained));
        View file;
        U64 remaining = 0;
        while (leftovers.next(file)) ++remaining;
        expect(!leftovers.error && result.removed + remaining == 4096, "exact remaining count");
        press(Esc);
        std::puts(
            "Passed retry of second item, mid-tree cancellation, exact recovery path and counts");
        // Deny exactly renameat2 in a disposable test child. No production
        // feature flags or fallback copies are involved.
        auto child = os::sys(__NR_fork);
        expect(child >= 0, "capability child");
        if (!child) {
            sock_filter filter[] = {BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
                                    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_renameat2, 0, 1),
                                    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EOPNOTSUPP),
                                    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
            sock_fprog program{4, filter};
            if (os::sys(__NR_prctl, 38, 1, 0, 0, 0) ||
                os::sys(__NR_prctl, 22, SECCOMP_MODE_FILTER, &program, 0, 0))
                os::quit(2);
            ::new (&work) Request{};
            work.op = Op::Rename;
            work.count = 1;
            auto folder = join(cwd, "unsupported");
            if (!work.items[0].capture(join(folder, "file"))) os::quit(3);
            work.destination = join(folder, "other");
            Channel progress{};
            auto outcome = perform(work, progress);
            if (outcome.error != -EOPNOTSUPP || outcome.published || !outcome.retained.empty())
                os::quit(4);
            os::Directory view(os::directory(folder));
            View name;
            if (!view.next(name) || name != "file" || view.next(name) || view.error) os::quit(5);
            if (os::stat(work.items[0].path, unchanged) || !os::stable(unchanged, work.items[0].id))
                os::quit(6);
            os::quit(0);
        }
        int code{};
        expect(os::sys(__NR_wait4, child, &code, 0, 0) == child && !code,
               "no-clobber unsupported is a clean refusal");
        std::puts(
            "Passed unavailable atomic rename, preserved source and no hidden staging remnants");
        // The destination can be published just before stage cleanup fails.
        // Deny only the test child's directory removals. Never retry a
        // published move or report success with an unrecorded private stage.
        child = os::sys(__NR_fork);
        expect(child >= 0, "cleanup child");
        if (!child) {
            sock_filter filter[] = {BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
                                    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_unlinkat, 0, 3),
                                    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 32),
                                    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AT_REMOVEDIR, 0, 1),
                                    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EACCES),
                                    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
            sock_fprog program{6, filter};
            if (os::sys(__NR_prctl, 38, 1, 0, 0, 0) ||
                os::sys(__NR_prctl, 22, SECCOMP_MODE_FILTER, &program, 0, 0))
                os::quit(2);
            ::new (&work) Request{};
            work.op = Op::Rename;
            work.count = 1;
            auto folder = join(cwd, "unsupported");
            if (!work.items[0].capture(join(folder, "file"))) os::quit(3);
            work.destination = join(folder, "published");
            Channel job{};
            auto outcome = perform(work, job);
            if (outcome.error != -EACCES || !outcome.published || !outcome.uncertain ||
                outcome.retained.empty() || parent(outcome.retained) != folder.view() ||
                !base(outcome.retained).starts_with(".files-") ||
                os::stat(outcome.retained, unchanged) || !os::folder(unchanged))
                os::quit(4);
            if (os::stat(work.destination, unchanged) || !os::same(unchanged, work.items[0].id) ||
                os::stat(work.items[0].path, unchanged) != -ENOENT)
                os::quit(5);
            auto message = failure_report(work.op, outcome, 1);
            if (!match(message, outcome.retained) || !match(message, "published")) os::quit(6);
            os::quit(0);
        }
        expect(os::sys(__NR_wait4, child, &code, 0, 0) == child && !code,
               "retained directory after published rename");
        std::puts("Passed post-publication cleanup refusal and exact recovery path");
        // In this child a private staging descriptor is acquired after both
        // parents. Permit entry into the stage, then reject both publication
        // and rollback from it. Refuse cleanup to retain both distinct files.
        child = os::sys(__NR_fork);
        expect(child >= 0, "rollback child");
        if (!child) {
            sock_filter filter[] = {BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
                                    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_unlinkat, 5, 0),
                                    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_renameat2, 0, 5),
                                    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 32),
                                    BPF_STMT(BPF_MISC | BPF_TAX, 0),
                                    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 16),
                                    BPF_JUMP(BPF_JMP | BPF_JGT | BPF_X, 0, 0, 1),
                                    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EACCES),
                                    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
            sock_fprog program{9, filter};
            if (os::sys(__NR_prctl, 38, 1, 0, 0, 0) ||
                os::sys(__NR_prctl, 22, SECCOMP_MODE_FILTER, &program, 0, 0))
                os::quit(2);
            ::new (&work) Request{};
            work.op = Op::Copy;
            work.count = 1;
            work.destination = join(cwd, "rollback");
            work.conflict = Conflict::Replace;
            if (!work.items[0].capture(join(cwd, "retry-file"))) os::quit(3);
            Channel job{};
            auto outcome = perform(work, job);
            auto message = failure_report(work.op, outcome, 1);
            if (outcome.error != -EACCES || outcome.published || base(outcome.retained) != "old" ||
                base(outcome.additional) != "new" ||
                parent(outcome.additional) != parent(outcome.retained))
                os::quit(4);
            if (!match(message, outcome.retained) || !match(message, outcome.additional) ||
                os::stat(outcome.retained, unchanged) || unchanged.st_size != 8 ||
                os::stat(outcome.additional, unchanged) || unchanged.st_size != 5)
                os::quit(5);
            os::quit(0);
        }
        expect(os::sys(__NR_wait4, child, &code, 0, 0) == child && !code,
               "two retained rollback paths");
        std::puts("Passed simultaneous publish, rollback and cleanup failures with both retained "
                  "objects");
        ::new (&work) Request{};
    }
    // Close while the worker owns the transfer. The event loop must still
    // wait for completion and leave a closed, inspectable journal.
    press(TabKey);
    expect(app.list().select("newname"), "close during transfer fixture");
    press(ctrl('c'));
    press(TabKey);
    app.input_event({ctrl('v')});
    expect(app.worker > 0, "transfer started");
    app.input_event({Close});
    expect(!app.running, "close accepted");
    settle(app);
    expect(!app.worker && app.channel->result.completed == 1 && !app.channel->result.error &&
               !os::stat(join(app.path(), "newname"), guarded),
           "transfer finished after close");
    Journal journal;
    unsigned count = 0;
    os::Map pending(sizeof(Pending) * 64);
    expect(pending.p && journal.open() &&
               journal.inspect(reinterpret_cast<Pending *>(pending.p), count) && !count,
           "no incomplete operation after close");
    app.~Browser();
    std::puts("Passed workspace, comparison, conflicts, privacy, session restoration and close "
              "during copy");
    return 0;
}
} // namespace
int main(int argc, char **argv, char **env) {
    files::os::environment = env;
    if (argc == 3 && files::View(argv[1]) == "--check-associations") {
        files::Applications apps;
        files::Source item;
        if (!item.capture(files::View(argv[2]))) return 1;
        apps.discover(item);
        if (apps.error) return 1;
        for (unsigned i = 0; i < apps.count; ++i)
            std::printf("%s\t%s\n", apps.choices[i].c(), apps.names[i].c());
        return 0;
    }
    if (argc == 2 && files::View(argv[1]) == "--direction") {
        using namespace files;
        U16 input[Surface::columns], order[Surface::columns];
        unsigned len = 0;
        while (std::scanf("%u", &len) == 1) {
            if (!len || len > Surface::columns) return 1;
            for (unsigned i = 0; i < len; ++i)
                if (std::scanf("%hx", &input[i]) != 1) return 1;
            visual_run(input, len, order, nullptr);
            for (unsigned i = 0; i < len; ++i)
                std::printf("%u%c", unsigned(order[i]), i + 1 == len ? '\n' : ' ');
        }
        return 0;
    }
    if (argc == 3 && files::View(argv[1]) == "--large-ui") {
        using namespace files;
        os::Map memory(sizeof(Browser));
        expect(memory.p, "allocate window");
        auto &app = *::new (memory.p) Browser{};
        app.init(argc, argv, 2, true);
        expect(app.list().loading, "asynchronous start");
        auto deadline = os::now() + 30000;
        while (!app.list().size && app.list().loading && os::now() < deadline) app.poll();
        expect(app.list().size && app.list().loading, "first page before completion");
        app.input_event({F12});
        app.paint();
        expect(app.dialog == Dialog::Menu, "interactive menu during scan");
        app.input_event({Esc});
        app.input_event({Esc});
        expect(!app.list().loading, "cancelled reader");
        app.input_event({F5});
        settle(app);
        auto &list = app.list();
        expect(list.size == Catalogue::capacity && list.error == -E2BIG && list.partial,
               "bounded large directory with explicit partial result");
        for (unsigned i = 1; i < list.size; i++) list.move(int(i), true);
        expect(list.marked() == list.size, "extend entire range");
        list.move(60000, true);
        expect(list.marked() == 60001, "contract range");
        list.move(60001, false);
        expect(!list.marked(), "clear on navigation");
        app.input_event({ctrl('a')});
        app.input_event({F5});
        settle(app);
        expect(list.marked() == list.size && list.size == Catalogue::capacity,
               "refresh beyond one batch");
        app.~Browser();
        std::puts("Passed progressive navigation, cancellation, bounded listing and 100000 "
                  "preserved selections");
        return 0;
    }
    if (argc == 2 && files::View(argv[1]) == "--check-colour") {
        unsigned preference{};
        return files::system_colour(preference) || preference != 1;
    }
    if (argc == 2 && files::View(argv[1]) == "--check-notification") {
        using namespace files;
        if (should_notify(1, 10000, 0, false, false, 0) ||
            should_notify(1, 12000, 0, true, false, 0) ||
            should_notify(1, 12000, 0, false, true, 0) ||
            should_notify(1, 12000, 0, false, false, -ECANCELED) ||
            should_notify(1, 12000, 10001, false, false, 0) ||
            !should_notify(1, 10001, 0, false, false, 0))
            return 1;
        notify_completion(false);
        return 0;
    }
    if (argc == 3 && files::View(argv[1]) == "--check-exclusive") {
        using namespace files;
        FormatRequest request;
        View node = argv[2];
        expect(node.starts_with("/dev/loop") && node.ends_with("p1") && !request.identify(node) &&
                   request.bytes == 2147483648ULL,
               "expected loop fixture");
        os::Fd grant;
        auto error = exclusive_partition(node, grant);
        if (error) std::fprintf(stderr, "Exclusive UDisks2 descriptor returned %ld\n", error);
        expect(!error && grant, "read and write grant");
        os::Info actual{}, expected{};
        expect(!os::stat(node, expected) && os::inspect(grant.n, actual) &&
                   os::same(actual, expected) &&
                   (os::sys(__NR_fcntl, grant.n, F_GETFL, 0) & O_ACCMODE) == O_RDWR,
               "descriptor identity");
        auto second = os::open(node, O_RDWR | O_EXCL);
        expect(!second && second.n == -EBUSY, "OS must enforce the exclusive claim");
        std::puts("Passed real UDisks2 OpenDevice and exclusive descriptor handoff");
        return 0;
    }
    if (argc == 2 && files::View(argv[1]) == "--check-wayland") {
        using namespace files;
        int sockets[2];
        expect(!os::sys(__NR_socketpair, 1, 1 | O_CLOEXEC, 0, sockets), "test Wayland socket pair");
        Wayland client, peer;
        client.socket.reset(sockets[0]);
        peer.socket.reset(sockets[1]);
        client.device = 7;
        client.manager = 5;
        client.surface = 8;
        client.native = true;
        client.button_serial = 116;
        client.id_next = 12;
        os::Map memory(sizeof(Exchange));
        expect(memory.p, "clipboard map");
        auto &clip = *::new (memory.p) Exchange{};
        client.clip = &clip;
        Surface target{};
        {
            os::Map editor_memory(sizeof(Browser));
            expect(editor_memory.p, "Wayland editor memory");
            auto &app = *::new (editor_memory.p) Browser{};
            app.prompt(Dialog::Rename, "Rename", "name.txt");
            app.screen.resize(132, 36);
            app.paint_field(1, 1, 32);
            client.input_method = 10;
            auto ingest = [&](int expected) {
                auto event = client.read_event(100, target);
                expect(event.key == expected, "Wayland input event ordering");
                if (expected == Composition) client.apply_input(app);
            };
            auto request = [&](U32 opcode) {
                U32 data[1026]{};
                expect(os::sys(__NR_read, peer.socket.n, data, 8) == 8 && data[0] == 10 &&
                           (data[1] & 65535) == opcode,
                       "Wayland input request opcode");
                auto length = (data[1] >> 16) - 8;
                expect(length <= 4096 && (!length || os::sys(__NR_read, peer.socket.n, data + 2,
                                                             length) == long(length)),
                       "Wayland input request body");
                if (opcode == 3)
                    expect(data[2] == 9 && !__builtin_memcmp(data + 3, "name.txt", 9) &&
                               data[6] == 4 && data[7] == 0,
                           "UTF-8 surrounding text and selection");
            };
            expect(peer.send(10, 0, 8), "enter editor");
            ingest(Composition);
            client.update_input(app);
            for (U32 op : {1, 5, 3, 6, 7}) request(op);
            expect(client.input_serial_sent == 1, "editor enable commit");
            U32 preview[]{4, 0, 0, 3};
            __builtin_memcpy(preview + 1, "あ", 3);
            expect(peer.message(10, 2, preview, 4) && peer.send(10, 5, 1), "offer composing text");
            ingest(0);
            ingest(Composition);
            app.paint_field(1, 1, 32);
            expect(app.input.view() == "name.txt" && app.composition.view() == "あ" &&
                       app.caret == 4 && app.anchor == 0,
                   "composition leaves the filename intact");
            expect(peer.string(10, 3, "日本") && peer.send(10, 5, 1), "offer committed text");
            ingest(0);
            expect(app.input.view() == "name.txt", "hold input until done");
            ingest(Composition);
            expect(app.input.view() == "日本.txt" && app.caret == 6 && app.composition.empty(),
                   "replace selection on commit");
            expect(peer.send(10, 4, 1, 0) && peer.string(10, 3, "!") && peer.send(10, 5, 1),
                   "invalid UTF-8 delete");
            ingest(0);
            ingest(0);
            ingest(Composition);
            expect(app.input.view() == "日本.txt", "partial character rejected atomically");
            expect(peer.send(10, 4, 3, 1) && peer.string(10, 3, "é.") && peer.send(10, 5, 0),
                   "combined edit");
            ingest(0);
            ingest(0);
            ingest(Composition);
            expect(app.input.view() == "日é.txt" && !client.synchronised,
                   "delete before and after, then insert");
            expect(peer.send(10, 5, 1), "synchronise editor");
            ingest(Composition);
            expect(client.synchronised, "acknowledge latest serial");
            app.prompt(Dialog::Password, "Secret");
            client.update_input(app);
            request(2);
            request(7);
            expect(!client.editor && client.context.empty(),
                   "disable composition for private input");
            expect(peer.send(10, 1, 8), "leave editor");
            ingest(Composition);
            expect(!client.input_focus, "clear input focus");
            app.~Browser();
            std::puts(
                "Passed Wayland text input v3 preedit, commit, deletion, focus and private fields");
        }
        expect(client.begin_tab_drag() && !client.drag_token.empty(), "start tagged tab drag");
        expect(peer.send(7, 0, 88) && peer.string(88, 0, client.drag_token) &&
                   peer.send(7, 1, 22, 8, 0, 0, 88) && peer.send(7, 3, 123, 256, 512) &&
                   peer.send(7, 2),
               "offer a tab and move away");
        for (unsigned i = 0; i < 5; i++)
            expect(!client.read_event(100, target).key, "motion and leave must not move the tab");
        expect(!client.drag_offer && client.accepted_token.empty() && client.drag_source,
               "the source remains live after leaving");
        expect(peer.send(7, 0, 89) && peer.string(89, 0, client.drag_token) &&
                   peer.send(7, 1, 23, 8, 0, 0, 89) && peer.send(7, 3, 124, 384, 256) &&
                   peer.send(7, 4),
               "offer a tab and drop it");
        for (unsigned i = 0; i < 4; i++)
            expect(!client.read_event(100, target).key, "negotiate Wayland drop");
        expect(client.read_event(100, target).key == WaylandTabDrop &&
                   client.accepted_token.view() == client.drag_token.view() && !client.drag_offer,
               "Wayland drop consumes the offer exactly once");
        client.finish_tab_drag();
        expect(peer.send(7, 2) && !client.read_event(100, target).key && !client.drag_offer,
               "leave cleans up the offer");
        clip.allow_drop = true;
        expect(peer.send(7, 0, 90) && peer.string(90, 0, "text/uri-list") &&
                   peer.send(7, 1, 24, 8, 0, 0, 90) && peer.send(7, 3, 125, 384, 256) &&
                   peer.send(7, 4),
               "offer a file");
        for (unsigned i = 0; i < 4; ++i)
            expect(!client.read_event(100, target).key && !client.transfer,
                   "no file request before release");
        expect(!client.read_event(100, target).key && client.transfer && !client.drag_offer &&
                   client.dropping,
               "request a file only on drop");
        client.transfer.reset();
        client.dropping = false;
        client.source = 11;
        for (unsigned i = 0; i < Exchange::limit; ++i) clip.plain.ch(char('a' + i % 26));
        int pipes[2];
        expect(!os::sys(__NR_pipe2, pipes, O_CLOEXEC | O_NONBLOCK), "clipboard data pipe");
        os::Fd receiver(pipes[0]), sender(pipes[1]);
        expect(peer.string(11, 1, "text/plain", &sender) && !client.read_event(100, target).key,
               "receive send request");
        sender.reset();
        client.transfer.reset(receiver.release());
        client.paste_timeout = os::now() + 5000;
        Event result{};
        for (unsigned n = 0; n < 512 && !result.key; ++n) result = client.next(0, target);
        expect(result.key == Received && clip.received.view() == clip.plain.view() &&
                   !client.outgoing,
               "complete 256 KB transfer in the same event loop");
        expect(!os::sys(__NR_pipe2, pipes, O_CLOEXEC), "cancelled pipe");
        sender.reset(pipes[1]);
        receiver.reset(pipes[0]);
        receiver.reset();
        expect(peer.string(11, 1, "text/plain", &sender) && !client.read_event(100, target).key &&
                   !client.outgoing,
               "ignore disconnected clipboard reader");
        std::puts(
            "Passed Wayland tab protocol, asynchronous 256 KB clipboard and early reader exit");
        return 0;
    }
    if (argc == 2 && files::View(argv[1]) == "--check-font") {
        using namespace files;
        for (auto scale : {96, 144, 192}) {
            Line resources("Xft.dpi: ");
            resources.number(scale);
            Typography faces;
            if (!faces.open(resources, 21) || faces.scale != unsigned(scale * 100 / 96) ||
                faces.width != (9 * scale + 48) / 96)
                return 1;
            for (auto code : {'A' + 0, 0xe4, 0x00f8, 'z' + 0})
                for (unsigned role = 0; role < 3; ++role) {
                    auto mask = faces.mask(U16(code), role);
                    unsigned ink = 0;
                    for (int i = 0; i < faces.width * faces.height; ++i) {
                        if (mask[i] > 16) return 1;
                        ink += mask[i];
                    }
                    if (ink < unsigned(scale)) return 1;
                }
        }
        return 0;
    }
    if (argc == 3 && files::View(argv[1]) == "--qualify") return interaction(argc, argv);
    return run(argc, argv);
}
