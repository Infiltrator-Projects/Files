// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "operation_engine.hpp"

namespace infiltrator::files {
// Only entered after a local Trash permission error. The selected item
// stays open across the ordinary attempt, hand-off and verification.
[[nodiscard]] OperationResult retry_local_trash(const std::filesystem::path &source,
                                                 int selected, std::string failure);
}
