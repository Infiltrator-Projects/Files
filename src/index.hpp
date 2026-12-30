// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files {
struct IndexStats {
    unsigned scanned{}, reused{}, missing{};
};
struct IndexVisitor {
    void *context{};
    long (*entry)(void *, int, View, View, const os::Info &){};
};
long clear_index();
long index_root(View path, bool add, bool toggle = false);
long index_refresh(bool rebuild, IndexStats &stats, IndexVisitor visitor = {});
} // namespace files
