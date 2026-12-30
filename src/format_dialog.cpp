// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include <infiltratr/filesystem_format_choices_v2.h>
namespace files {
void Browser::begin_format() {
    if (worker || waiting) {
        notice("Finish active operations first.");
        return;
    }
    auto volume = volumes.containing(path());
    if (volume && !volume->remote && !volume->portable && path() == volume->root.view() &&
        path() != "/" && leaf(volume->node)) {
        input.assign("/dev/").add(volume->node);
        format_step(Dialog::FormatDevice);
        return;
    }
    prompt(Dialog::FormatDevice, "Format Volume    /    Enter an unmounted partition", "/dev/");
}
void Browser::format_step(Dialog which) {
    dialog = Dialog::None;
    if (worker || waiting) {
        notice("Finish active operations first.");
        return;
    }
    if (which == Dialog::FormatDevice) {
        formatting = {};
        if (formatting.identify(input)) {
            notice("Select a writable partition with a disk sequence number.");
            return;
        }
        auto volume = volumes.containing(path());
        if (volume && !volume->remote && !volume->portable && path() == volume->root.view() &&
            path() != "/" && base(input) == volume->node.view()) {
            formatting.mounted_root.assign(path());
        }
        auto rc = formats.scan();
        if (rc || !formats.count) {
            notice("No usable Common v2 format choices are installed.");
            return;
        }
        body.reset();
        for (unsigned i = 0; i < formats.count; ++i) {
            auto &option = formats.options[i];
            body.add(option.id).add("    ").add(option.module).add("    ");
            if (option.manual)
                body.add(tr("Manual variant"));
            else
                body.number(option.variant).ch(' ').add(option.name);
            body.ch('\n');
        }
        if (!body.good) {
            notice("Too many format choices.");
            return;
        }
        action_count = formats.count;
        menu_pos = scroll = 0;
        title.assign(tr("Format Volume"))
            .add("    ")
            .add(formatting.device)
            .add("    ")
            .add(summary(formatting.bytes));
        dialog = Dialog::FormatChoices;
        return;
    }
    if (which == Dialog::FormatChoices) {
        if (menu_pos >= formats.count) return;
        formatting.choice = formats.options[menu_pos];
        if (formatting.choice.editable) {
            Name initial;
            if (!formatting.choice.manual) initial.number(formatting.choice.variant);
            prompt(Dialog::FormatVariant, "Enter numeric format variant", initial);
            anchor = 0;
            return;
        }
    }
    U64 value{};
    if (which == Dialog::FormatVariant || which == Dialog::FormatFlags) {
        if (!parse(input, value) || value > UINT32_MAX) {
            notice("Invalid format options.");
            return;
        }
        if (which == Dialog::FormatVariant) {
            if (value != formatting.choice.variant && formatting.choice.editable)
                formatting.choice.manual = true;
            formatting.choice.variant = value;
        } else {
            if (value & ~formatting.choice.supported) {
                notice("Invalid format options.");
                return;
            }
            formatting.flags = value;
        }
    }
    if (which <= Dialog::FormatVariant && formatting.choice.supported) {
        if (formatting.choice.supported == IFS_FS_FORMAT_SCAN_BAD_UNITS)
            prompt(Dialog::FormatFlags, "Check for bad blocks    /    0 skip    256 scan", "0");
        else {
            prompt(Dialog::FormatFlags, "Format flags    /    0 for defaults, supported mask", "0");
            title.ch(' ').number(formatting.choice.supported);
        }
        anchor = 0;
        return;
    }
    if (which < Dialog::FormatLabel &&
        (formatting.choice.manual || (formatting.choice.flags & IFS_FS_FORMAT_ACCEPTS_LABEL))) {
        prompt(Dialog::FormatLabel, "Optional volume label");
        return;
    }
    if (which == Dialog::FormatLabel) {
        formatting.label.assign(input);
        if (!formatting.label.good || !valid_utf8(input)) {
            notice("Invalid format options.");
            return;
        }
    }
    Path confirmation("ERASE ");
    confirmation.add(base(formatting.device));
    if (which != Dialog::FormatConfirm) {
        if (formatting.mounted_root.empty())
            prompt(Dialog::FormatConfirm, "Type to erase");
        else
            prompt(Dialog::FormatConfirm, "Type to unmount and erase");
        title.add("    ")
            .add(confirmation)
            .add("    ")
            .add(summary(formatting.bytes))
            .add("    ")
            .add(formatting.choice.id)
            .ch(' ')
            .number(formatting.choice.variant)
            .add("    ")
            .add(formatting.label);
        return;
    }
    if (input.view() != confirmation.view()) {
        notice("Format cancelled.");
        return;
    }
    request_service("format", formatting.device);
}
} // namespace files
