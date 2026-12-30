// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
namespace files {
using Report = Text<32768>;
long examine(const Source &source, Channel &progress, View expected, Report &report);
void describe_attributes(View path, const os::Info &s, Report &out);
struct Dimensions {
    U32 width{}, height{};
};
Dimensions dimensions(const Byte *bytes, size_t size);
} // namespace files
