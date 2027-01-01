// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/* The child inherits open descriptors, never a command or destination path. */
#define FILES_TRASH_MOVE "/System/Commands/Files/Move to Trash"
enum {
    FILES_TRASH_PARENT = 3,
    FILES_TRASH_ITEM = 4,
    FILES_TRASH_TARGET = 5,
    FILES_TRASH_RECORD = 6
};
