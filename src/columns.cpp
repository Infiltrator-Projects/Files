// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
namespace files {
namespace {
constexpr View keys[]{"type", "size", "date", "created", "mode", "owner", "links", "used"};
constexpr View headings[]{"Type", "Size",    "Modified", "Created",
                          "Mode", "UID:GID", "Links",    "Allocated"};
constexpr int order_keys[]{ctrl('7'), ctrl('5'), ctrl('6'), ctrl('8'), 0, 0, 0, 0};
} // namespace
bool Columns::read(View config) {
    Columns next;
    next.count = 0;
    if (config.empty() || config.ends_with(',')) return false;
    if (config == "-") {
        count = 0;
        return true;
    }
    unsigned used = 0;
    while (!config.empty()) {
        auto spec = field(config, ',');
        auto key = field(spec, ':');
        unsigned index = 0;
        while (index < 8 && key != keys[index])
            ++index;
        U64 width = 0;
        if (index == 8 || (used & (1u << index)) || !parse(spec, width) || width < 6 || width > 48)
            return false;
        used |= 1u << index;
        next.items[next.count++] = {index, unsigned(width)};
    }
    *this = next;
    return true;
}
Line Columns::config() const {
    Line result;
    if (!count) result.ch('-');
    for (unsigned i = 0; i < count; ++i) {
        if (i) result.ch(',');
        result.add(keys[items[i].kind]).ch(':').number(items[i].width);
    }
    return result;
}
int Browser::fields(int x, int y, int width, const Entry *e, View kind, Paint style, int hit) {
    const auto &spec = state.fields;
    int right = x + width;
    for (unsigned j = spec.count; j;) {
        auto [k, space] = spec.items[--j];
        if (right - int(space) < x + 18) continue;
        right -= int(space);
        if (!e) {
            screen.draw(right, y, tr(headings[k]), style, order_keys[k], int(space) - 1);
            continue;
        }
        auto &id = e->id;
        Line text;
        switch (k) {
        case 0:
            text.assign(tr(kind));
            break;
        case 1:
            if (os::regular(id)) text = summary(id.st_size);
            break;
        case 2:
            text = presentation.show(long(id.st_mtime));
            break;
        case 3:
            text = e->birth_known ? presentation.show(e->birth) : Line("Unknown");
            break;
        case 4:
            text.number(id.st_mode & 07777, 8, 4);
            break;
        case 5:
            text.number(id.st_uid).ch(':').number(id.st_gid);
            break;
        case 6:
            text.number(id.st_nlink);
            break;
        case 7:
            text = summary(U64(id.st_blocks) * 512);
            break;
        }
        screen.draw(right, y, text, style, hit, int(space) - 1);
    }
    return right - x;
}
} // namespace files
