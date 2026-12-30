// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
#include <infiltratr/temporal.h>
namespace files {
struct Presentation {
    InfiltratrTemporalPolicyV3 policy{};
    os::Map zone;
    const Byte *records{}, *indices{}, *offsets{};
    size_t count{}, types{}, bytes{};
    bool civil{}, fallback{}, explicit_utc{};
    void load();
    bool offset(long epoch, long &seconds) const;
    Line show(long epoch, bool detail = false) const;
};
} // namespace files
