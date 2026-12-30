// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
namespace files {
namespace {
bool boundary(View value, size_t offset) {
    return offset == value.size() || (offset < value.size() && (Byte(value[offset]) & 192) != 128);
}
unsigned active_field(const Browser &app) {
    if (!app.field_visible || app.dialog == Dialog::Password) return 0;
    return unsigned(app.dialog);
}
} // namespace
void Wayland::update_input(Browser &app) {
    if (!native || !input_method || !input_focus) return;
    auto id = active_field(app);
    if (editor && editor != id) {
        send(input_method, 2);
        send(input_method, 7);
        ++input_serial_sent;
        pending = {};
        context = {};
        editor = 0;
        synchronised = true;
        app.composition.reset();
    }
    if (!id || !synchronised) return;
    int x = app.field_x * cw, y = app.field_y * ch;
    bool share = app.dialog != Dialog::PathEntry && app.input.used <= 4000 && valid_utf8(app.input);
    if (editor == id && cursor_x == x && cursor_y == y && caret == app.caret &&
        anchor == app.anchor && context.view() == (share ? app.input.view() : View{}))
        return;
    if (!editor) {
        send(input_method, 1);
        send(input_method, 5, 0, 0);
        editor = id;
    } else if (!from_method)
        send(input_method, 4, 1);
    from_method = false;
    context = share ? app.input : Path{};
    caret = app.caret;
    anchor = app.anchor;
    if (share) {
        U32 args[1004]{};
        args[0] = context.used + 1;
        __builtin_memcpy(args + 1, context.data, context.used);
        unsigned end = 1 + (args[0] + 3) / 4;
        args[end] = caret;
        args[end + 1] = anchor;
        message(input_method, 3, args, end + 2);
    }
    cursor_x = x;
    cursor_y = y;
    send(input_method, 6, x, y, cw, ch);
    send(input_method, 7);
    ++input_serial_sent;
}
void Wayland::apply_input(Browser &app) {
    auto change = pending;
    pending = {};
    app.redraw = true;
    app.composition.reset();
    if (!input_focus || !editor || editor != active_field(app)) return;
    synchronised = change.serial == input_serial_sent;
    if (change.bad || !change.commit.good || !change.preedit.good) return;
    size_t a = min(app.caret, app.anchor), b = max(app.caret, app.anchor);
    auto current_text = app.input.view();
    if (b > current_text.size() || change.before > a || change.after > current_text.size() - b ||
        !boundary(current_text, a - change.before) || !boundary(current_text, b + change.after))
        return;
    if ((change.before || change.after) &&
        (app.dialog == Dialog::PathEntry || current_text.size() > 4000))
        return;
    if (change.begin == ~0u && change.end == ~0u) change.begin = change.end = change.preedit.used;
    if (!boundary(change.preedit, change.begin) || !boundary(change.preedit, change.end)) return;
    bool replace = change.insert;
    Path result(part(current_text, 0, a - change.before));
    if (replace)
        result.add(change.commit);
    else
        result.add(part(current_text, a, b - a));
    result.add(part(current_text, b + change.after));
    if (!result.good ||
        result.used - (replace ? 0 : b - a) + change.preedit.used >= sizeof result.data)
        return;
    if (change.before || change.after || replace) {
        app.input = result;
        if (replace)
            app.caret = app.anchor = a - change.before + change.commit.used;
        else {
            app.caret -= change.before;
            app.anchor -= change.before;
        }
        if (app.dialog == Dialog::Filter || app.dialog == Dialog::Search)
            app.filter_deadline = os::now() + 250;
    }
    app.composition = change.preedit;
    app.composing_begin = change.begin;
    app.composing_end = change.end;
    from_method = true;
}
} // namespace files
