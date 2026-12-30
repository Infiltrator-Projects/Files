// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
namespace files {
// Claim mounted devices in a fixed order. Opposing A to B and B to A
// transfers cannot form a wait cycle, even in different Files processes.
struct DeviceSchedule {
    static constexpr unsigned limit = 2 * batch_limit;
    U64 keys[limit]{};
    os::Fd locks[limit];
    unsigned used{};
    bool add(U64 device);
    long claim(Channel &job, bool wait = true);
};
} // namespace files
