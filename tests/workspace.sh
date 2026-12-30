#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
driver=$(realpath "$1")
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
cd "$root"
mkdir source retry-target retry-folder retry-folder/nested remove-target unsupported
mkdir rollback
printf 'previous' >rollback/retry-file
printf 'first' >retry-file
head -c 8388608 /dev/urandom >measured-data
mkfifo retry-folder/nested/unhandled
touch remove-target/leaf{1..4096}
printf 'original' >unsupported/file
export HOME="$root" XDG_CONFIG_HOME="$root/config" XDG_STATE_HOME="$root/state" XDG_DATA_HOME="$root/data"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME/applications"
printf '[Default Applications]\ntext/plain=fixture.desktop;\n' >"$XDG_CONFIG_HOME/mimeapps.list"
printf '[Desktop Entry]\nType=Application\nExec=/usr/bin/true %%f\n' >"$XDG_DATA_HOME/applications/fixture.desktop"
export XDG_CONFIG_DIRS="relative:$root/site-config" XDG_DATA_DIRS="$root/site-data" XDG_CURRENT_DESKTOP=X-Cinnamon
mkdir -p "$root/site-config" "$root/site-data/applications" "$root/Office Desktop" "$root/Work Files" "$root/Incoming"
printf 'XDG_DESKTOP_DIR="$HOME/Office Desktop"\nXDG_DOCUMENTS_DIR="%s/Work Files"\nXDG_DOWNLOAD_DIR="$HOME/Incoming"\n' "$root" >"$XDG_CONFIG_HOME/user-dirs.dirs"
printf '[Default Applications]\ntext/plain=desktop-choice.desktop;\n' >"$root/site-config/x-cinnamon-mimeapps.list"
printf '[Desktop Entry]\nType=Application\nExec=/usr/bin/true %%u\n' >"$root/site-data/applications/desktop-choice.desktop"
printf '[MIME Cache]\ntext/plain=hidden.desktop;desktop-choice.desktop;\n' >"$root/site-data/applications/mimeinfo.cache"
printf '[Removed Associations]\ntext/plain=hidden.desktop;\n' >>"$XDG_CONFIG_HOME/mimeapps.list"
printf '[Desktop Entry]\nName=Files test\nIcon=fixture\nType=Application\nExec=/usr/bin/true %%c %%k %%i %%%% --file=%%f\nTryExec=true\nMimeType=text/plain;\n' >"$root/site-data/applications/discovered.desktop"
mkdir -p "$root/site-data/mime" "$root/site-data/applications/local-tools"
printf '50:application/x-fixture:*.sample\n60:application/x-exact:*.sample:cs\n' >"$root/site-data/mime/globs2"
printf '[Desktop Entry]\nName=Example\nType=Application\nExec=/usr/bin/true %%k %%f\nMimeType=application/x-fixture;\n' >"$root/site-data/applications/local-tools/view.desktop"
printf 'application/x-fixture=local-tools-view.desktop;\n' >>"$root/site-config/x-cinnamon-mimeapps.list"
printf '\0fixture' > custom.SAMPLE
printf '50:application/x-old:*.derived\n50:application/x-specific:*.special\n' >>"$root/site-data/mime/globs2"
printf 'application/x-old application/x-child\n' >"$root/site-data/mime/aliases"
printf 'application/x-child application/x-middle\napplication/x-middle application/x-fixture\napplication/x-middle application/x-old\napplication/x-specific application/x-fixture\n' >"$root/site-data/mime/subclasses"
printf '[Desktop Entry]\nName=Specific\nType=Application\nExec=/usr/bin/true %%f\nMimeType=application/x-specific;\n' >"$root/site-data/applications/specific.desktop"
printf '\0data' >test.derived
printf '\0data' >test.special
printf sample >inspect.txt
printf '#!/bin/sh\nexit 0\n' >different.txt
mkdir -p devices/usb0/usb0p1 devices/fixed devices/empty aliases
ln -s usb0/usb0p1 devices/usb0p1
for node in usb0 usb0p1 fixed empty; do
    echo 2048 >"devices/$node/size"
    echo 0 >"devices/$node/ro"
    echo "8:33" >"devices/$node/dev"
done
echo "8:32" >devices/usb0/dev
echo 1 >devices/usb0/removable
echo 1 >devices/usb0p1/partition
echo 1 >devices/usb0p1/ro
echo 0 >devices/fixed/removable
echo 1 >devices/empty/removable
echo 0 >devices/empty/size
ln -s ../../usb0p1 'aliases/OUR\x20FILES'
TERMINAL=/usr/bin/pwd "$driver" --qualify "$root/source" | tee terminal.log
grep -Fxq "$root/source" terminal.log
stage=("$root"/rollback/.files-*)
test "${#stage[@]}" = 1
test "$(cat "$stage/old")" = previous
test "$(cat "$stage/new")" = first
test "$(cat "$root/retry-file")" = first
grep -Fq "retained=$stage/old retained=$stage/new " "$root/state/files/operations.log"
