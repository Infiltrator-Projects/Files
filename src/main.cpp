// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.hpp"
int run(int argc, char **argv) {
    return files::command(argc, argv);
}
