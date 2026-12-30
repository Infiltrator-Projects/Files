// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files {
// Shared by recursive search, filters and Recent. A broken or inaccessible
// policy must never silently become an empty list.
struct Privacy {
    static constexpr unsigned limit = 64;
    Path excluded[limit];
    unsigned count{};
    bool valid{};
    Privacy();
    bool permits(View path) const;
    bool permits_directory(int fd, View path) const;
    bool permits_recent(View path) const;
    bool toggle(View path) const;
    const os::Info &revision() const { return previous; }

  private:
    os::Info previous{};
    bool exists{};
    bool load();
};
} // namespace files
