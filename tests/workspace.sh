#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
driver=$(realpath "$1")
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
cd "$root"
mkdir source
export HOME="$root" XDG_CONFIG_HOME="$root/config" XDG_STATE_HOME="$root/state" XDG_DATA_HOME="$root/data"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME/applications"
printf '[Default Applications]\ntext/plain=fixture.desktop;\n' >"$XDG_CONFIG_HOME/mimeapps.list"
printf '[Desktop Entry]\nType=Application\nExec=/usr/bin/true %%f\n' >"$XDG_DATA_HOME/applications/fixture.desktop"
printf sample >inspect.txt
TERMINAL=/usr/bin/pwd "$driver" --qualify "$root/source" | tee terminal.log
grep -Fxq "$root/source" terminal.log
