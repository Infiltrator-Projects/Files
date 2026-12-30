// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
namespace files {
using Uri = Text<12304>;
Uri file_uri(View path);
View mime_type(View name);
struct FilePolicy {
    View type = "application/octet-stream";
    bool program{}, script{}, origin{}, unknown{}, can_run{}, mismatch{};
    bool automatic() const {
        return !program && !origin && !unknown && !mismatch && type != "application/octet-stream";
    }
};
long identify(int fd, const Source &file, FilePolicy &policy, bool sample = true);
struct Applications {
    FilePolicy policy;
    long error{};
    long execute() const;
    Source file;
    Name association, choices[32], names[32];
    unsigned count{};
    bool has_default{};
    void discover(const Source &target);
    long launch(unsigned index, bool remember) const;
};
long open_settings();
long open_terminal(View path, const os::Info *selected = nullptr);
} // namespace files
