// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files {
struct FormatOption {
    Name id, module, name;
    U32 variant{}, flags{}, supported{};
    bool manual{}, editable{};
};
struct FormatRequest {
    FormatOption choice;
    Path device, mounted_root;
    Name label;
    U32 major_id{}, minor_id{}, flags{};
    U64 sequence{}, bytes{}, start{};
    long identify(View target);
    long execute(Path &answer, bool interactive) const;
};
struct FormatList {
    static constexpr unsigned limit = 256;
    os::Map storage;
    FormatOption *options{};
    unsigned count{};
    long scan(int output = 0);
};
int format_cli(int argc, char **argv);
void *bind_formatter(int fd, os::Map &image);
} // namespace files
