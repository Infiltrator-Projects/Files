// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "base.hpp"
namespace files {
View message_locale();
View tr(View message);
enum class Alphabet { Bytewise, Latin, Swedish, Spanish, Danish };
Alphabet current_alphabet();
int collate(View a, View b, Alphabet order);
} // namespace files
