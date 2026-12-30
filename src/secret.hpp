// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files {
// No string or password goes into Request, the shared progress page, a
// window history, the clipboard or a journal record.
struct Secret {
    os::Map pages;
    unsigned used{};
    bool create();
    bool pass_to_worker();
    bool relock();
    bool append(U32 scalar);
    void back();
    bool prompt();
    View value() const { return used ? View(reinterpret_cast<char *>(pages.p), used) : View{}; }
    void clear();
    ~Secret() { clear(); }
};
} // namespace files
