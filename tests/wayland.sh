#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# A private compositor with no usable X11 display.
set -euo pipefail
exe=$(realpath "$1")
export XDG_RUNTIME_DIR=$(mktemp -d)
export HOME="$XDG_RUNTIME_DIR" WAYLAND_DISPLAY=files-test
unset DISPLAY WAYLAND_SOCKET
server= client=
cleanup() {
    if [[ -n $client ]]; then kill "$client" 2>/dev/null || true; wait "$client" || true; fi
    if [[ -n $server ]]; then kill "$server" 2>/dev/null || true; wait "$server" || true; fi
    tail -n 35 "$HOME/wire.log"
    rm -rf -- "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT
WAYLAND_DEBUG=server weston --no-config --backend=headless-backend.so --socket=files-test --idle-time=0 >"$HOME/wire.log" 2>&1 &
server=$!
for n in {1..120}; do [[ -S $HOME/files-test ]] && break; sleep .05; done
test -S "$HOME/files-test"
mkdir "$HOME/workspace"
"$exe" "$HOME/workspace" </dev/null &
client=$!
for n in {1..150}; do
    kill -0 "$client"
    if grep -q 'set_app_id("au.com.infiltrator.files")' "$HOME/wire.log" && grep -q 'Files-Wayland' "/proc/$client/maps"; then break; fi
    sleep .05
done
sleep .6
kill -0 "$client"
grep 'set_app_id("au.com.infiltrator.files")' "$HOME/wire.log"
grep 'Files-Wayland' "/proc/$client/maps"
grep -q 'ack_configure' "$HOME/wire.log"
echo 'Passed native Wayland xdg-shell, configure and shared-memory buffers without DISPLAY'
