// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
namespace files {
bool valid_remote(View uri);
Path desktop_mount_root();
long system_colour(unsigned &scheme);
long exclusive_partition(View device, os::Fd &out);
bool device_action(View verb);
long platform_request(View verb, View target, Path &answer);
View platform_error(long code);
bool should_notify(U64 started, U64 tick, U64 previous, bool inspection, bool more, long result);
void notify_completion(bool failed);
} // namespace files
