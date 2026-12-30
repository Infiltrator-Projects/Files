// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
namespace files {
int command(int argc, char **argv);
int desktop(int argc, char **argv);
int listing(View path, View filter, bool recursive, bool hidden);
inline bool creating(Op op) {
    return op == Op::Empty || op == Op::Folder || op == Op::Sparse;
}
} // namespace files
