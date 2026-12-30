// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files {
struct Volume {
    Path root;
    Name type, label;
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
    bool changed();
    const Volume *containing(View path) const;
    Path local(View uri) const;
};
void user_folders(Path *places);
} // namespace files
