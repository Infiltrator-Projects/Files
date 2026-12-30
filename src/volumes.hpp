// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files {
struct Volume {
    Path root;
    Name type, label, node;
    Text<32> device;
    bool named{};
    Line prefix;
    bool remote{}, read_only{}, removable{};
};
struct Volumes {
    static constexpr unsigned limit = 128;
    Volume rows[limit];
    os::Fd watch;
    unsigned count{};
    bool clipped{};
    void parse(View line);
    bool scan();
    void label_volumes(View aliases = "/dev/disk/by-label");
    bool report_devices(Text<32768> &out, View root = "/sys/class/block",
                        View aliases = "/dev/disk/by-label") const;
    bool changed();
    const Volume *containing(View path) const;
    Path local(View uri) const;
    Path uri(View path) const;
};
void user_folders(Path *places);
} // namespace files
