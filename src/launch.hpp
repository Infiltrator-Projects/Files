// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
namespace files {
using Uri = Text<12304>;
Uri file_uri(View path);
View mime_type(View name);
struct Applications {
    Source file;
    Name choices[32];
    unsigned count{};
    bool has_default{};
    void discover(const Source &target);
    long launch(unsigned index, bool remember) const;
};
long new_window(View path);
long open_terminal(View path, const os::Info *selected = nullptr);
} // namespace files
