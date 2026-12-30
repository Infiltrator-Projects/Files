// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <ctype.h>
#include <infiltratr/core.h>
// Common's record grammars use ASCII whitespace in a freestanding process.
#undef isspace
#define isspace(c) infiltratr_ascii_is_space((unsigned char)(c))
