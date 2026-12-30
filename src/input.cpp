// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"

#include "privacy.hpp"
#include "inspection.hpp"
#include "labels.hpp"
#include "index.hpp"
#include "providers.hpp"
namespace files {
using namespace os;
namespace {
struct Choice {
    int action;
    View text;
};
constexpr Choice actions_list[] = {
    {ctrl('o'), "Open with                       Ctrl+O"},
    {ctrl('n'), "New window here                 Ctrl+N"},
    {meta('w') | shift, "Move tab to next window         Alt+Shift+W"},
    {meta('e'), "Terminal here                   Alt+E"},
    {meta('e') | shift, "Terminal in selected folder     Alt+Shift+E"},
    {ctrl('w') | shift, "Open folder in new window       Ctrl+Shift+W"},
    {meta('h'), "Hash or calculate folder size   Alt+H"},
    {meta('v'), "Verify SHA-256                  Alt+V"},
    {meta('4'), "Detail columns                  Alt+4"},
    {meta('5'), "Folder opening behaviour        Alt+5"},
    {meta('p'), "Toggle preview pane             Alt+P"},
    {meta('j') | shift, "Format Volume                   Alt+Shift+J"},
    {meta('t') | shift, "Export tag catalogue            Alt+Shift+T"},
    {meta('i') | shift, "Import tag catalogue            Alt+Shift+I"},
    {meta('j'), "Inspect removable media         Alt+J"},
    {ctrl('9'), "Gallery                         Ctrl+9"},
    {meta('6'), "Thumbnail size                  Alt+6"},
    {meta('7'), "Group by kind or size           Alt+7"},
    {meta('3'), "Thumbnail policy                Alt+3"},
    {meta('n'), "Create from template            Alt+N"},
    {meta('m'), "Batch rename                    Alt+M"},
    {meta(DeleteKey), "Empty Trash                     Alt+Delete"},
    {ctrl('u') | shift, "Undo last single Trash          Ctrl+Shift+U"},
    {meta('t'), "Edit selected tags              Alt+T"},
    {meta('u'), "Toggle indexed location         Alt+U"},
    {meta('x'), "Search indexed locations        Alt+X"},
    {meta('q'), "Save this search                Alt+Q"},
    {meta('g'), "Saved searches                  Alt+G"},
    {ctrl('p') | shift, "Transfers                      Ctrl+Shift+P"},
    {F11, "Compare two files               F11"},
    {ctrl('t') | shift, "Reopen tab                      Ctrl+Shift+T"},
    {ctrl('d') | shift, "Duplicate tab                   Ctrl+Shift+D"},
    {meta('s'), "Select by pattern               Alt+S"},
    {meta('i'), "Invert selection                Alt+I"},
    {meta('c'), "Duplicate here                  Alt+C"},
    {meta('d'), "Label this bookmark             Alt+D"},
    {meta('b'), "Pin selected item               Alt+B"},
    {meta('r'), "Clear Recent                    Alt+R"},
    {F2, "Rename                          F2"},
    {F3, "Quick look                      Space"},
    {meta(Enter), "Properties                      Alt+Enter"},
    {ctrl('c'), "Copy                            Ctrl+C"},
    {ctrl('c') | shift, "Copy as path                    Ctrl+Shift+C"},
    {ctrl('c') | alt, "Copy as URI                     Ctrl+Alt+C"},
    {ctrl('x'), "Cut                             Ctrl+X"},
    {ctrl('v'), "Paste                           Ctrl+V"},
    {ctrl('y'), "Copy to folder                  Ctrl+Y"},
    {F6, "Move to folder                  F6"},
    {F7, "New folder                      F7"},
    {meta(ctrl('n')), "New empty file                  Ctrl+Alt+N"},
    {ctrl('s'), "New sparse file                 Ctrl+S"},
    {ctrl('k'), "Create symbolic link            Ctrl+K"},
    {ctrl('j'), "Create hard link                Ctrl+J"},
    {meta('y'), "Edit access ACL                 Alt+Y"},
    {meta('y') | shift, "Edit default ACL                Alt+Shift+Y"},
    {meta('o'), "Change ownership                Alt+O"},
    {ctrl('m'), "Change permissions              Ctrl+M"},
    {meta('z'), "Add to existing ZIP             Alt+Z"},
    {meta('a'), "Copy member out of archive      Alt+A"},
    {ctrl('z') | shift, "Create TAR                      Ctrl+Shift+Z"},
    {ctrl('z'), "Create ZIP                      Ctrl+Z"},
    {ctrl('e'), "Extract archive                     Ctrl+E"},
    {F8, "Move to Trash                   Delete"},
    {ctrl('u'), "Restore from Trash              Ctrl+U"},
    {shift | DeleteKey, "Delete permanently              Shift+Delete"},
    {F4, "Search in subfolders            F4"},
    {F9, "Split view                      F9"},
    {ctrl('d'), "Toggle bookmark                 Ctrl+D"},
    {ctrl('p'), "Toggle private folder           Ctrl+P"},
    {F10 | shift, "Open System Settings            Shift+F10"},
    {F10, "Change appearance               F10"},
    {F1, "Keyboard shortcuts              F1"}};
constexpr View help =
    "Navigate\n"
    "Enter opens a folder or previews a file. Backspace goes up.\n"
    "Alt+Left / Right goes back and forward. Ctrl+L edits a path.\n"
    "Ctrl+T opens a tab, Ctrl+W closes it. Ctrl+PageUp / PageDown switches tabs.\n"
    "F9 splits the view. Tab changes the active side.\n\n"
    "Find\n"
    "Ctrl+F filters this folder. F4 searches below it. Esc clears.\n"
    "Use =name, *.txt, file:notes, dir:work, text:words or >4096 and <4096 for size.\n"
    "Use dup: for duplicates, uid:1000, since: or before: with Unix seconds.\n"
    "Alt+U adds or removes this index root. Alt+X searches all indexed locations.\n"
    "F11 compares two selected files.\n"
    "Enter reveals a search result in its parent folder.\n\n"
    "Ctrl+P excludes this folder from search and Recent, or removes its exclusion.\n"
    "Organise\n"
    "Insert toggles selection. Shift+arrows extends it. Ctrl+A selects all.\n"
    "Ctrl+C / X / V copies, cuts and pastes inside Files. F2 renames.\n"
    "F7 creates a folder. F8 moves to Trash. Ctrl+U restores.\n"
    "F3 previews a file. Alt+Enter shows properties.\n\n"
    "Alt+J opens device actions. Alt+O changes ownership.\n"
    "Alt+Z adds to a ZIP. Alt+A copies one member out of an archive.\n"
    "Appearance\n"
    "Ctrl+1, 2 or 3 changes view. Ctrl+B toggles Places. Ctrl+H shows hidden files.\n"
    "F10 changes the theme. Ctrl+G sorts folders first. Ctrl+I toggles extensions.\n"
    "F5 refreshes. F12 opens the action menu. Ctrl+Q quits.";
} // namespace
void Browser::menu() {
    action_count = menu_pos = 0;
    body.reset();
    static_assert(sizeof(actions_list) / sizeof(Choice) <= sizeof(actions) / sizeof(actions[0]));
    for (const auto &option : actions_list) {
        actions[action_count++] = option.action;
        auto gap = option.text.find("  ");
        if (gap == View::npos)
            body.add(tr(option.text));
        else {
            auto value = tr(part(option.text, 0, gap));
            auto hint = part(option.text, gap);
            while (hint.starts_with(' ')) hint.remove_prefix(1);
            body.add(value);
            for (size_t n = value.size(); n <= 32; ++n) body.ch(' ');
            body.add(hint);
        }
        body.ch('\n');
    }
    title.assign(tr("File actions"));
    dialog = Dialog::Menu;
    scroll = 0;
    redraw = true;
}
void Browser::inspect_item(bool preview) {
    auto &l = list();
    if (!l.size) return;
    dialog = Dialog::None;
    if (preview && regular(l.item(l.cursor).id) && archive_suffix(l.name(l.cursor))) {
        inspect_deep({}, true);
        return;
    }
    look(preview ? Read::Preview : Read::Properties);
}
void Browser::display_item(bool preview) {
    auto &l = list();
    if (!l.size) return;
    auto target = l.full(l.cursor);
    Info id{};
    if (os::stat(target, id) || !stable(id, l.item(l.cursor).id)) {
        notice("Item changed. Refresh the folder.");
        return;
    }
    dialog = Dialog::Preview;
    preview_image.path.reset();
    title.assign(printable_path(base(target)));
    body.reset();
    scroll = 0;
    if (!preview || !regular(id)) {
        body.add(tr("Path           "))
            .add(printable_path(target))
            .add(tr("\nType           "))
            .add(tr(folder(id)    ? "Folder"
                    : link(id)    ? "Symbolic link"
                    : regular(id) ? "Regular file"
                                  : "Special item"))
            .add(tr("\nSize           "))
            .number(id.st_size)
            .add(tr(" bytes\nDisk usage     "))
            .number(id.st_blocks * 512)
            .add(tr(" bytes"))
            .add(tr("\nPermissions    "))
            .number(id.st_mode & 07777, 8, 4)
            .add(tr("\nOwner / group  "))
            .number(id.st_uid)
            .add(" / ")
            .number(id.st_gid)
            .add(tr("\nModified       "))
            .add(presentation.show(long(id.st_mtime), true))
            .add(tr("\nDevice         "))
            .number(id.st_dev)
            .add(tr("\nInode          "))
            .number(id.st_ino);
        auto &row = l.item(l.cursor);
        body.add(tr("\nCreated        "))
            .add(row.birth_known ? presentation.show(row.birth, true).view() : tr("Unknown"));
        if (auto v = volumes.containing(target)) {
            if (v->named) body.add(tr("\nVolume label   ")).add(printable_path(v->label));
            body.add(tr("\nMounted at     "))
                .add(v->root)
                .add(tr("\nFilesystem     "))
                .add(v->type_label)
                .add(v->read_only ? tr(" (read only)") : "")
                .add(v->remote ? tr(" (remote)") : "")
                .add(v->removable ? tr(" (removable)") : "");
        }
        describe_attributes(target, id, body);
        if (presentation.fallback)
            body.add(tr("\nDisplay        Check the system time policy and selected resources."));
        Labels labels;
        if (!labels.load() && !labels.lookup(target).empty())
            body.add(tr("\nTags           ")).add(labels.lookup(target));
        if (link(id)) {
            if (row.broken) body.add(tr("\nBroken link"));
            char buf[4096];
            auto n = sys(__NR_readlinkat, AT_FDCWD, target.c(), buf, sizeof buf);
            if (n > 0) body.add(tr("\nLink target    ")).add(View(buf, size_t(n)));
        }
        if (path() == trash_folder().view()) {
            Path original;
            if (original_path(target, original)) body.add(tr("\nOriginal       ")).add(original);
        }
        return;
    }
    if (image_allowed(target) && image_name(target)) {
        preview_image = {target, id};
        body.assign(tr("Preparing image..."));
        return;
    }
    auto input_file = os::open(target);
    Info held{};
    if (!input_file || !inspect(input_file.n, held) || !stable(id, held)) {
        body.add(tr("Cannot open this file."));
        return;
    }
    char bytes[30000];
    auto count = read(input_file.n, bytes, sizeof bytes);
    if (count < 0) {
        body.add(tr("Read failed."));
        return;
    }
    View sample(bytes, size_t(count));
    if (valid_utf8(sample) && sample.find('\0') == sample.npos) {
        body.add(sample);
        if (id.st_size > count) body.add(tr("\n\n[Preview limited to 30,000 bytes]"));
    } else {
        for (size_t i = 0; i < min(sample.size(), size_t(4096)); i += 16) {
            body.number(i, 16, 8).add("   ");
            auto line = part(sample, i, 16);
            for (char c : line) body.number(Byte(c), 16, 2).ch(' ');
            body.add("  ");
            for (char c : line) body.ch(c >= 32 && c < 127 ? c : '.');
            body.ch('\n');
        }
    }
    if (body.empty()) body.add(tr("Empty file"));
}
void Browser::traverse(bool backwards) {
    // The current list starts each cycle. In a split window a forward Tab
    // reaches the other list first. Reverse traversal follows the same ring.
    if (!traversing) {
        first_pane = tab().active;
        traversing = true;
    }
    int ring[512]{};
    unsigned count = 0;
    ring[count++] = pane_hit + int(first_pane);
    if (tab().split) ring[count++] = pane_hit + int(1 - first_pane);
    for (int y = 0; y < screen.h; y++)
        for (int x = 0; x < screen.w && count < 512; x++) {
            int hit = screen.grid[y][x].hit;
            if (!hit || (x && hit == screen.grid[y][x - 1].hit) ||
                (hit >= row_hit && hit < crumb_hit) || hit == pane_hit || hit == pane_hit + 1)
                continue;
            unsigned i = 0;
            while (i < count && ring[i] != hit) ++i;
            if (i == count) ring[count++] = hit;
        }
    int here = key_focus ? key_focus : pane_hit + int(tab().active);
    unsigned i = 0;
    while (i < count && ring[i] != here) ++i;
    auto next = ring[(i + (backwards ? count - 1 : 1)) % count];
    if (next == pane_hit || next == pane_hit + 1) {
        tab().active = unsigned(next - pane_hit);
        key_focus = 0;
        schedule();
    } else
        key_focus = next;
}
void Browser::input_event(Event event) {
    redraw = true;
    int k = event.key, key = k & 65535;
    bool ctrl_down = k & control, ext = k & shift;
    if (key == Close && waiting) {
        notice("Transfers are waiting. Ctrl+Shift+P opens the queue.");
        return;
    }
    if (key == Close) {
        running = false;
        return;
    }
    if (key == Redraw || !key) return;
    if (dialog == Dialog::None && (k == TabKey || k == (TabKey | shift))) {
        traverse(k & shift);
        return;
    }
    if (key != Motion && key != Release) {
        int focused = key_focus;
        key_focus = 0;
        traversing = false;
        if (focused && dialog == Dialog::None) {
            if (k == Esc) return;
            if (k == Enter || k == ' ') {
                for (int y = 0; y < screen.h; y++)
                    for (int x = 0; x < screen.w; x++)
                        if (screen.grid[y][x].hit == focused) {
                            input_event({Click, x, y, 0});
                            return;
                        }
                return;
            }
        }
    }
    int hit = 0;
    if ((key == Click || key == Motion || key == Release) && event.y >= 0 && event.x >= 0 &&
        event.x < screen.w && event.y < screen.h)
        hit = screen.grid[event.y][event.x].hit;
    if (dialog == Dialog::Password) {
        if (k == Esc || hit == Esc) {
            dismiss();
            return;
        }
        if (k == Enter || hit == Enter) {
            if (password.used) start();
            return;
        }
        if (k == Back) {
            password.back();
            return;
        }
        if (k == Typed || (k >= 32 && k < 127)) {
            if (!password.append(k == Typed ? event.scalar : U32(k))) {
                dismiss();
                notice("Password too long or unsupported character.");
            }
        }
        return;
    }
    if (key == IncomingDrop) {
        if (!exchange.allow_drop || dialog != Dialog::None || worker || pane().recursive) return;
        paste_target.assign(path());
        awaiting_paste = true;
        receive();
        return;
    }
    if (key == Received) {
        if (exchange.text_request) {
            exchange.text_request = false;
            if (dialog == Dialog::TagImport) {
                catalogue_file.reset();
                prompt(Dialog::TagReplace, "Replace the whole tag catalogue    /    Type REPLACE");
            }
            return;
        }
        receive();
        return;
    }
    if (key == PasteFailed) {
        if (exchange.text_request) {
            exchange.text_request = false;
            notice("Clipboard text unavailable.");
        }
        if (awaiting_paste) notice("No compatible file list on the desktop clipboard.");
        awaiting_paste = false;
        return;
    }
    if (key == Motion || key == Release) {
        if (dialog == Dialog::None) pointer(event, hit);
        return;
    }
    awaiting_paste = false;
    down = 0;
    dragging = deferred = band = false;
    if (dialog == Dialog::Program) {
        if (k == Esc || hit == Esc) {
            dismiss();
            return;
        }
        if (k == 'v' || k == Enter || hit == Enter || k == F3) {
            dismiss();
            inspect_item(true);
            return;
        }
        if (k == 'r' && apps.policy.can_run) {
            dismiss();
            auto current = volumes.containing(apps.file.path);
            if (!current || current->remote || current->removable || volumes.clipped) {
                notice("Run is unavailable on this volume.");
                return;
            }
            if (auto rc = apps.execute())
                show(Dialog::Info, "Could not run this file", describe(rc));
            else
                notice("Program started.");
        }
        return;
    }
    if (dialog == Dialog::OpenWith) {
        if (k == Esc) {
            dialog = Dialog::None;
            return;
        }
        if (k == Down || k == WheelDown) menu_pos = min(menu_pos + 1, apps.count - 1);
        if (k == Up || k == WheelUp) {
            if (menu_pos) --menu_pos;
        }
        if (key == Click && hit >= menu_hit && hit < menu_hit + int(apps.count)) {
            menu_pos = unsigned(hit - menu_hit);
            k = Enter;
        }
        if (key == Click && hit == Esc) dialog = Dialog::None;
        if (k == Enter || k == ctrl(Enter) || hit == Enter) choose_app(k == ctrl(Enter));
        return;
    }
    if (dialog != Dialog::None) {
        if (k == Esc) {
            dismiss();
            return;
        }
        if (dialog == Dialog::TagExport && k == ctrl('c')) {
            Labels labels;
            Fd fd(sys(__NR_memfd_create, "Files-tags", 1));
            Info id{};
            if (!fd || labels.load() || labels.persist(true, fd.n) || !inspect(fd.n, id) ||
                id.st_size <= 0 || U64(id.st_size) > Exchange::limit ||
                !pread(fd.n, exchange.plain.data, id.st_size, 0)) {
                notice("Export tags to a file instead.");
                return;
            }
            exchange.plain.used = id.st_size;
            exchange.plain.data[id.st_size] = 0;
            exchange.plain.good = true;
            exchange.sending_files = false;
            exchange.owned = true;
            exchange.publish = exchange.enabled;
            clipboard.count = 0;
            dismiss();
            notice(exchange.enabled ? tr("Copied text to the desktop clipboard.")
                                    : tr("No desktop clipboard in terminal mode."));
            return;
        }
        if (dialog == Dialog::TagImport && k == ctrl('v')) {
            if (exchange.owned && !exchange.sending_files && !exchange.plain.empty()) {
                exchange.received = exchange.plain;
                catalogue_file.reset();
                prompt(Dialog::TagReplace, "Replace the whole tag catalogue    /    Type REPLACE");
            } else if (exchange.enabled) {
                exchange.text_request = true;
                exchange.request = true;
            } else
                notice("No desktop clipboard in terminal mode.");
            return;
        }
        if (dialog == Dialog::Queue && k == DeleteKey && waiting) {
            queue[(first_job + waiting - 1) % 8].release();
            --waiting;
            operation_list();
            return;
        }
        if (dialog == Dialog::Retry && k == 'c' && work.op == Op::Copy && channel &&
            channel->result.metadata_failure) {
            work.contents_only = true;
            retry_transfer();
            return;
        }
        if (dialog == Dialog::Retry && k == 'r') {
            retry_transfer();
            return;
        }
        if (dialog == Dialog::Menu || dialog == Dialog::Bookmark ||
            dialog == Dialog::FormatChoices) {
            if (key == Click && (hit == Esc || hit == Enter)) {
                if (hit == Esc) {
                    dismiss();
                    return;
                }
                k = Enter;
            }
            if (key == Click && hit >= menu_hit && hit < menu_hit + int(action_count)) {
                menu_pos = unsigned(hit - menu_hit);
                k = Enter;
            }
            if (k == Up || k == WheelUp) {
                if (menu_pos) --menu_pos;
                return;
            }
            if (k == Down || k == WheelDown) {
                menu_pos = min(action_count - 1, menu_pos + 1);
                return;
            }
            if (k != Enter) return;
            if (dialog == Dialog::Bookmark) {
                dialog = Dialog::None;
                unsigned i = edited_pin;
                if (i >= state.pinned) return;
                if (menu_pos < 2)
                    jump(state.bookmarks[i], &state.pinned_ids[i], menu_pos == 0, menu_pos == 1);
                else if (menu_pos == 2 || menu_pos == 5)
                    pin(state.bookmarks[i], menu_pos == 2);
                else if ((menu_pos == 3 && i) || (menu_pos == 4 && i + 1 < state.pinned)) {
                    state.swap_pins(i, menu_pos == 3 ? i - 1 : i + 1);
                    schedule();
                }
                return;
            }
            if (dialog == Dialog::FormatChoices) {
                format_step(dialog);
                return;
            }
            auto next = actions[menu_pos];
            dialog = Dialog::None;
            input_event({next});
            return;
        }
        if (key == Click) {
            if (hit == Esc) {
                dismiss();
                return;
            }
            if (hit == Enter)
                k = Enter;
            else
                return;
        }
        if (dialog == Dialog::SignIn) {
            if (k == Enter) {
                Path uri(platform_target);
                dismiss();
                request_service("sign-in", uri);
            }
            return;
        }
        if (dialog == Dialog::Devices && k == 'f') {
            begin_format();
            return;
        }
        if (dialog == Dialog::Devices && (k == 'm' || k == 'u' || k == 'e' || k == 'p')) {
            prompt(Dialog::DeviceRequest,
                   "Confirm the action and device    /    Enter requests OS authorisation",
                   k == 'm'   ? "mount /dev/"
                   : k == 'u' ? "unmount /dev/"
                   : k == 'e' ? "eject /dev/"
                              : "power-off /dev/");
            return;
        }
        if (dialog == Dialog::Preview && (k == Left || k == Right)) {
            list().move(int(list().cursor) + (k == Left ? -1 : 1), false);
            inspect_item(true);
            return;
        }
        if (k == ctrl('c') &&
            (dialog == Dialog::Info || dialog == Dialog::Devices || dialog == Dialog::Preview)) {
            publish(3);
            return;
        }
        if (dialog == Dialog::Retry || dialog == Dialog::Queue || dialog == Dialog::Help ||
            dialog == Dialog::Info || dialog == Dialog::Devices || dialog == Dialog::Preview) {
            if (k == Down || k == WheelDown || k == PgDown)
                scroll += k == PgDown ? 10 : 2;
            else if (k == Up || k == WheelUp || k == PgUp)
                scroll = max(0, scroll - (k == PgUp ? 10 : 2));
            else if (k == ' ' || k == Enter || k == F3)
                dialog = Dialog::None;
            return;
        }
        if (dialog == Dialog::BatchConfirm) {
            if (k == Enter)
                start();
            else if (k == Down || k == PgDown)
                scroll += k == Down ? 1 : 10;
            else if (k == Up || k == PgUp)
                scroll = max(0, scroll - (k == Up ? 1 : 10));
            return;
        }
        if (dialog == Dialog::Trash || dialog == Dialog::Erase || dialog == Dialog::Transfer) {
            if (k == Enter || k == 'y') start();
            return;
        }
        if (dialog == Dialog::Conflict) {
            if (k == 'm' && !work.contents_only && work.op == Op::Copy && work.count == 1 &&
                folder(work.items[0].id) && folder(work.confirmed.entries[0])) {
                work.conflict = Conflict::Merge;
                start();
                return;
            }
            if (k == 'r' && !work.contents_only && work.op != Op::Restore) {
                work.conflict = Conflict::Replace;
                Text<32768> details(tr("Replacing a folder removes its contents. Conflicts in "));
                details.add(work.destination).add("\n");
                for (unsigned i = 0; i < work.count && details.used < 30000; ++i) {
                    if (!work.confirmed.present[i]) continue;
                    details.add("\n").add(base(work.items[i].path));
                }
                show(Dialog::Erase, "Replace existing items?", details);
            } else if (k == 'k' || k == 's') {
                work.conflict = k == 'k' ? Conflict::Keep : Conflict::Skip;
                start();
            }
            return;
        }
        if (k == Enter) {
            complete();
            return;
        }
        edit_field(event);
        return;
    }
    auto &l = list();
    auto &p = pane();
    if ((key == WheelUp || key == WheelDown) && state.sidebar && screen.w >= 85 && event.y >= 4 &&
        event.x >= 0 && event.x < min(int(state.width), screen.w / 3)) {
        side_scroll = max(0, min(side_end, side_scroll + (key == WheelUp ? -3 : 3)));
        return;
    }
    if (key == Click) {
        if (hit == WheelDown || hit == WheelUp) {
            side_scroll = max(0, min(side_end, side_scroll + (hit == WheelUp ? -3 : 3)));
            return;
        }
        if (event.button == 3 && hit < row_hit &&
            (hit < pin_hit || hit >= pin_hit + int(state.pinned))) {
            menu();
            return;
        }
        if (event.button == 8 || event.button == 9) {
            step(event.button == 8 ? -1 : 1);
            return;
        }
        if (hit >= pane_hit && hit <= pane_hit + int(tab().split)) {
            tab().active = unsigned(hit - pane_hit);
            if (event.button == 1 && exchange.enabled) {
                down = hit;
                from_x = event.x;
                from_y = event.y;
                band = true;
                list().clear();
            }
            return;
        }
        if (hit >= crumb_hit) {
            unsigned part_id = unsigned(hit - crumb_hit);
            unsigned side = part_id / crumb_side;
            if (side <= unsigned(tab().split)) {
                tab().active = side;
                go(part(path(), 0, part_id % crumb_side));
            }
            return;
        }
        if (hit >= row_hit) {
            unsigned n = unsigned(hit - row_hit);
            unsigned side = n / side_stride;
            n %= side_stride;
            if (side > unsigned(tab().split) || n >= lists[side].size) return;
            tab().active = side;
            auto &target = lists[side];
            if (ctrl_down) {
                target.cursor = n;
                target.mark(n, !target.item(n).marked);
            } else if (event.button == 1 && exchange.enabled && target.item(n).marked && !ext) {
                target.cursor = n;
                deferred = true;
            } else if (event.button != 3 || !target.item(n).marked)
                target.move(int(n), ext);
            if (event.button == 3) {
                menu();
                return;
            }
            if (event.button == 1 && exchange.enabled) {
                down = hit;
                from_x = event.x;
                from_y = event.y;
                return;
            }
            if (!ctrl_down && !ext &&
                (state.single_click || (last_hit == hit && now() - last_click < 400))) {
                last_click = 0;
                activate();
            } else {
                last_click = now();
                last_hit = hit;
            }
            return;
        }
        if (hit >= volume_hit && hit < volume_hit + int(volumes.count)) {
            go(volumes.rows[hit - volume_hit].root);
            return;
        }
        if (hit >= recent_hit && hit < recent_hit + int(state.recents)) {
            jump(state.recent[hit - recent_hit]);
            return;
        }
        if (hit >= pin_hit && hit < pin_hit + int(state.pinned)) {
            unsigned i = unsigned(hit - pin_hit);
            if (exchange.enabled && event.button == 1 && !ctrl_down && !ext) {
                down = hit;
                from_x = event.x;
                from_y = event.y;
                return;
            }
            if (event.button == 3) {
                edited_pin = i;
                title.assign(tr("Bookmark options"));
                body.reset();
                for (auto option : {"Open in new tab", "Open in new window", "Rename label",
                                    "Move up", "Move down", "Remove bookmark"})
                    body.add(tr(option)).ch('\n');
                menu_pos = scroll = 0;
                action_count = 6;
                dialog = Dialog::Bookmark;
                return;
            }
            if (event.button == 2) {
                jump(state.bookmarks[i], &state.pinned_ids[i], true);
                return;
            }
            if (ctrl_down) {
                pin(state.bookmarks[i], true);
            } else if (ext) {
                state.swap_pins(i, i ? i - 1 : i);
                schedule();
            } else
                jump(state.bookmarks[i], &state.pinned_ids[i]);
            return;
        }
        if (hit >= place_hit && hit < place_hit + 7) {
            if (hit == place_hit + 6 && !private_dir(special[6])) {
                notice("Trash is unavailable.");
                return;
            }
            go(special[hit - place_hit]);
            return;
        }
        if (hit >= tab_hit && hit < tab_hit + int(state.count)) {
            save_view();
            unsigned selected = unsigned(hit - tab_hit);
            if (state.active != selected) {
                state.active = selected;
                refresh(true);
            }
            if (event.button == 1 && exchange.enabled) {
                down = hit;
                from_x = event.x;
                from_y = event.y;
            }
            return;
        }
        if (hit > 0) input_event({hit});
        return;
    }
    if (valid_remote(path()) && (k == Enter || k == F5)) {
        open_location(path());
        return;
    }
    if (worker && k == ' ') {
        __atomic_fetch_xor(&channel->paused, 1u, __ATOMIC_ACQ_REL);
        return;
    }
    if (k == (ctrl('p') | shift)) {
        operation_list();
        return;
    }
    if (k == ctrl('q')) {
        if (waiting) {
            operation_list();
            return;
        }
        running = false;
        return;
    }
    if (k == Esc) {
        if (probe.pid) {
            probe.cancel();
            notice("Cancelled.");
            return;
        }
        if (worker)
            __atomic_store_n(&channel->stop, 1, __ATOMIC_RELEASE);
        else if (!p.filter.empty() || p.recursive) {
            p.filter.reset();
            p.scope.count = 0;
            p.recursive = false;
            refresh();
        } else if (l.loading) {
            l.cancel();
            notice("Cancelled.");
        } else {
            l.clear();
            status.reset();
        }
        return;
    }
    if (k == (ctrl('t') | shift) || k == (ctrl('d') | shift) || k == (ctrl(PgUp) | shift) ||
        k == (ctrl(PgDown) | shift)) {
        tab_action(k);
        return;
    }
    if (k == ctrl('o')) {
        open_file(true);
        return;
    }
    if (k == meta('e') || k == (meta('e') | shift)) {
        bool selected = (k & shift) != 0;
        if (selected && (!l.size || !folder(l.item(l.cursor).id))) {
            notice("Select a folder.");
            return;
        }
        long rc = selected ? open_terminal(l.full(l.cursor), &l.item(l.cursor).id)
                           : open_terminal(path());
        if (rc)
            notice(rc == -ENOENT
                       ? View(tr("Folder or terminal not found. Set TERMINAL to an absolute "
                                 "executable path."))
                       : describe(rc));
        return;
    }
    if (k == (meta('w') | shift)) {
        request_window(path(), true);
        return;
    }
    if (k == ctrl('n') || k == meta('w') || k == (ctrl('w') | shift)) {
        Path target(path());
        if (k == (ctrl('w') | shift)) {
            if (!l.size || !folder(l.item(l.cursor).id)) {
                notice("Select a folder.");
                return;
            }
            target = l.full(l.cursor);
        }
        request_window(target);
        return;
    }
    if (k == ctrl('t')) {
        new_tab(path());
        return;
    }
    if (k == ctrl('w')) {
        close_tab();
        return;
    }
    if (k == ctrl(PgUp) || k == ctrl(PgDown) || k == ctrl(TabKey)) {
        save_view();
        state.active = (state.active + (k == ctrl(PgUp) ? state.count - 1 : 1)) % state.count;
        refresh(true);
        return;
    }
    if (k == F9) {
        save_view();
        auto &t = tab();
        t.split = !t.split;
        if (t.split && !t.panes[1].history.length) t.panes[1] = t.panes[0];
        t.active = 0;
        refresh(true);
        return;
    }
    if (k == meta(Left)) {
        step(-1);
        return;
    }
    if (k == meta(Right)) {
        step(1);
        return;
    }
    if (k == meta(Home)) {
        go(home());
        return;
    }
    if (k == Back || k == meta(Up)) {
        go(parent(path()), base(path()));
        return;
    }
    if (k == Enter) {
        activate();
        return;
    }
    if (k == F11) {
        if (l.marked() != 2) {
            notice("Mark two regular files for comparison.");
            return;
        }
        Source objects[2];
        unsigned next = 0;
        for (unsigned i = 0; i < l.size; ++i)
            if (l.item(i).marked) {
                objects[next].path = l.full(i);
                objects[next++].id = l.item(i).id;
            }
        auto result = compare(objects[0], objects[1], true);
        show(Dialog::Info, "File comparison",
             result < 0 ? describe(result)
             : result   ? tr("The contents are byte-for-byte identical.")
                        : tr("The contents differ."));
        return;
    }
    if (k == F1) {
        show(Dialog::Help, "Files   /   Keyboard shortcuts", help);
        return;
    }
    if (k == F12) {
        menu();
        return;
    }
    if (k == meta('l') && l.size && link(l.item(l.cursor).id)) {
        look(Read::Link);
        return;
    }
    if (k == F3 || k == ' ' || k == meta(Enter)) {
        inspect_item(k != meta(Enter));
        return;
    }
    if (k == ctrl('l')) {
        prompt(Dialog::PathEntry, "Location    /    Ctrl+U clears", path());
        return;
    }
    if (k == meta('u')) {
        auto rc = index_root(path(), true, true);
        notice(rc ? describe(rc) : "Indexed locations updated. Alt+X searches them.");
        return;
    }
    if (k == meta('x')) {
        prompt(Dialog::Indexed, "Search all indexed folders");
        return;
    }
    if (k == ctrl('f') || k == '/' || k == F4) {
        prompt(k == F4 ? Dialog::Search : Dialog::Filter,
               k == F4
                   ? tr("Search subfolders    /    =name   *.txt   text:word   dir:work   >4096")
                   : "Filter folder",
               p.filter);
        return;
    }
    if (k == ctrl('a')) {
        for (unsigned i = 0; i < l.size; i++) l.mark(i, true);
        return;
    }
    if (k == Insert && l.size) {
        l.mark(l.cursor, !l.item(l.cursor).marked);
        if (l.cursor + 1 < l.size) l.cursor++;
        return;
    }
    if (k == ctrl('p')) {
        Privacy current;
        if (!current.valid)
            notice(describe(-EUCLEAN));
        else if (!current.toggle(path()))
            notice("Unable to change exclusions. Check parent exclusions and permissions.");
        else {
            state.filter_recent();
            refresh();
            notice(current.permits(path()) ? tr("Folder excluded from search and Recent.")
                                           : tr("Folder exclusion removed."));
            schedule();
        }
        return;
    }
    if (k == ctrl('b')) {
        state.sidebar = !state.sidebar;
        schedule();
        return;
    }
    if (k == (F10 | shift)) {
        if (auto rc = open_settings())
            show(Dialog::Info, "System Settings unavailable", describe(rc));
        return;
    }
    if (k == F10) {
        system_policy.next = 0;
        state.appearance = (state.appearance + 1) % 3;
        schedule();
        return;
    }
    if (k == ctrl('i')) {
        state.options.extensions = !state.options.extensions;
        schedule();
        return;
    }
    if ((k >= ctrl('1') && k <= ctrl('3')) || k == ctrl('9')) {
        p.mode = k == ctrl('9') ? ViewMode::Gallery : ViewMode(k - ctrl('1'));
        auto uri = volumes.uri(path());
        if (!state.set_view(uri.empty() ? path() : uri.view(), p.mode))
            notice("Folder view list full. This view applies to the open pane only.");
        schedule();
        return;
    }
    if (k == ctrl('d') || k == meta('d')) {
        pin(path(), k == meta('d'));
        return;
    }
    if (k == meta('b') && l.size) {
        pin(l.full(l.cursor), false);
        return;
    }
    if (k == meta('i')) {
        for (unsigned i = 0; i < l.size; ++i) l.mark(i, !l.item(i).marked);
        return;
    }
    if (k == meta('s')) {
        prompt(Dialog::Pattern,
               "Select   /   *.txt   file:   dir:   >4096   uid:   since:   before:", "*");
        return;
    }
    if (k == meta('r')) {
        state.recents = 0;
        notice("Recent history cleared.");
        schedule();
        return;
    }
    if (k == meta('1')) {
        state.single_click = !state.single_click;
        notice(state.single_click ? tr("Single click enabled") : tr("Double click enabled"));
        schedule();
        return;
    }
    if (k == (meta('j') | shift)) {
        begin_format();
        return;
    }
    if (k == (meta('t') | shift)) {
        prompt(Dialog::TagExport, "Export tags to a new TSV file    /    Ctrl+C copies TSV",
               "tags.tsv");
        return;
    }
    if (k == (meta('i') | shift)) {
        prompt(Dialog::TagImport, "Import a TSV file    /    Ctrl+V pastes TSV", "tags.tsv");
        return;
    }
    if (k == meta('j')) {
        show(Dialog::Devices,
             "Media    /    M Mount   U Unmount   E Eject   P Power off   F Format", {});
        devices_due = 0;
        return;
    }
    if (k == meta('5')) {
        state.open_policy = (state.open_policy + 1) % 3;
        notice(state.open_policy == 1   ? tr("Open folders in new tabs")
               : state.open_policy == 2 ? tr("Open folders in new windows")
                                        : tr("Open folders in this pane"));
        schedule();
        return;
    }
    if (k == meta('p')) {
        state.preview_pane = !state.preview_pane;
        schedule();
        notice(state.preview_pane ? tr("Preview pane enabled where space permits")
                                  : tr("Preview pane hidden"));
        return;
    }
    if (k == meta('4')) {
        prompt(Dialog::Fields,
               "Detail order and widths    /    type size date created mode owner links used",
               state.fields.config());
        return;
    }
    if (k == meta('6')) {
        state.thumbnail = (state.thumbnail + 1) % 3;
        notice(state.thumbnail == 0   ? "Small thumbnails"
               : state.thumbnail == 1 ? "Medium thumbnails"
                                      : "Large thumbnails");
        schedule();
        return;
    }
    if (k == meta('7')) {
        auto &group = state.options.group;
        group = (group + 1) % 3;
        save_view();
        refresh();
        notice(group == 0 ? "Grouping off" : group == 1 ? "Grouped by kind" : "Grouped by size");
        return;
    }
    if (k == meta('3')) {
        auto &image_policy = state.image_policy;
        schedule();
        image_policy = (image_policy + 1) % 3;
        notice(image_policy == 0   ? "Image thumbnails off"
               : image_policy == 1 ? "Local thumbnails only"
                                   : "Local and mounted network thumbnails");
        return;
    }
    if (k == meta('2')) {
        state.default_view = p.mode;
        schedule();
        notice("Default view saved.");
        return;
    }
    if (k == ctrl('+') || k == ctrl('=') || k == ctrl('-')) {
        state.density = unsigned(max(1, min(3, int(state.density) + (k == ctrl('-') ? -1 : 1))));
        schedule();
        return;
    }
    if (k == meta('[') || k == meta(']')) {
        state.width = unsigned(max(14, min(44, int(state.width) + (k == meta('[') ? -2 : 2))));
        schedule();
        return;
    }
    if (k == ctrl(Enter) && !l.loading && l.marked()) {
        unsigned count = l.marked();
        if (count > state.limit - state.count) {
            notice("Not enough free tabs for all selected folders.");
            return;
        }
        Path folders[Workspace::limit];
        count = 0;
        for (unsigned i = 0; i < l.size; ++i)
            if (l.item(i).marked) {
                auto folder_path = l.full(i);
                if (!folder(l.item(i).id) || folder_path.empty()) {
                    notice("Select available folders only.");
                    return;
                }
                folders[count++] = folder_path;
            }
        save_view();
        for (unsigned i = 0; i < count; ++i) state.add(folders[i]);
        refresh(true);
        schedule();
        return;
    }
    if (k == ctrl(Enter) && l.size && folder(l.item(l.cursor).id)) {
        new_tab(l.full(l.cursor));
        return;
    }
    if (k == meta('f') && !l.loading && l.marked()) {
        if (l.marked() > 32 || pane().recursive) {
            notice("Select up to 32 folders in this location.");
            return;
        }
        SelectionScope selection{};
        for (unsigned i = 0; i < l.size; ++i)
            if (l.item(i).marked) {
                if (!folder(l.item(i).id)) {
                    notice("Select folders only.");
                    return;
                }
                selection.folders[selection.count].assign(l.name(i));
                selection.ids[selection.count++] = l.item(i).id;
            }
        prompt(Dialog::Search, "Search selected folders");
        search_scope = selection;
        return;
    }
    if (k == meta('f') && l.size && folder(l.item(l.cursor).id)) {
        go(l.full(l.cursor));
        prompt(Dialog::Search, "Search this folder");
        return;
    }
    if (k == meta('c') && !worker) {
        if (gather(work, Op::Copy)) {
            work.destination.assign(path());
            work.conflict = Conflict::Keep;
            start();
        }
        return;
    }
    if (k == F5 || k == ctrl('r') || k == ctrl('h') || k == ctrl('g') ||
        (k >= ctrl('4') && k <= ctrl('8'))) {
        save_view();
        if (k == F5) {
            presentation.load();
            reload_providers();
        }
        auto &o = state.options;
        if (k == ctrl('h')) o.hidden = !o.hidden;
        if (k == ctrl('g')) o.folders_first = !o.folders_first;
        if (k >= ctrl('4') && k <= ctrl('8')) {
            auto order = Order(k - ctrl('4'));
            o.reverse = o.sort == order ? !o.reverse : false;
            o.sort = order;
        }
        refresh();
        return;
    }
    if (key == Up || key == Down || key == Left || key == Right || key == Home || key == End ||
        key == PgUp || key == PgDown || key == WheelUp || key == WheelDown) {
        int next = int(l.cursor);
        switch (key) {
        case Home:
            next = 0;
            break;
        case End:
            next = int(l.size) - 1;
            break;
        case Left:
            --next;
            break;
        case Right:
            ++next;
            break;
        case Up:
            next -= columns;
            break;
        case Down:
            next += columns;
            break;
        case PgUp:
            next -= page;
            break;
        case PgDown:
            next += page;
            break;
        case WheelUp:
            next -= 3 * columns;
            break;
        case WheelDown:
            next += 3 * columns;
            break;
        }
        l.move(next, ext);
        return;
    }
    if (worker && (k == ctrl('c') || k == ctrl('x'))) {
        if (gather(clipboard, k == ctrl('x') ? Op::Move : Op::Copy)) publish();
        return;
    }
    if (worker && k == ctrl('v')) {
        enqueue();
        return;
    }
    if (worker) {
        notice("Wait for the active operation, or press Esc to cancel.");
        return;
    }
    if (k == meta('h')) {
        inspect_deep();
        return;
    }
    if (k == meta('v')) {
        prompt(Dialog::Verify, "SHA-256 to verify");
        return;
    }
    if (k == meta('n')) {
        prompt(Dialog::Template, "Template filename in ~/Templates");
        return;
    }
    if (k == meta('m')) {
        capture(Op::Batch);
        return;
    }
    if (k == meta(DeleteKey)) {
        clear_trash();
        return;
    }
    if (k == (ctrl('u') | shift)) {
        if (undo_trash.path.empty()) {
            notice("No recent single Trash operation.");
            return;
        }
        work.items[0] = undo_trash;
        work.count = 1;
        work.op = Op::Restore;
        work.conflict = Conflict::Ask;
        work.confirmed.conflicts = 0;
        start();
        return;
    }
    if (k == meta('t')) {
        if (!l.size || l.loading || l.marked() > batch_limit) {
            notice("Select up to 512 items.");
            return;
        }
        unsigned count = l.marked();
        work.count = 0;
        for (unsigned i = 0; i < l.size; ++i)
            if (count ? l.item(i).marked : i == l.cursor)
                work.items[work.count++] = {l.full(i), l.item(i).id};
        Labels labels;
        if (auto rc = labels.load()) {
            notice(describe(rc));
            return;
        }
        prompt(Dialog::Tags, "Replace tags   /   comma separated   /   clear to remove",
               work.count == 1 ? labels.lookup(work.items[0].path) : View{});
        return;
    }
    if (k == meta('q')) {
        if (p.filter.empty())
            notice("Run a search or apply a filter first.");
        else
            prompt(Dialog::SaveSearch, "Save or update this search by name");
        return;
    }
    if (k == meta('g')) {
        Searches saved;
        if (auto rc = saved.load()) {
            notice(describe(rc));
            return;
        }
        if (!saved.count) {
            notice("No saved searches.");
            return;
        }
        Line list_title(tr("Search    /    "));
        for (unsigned i = 0; i < saved.count && list_title.used < 400; ++i)
            list_title.add(saved.rows[i].name).add("    ");
        prompt(Dialog::Finder, list_title, saved.rows[0].name);
        return;
    }
    if (k == (ctrl('c') | shift) || k == (ctrl('c') | alt)) {
        if (gather(clipboard, Op::Copy)) publish(k & shift ? 1 : 2);
        return;
    }
    if (k == ctrl('v')) {
        if (exchange.enabled && !exchange.owned) {
            awaiting_paste = exchange.request = true;
            paste_target.assign(path());
            notice("Reading the desktop clipboard...");
            return;
        }
        if (!clipboard.count) {
            notice("Copy or cut some items first.");
            return;
        }
        work = clipboard;
        work.destination.assign(path());
        start();
        return;
    }
    switch (k) {
    case ctrl('c'):
        capture(Op::Copy, true);
        break;
    case ctrl('x'):
        capture(Op::Move, true);
        break;
    case ctrl('y'):
        capture(Op::Copy);
        break;
    case F6:
        capture(Op::Move);
        break;
    case F7:
    case ctrl('n') | shift:
        capture(Op::Folder);
        break;
    case meta(ctrl('n')):
        capture(Op::Empty);
        break;
    case ctrl('s'):
        capture(Op::Sparse);
        break;
    case F2:
        capture(l.marked() > 1 ? Op::Batch : Op::Rename);
        break;
    case ctrl('j'):
        capture(Op::HardLink);
        break;
    case ctrl('k'):
        capture(Op::SymLink);
        break;
    case meta('y'):
    case meta('y') | shift:
        capture(ext ? Op::DefaultAcl : Op::AccessAcl);
        return;
    case meta('o'):
        capture(Op::Owner);
        break;
    case ctrl('m'):
        capture(Op::Mode);
        break;
    case F8:
    case DeleteKey:
        capture(Op::Trash);
        break;
    case DeleteKey | shift:
        capture(Op::Delete);
        break;
    case ctrl('u'):
        capture(Op::Restore);
        break;
    case meta('z'):
        capture(Op::Append);
        break;
    case meta('a'):
        capture(Op::Member);
        break;
    case ctrl('z') | shift:
        capture(Op::Tar);
        break;
    case ctrl('z'):
        capture(Op::Zip);
        break;
    case ctrl('e'):
        capture(Op::Extract);
        break;
    default:
        break;
    }
}
} // namespace files
