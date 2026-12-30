#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Xvfb drives a nested compositor. Files has only a native Wayland socket.
set -euo pipefail
exe=$(realpath "$1")
root=$(mktemp -d)
server= client=
cleanup() {
    local rc=$?
    if [[ -n $client ]]; then kill "$client" 2>/dev/null || true; wait "$client" || true; fi
    if [[ -n $server ]]; then kill "$server" 2>/dev/null || true; wait "$server" || true; fi
    if [[ $rc != 0 ]]; then
        echo "Last desktop step: ${step:-initialising}"
        ls -la "$root"
        xwininfo -root -tree || true
        tail -30 "$root/server" || true
        grep -E 'wl_(pointer|keyboard|data_device|data_source|data_offer)|error\(' "$root/server" | tail -70 || true
        cat "$root/errors" || true
    fi
    rm -rf -- "$root"
}
trap cleanup EXIT
export XDG_RUNTIME_DIR="$root" HOME="$root"
export XDG_CONFIG_HOME="$root/config" XDG_STATE_HOME="$root/state" XDG_DATA_HOME="$root/data"
unset WAYLAND_DISPLAY WAYLAND_SOCKET SWAYSOCK
printf '%s\n' 'xwayland disable' 'default_border none' 'focus_follows_mouse no' >"$root/sway.conf"
WLR_BACKENDS=x11 WLR_RENDERER=pixman WAYLAND_DEBUG=server sway -d -c "$root/sway.conf" >"$root/server" 2>&1 &
server=$!
for n in {1..120}; do
    kill -0 "$server"
    for socket in "$root"/sway-ipc.*.sock; do
        if [[ -S $socket ]]; then export SWAYSOCK="$socket"; fi
    done
    for socket in "$root"/wayland-*; do
        if [[ -S $socket ]]; then export WAYLAND_DISPLAY="${socket##*/}"; fi
    done
    # wlroots can leave the output window untitled. Identify the only large
    # window on this private X server by its dimensions.
    view=$(xwininfo -root -tree | awk '$1 ~ /^0x/ { for(i=2;i<=NF;i++) if ($i ~ /^[0-9][0-9][0-9]+x[0-9][0-9][0-9]+[+-]/) {print $1; exit}}')
    [[ -n ${SWAYSOCK:-} && -n ${WAYLAND_DISPLAY:-} && -n $view ]] && break
    sleep .05
done
test -n "${SWAYSOCK:-}"
test -n "${WAYLAND_DISPLAY:-}"
test -n "$view"
step=resize
xdotool windowmove "$view" 0 0 windowsize "$view" 1440 800 windowfocus --sync "$view"
mkdir -p "$root/test/child"
env -u DISPLAY "$exe" "$root/test" </dev/null >"$root/output" 2>"$root/errors" &
client=$!
views() {
    swaymsg -r -t get_tree | python3 -c '
import json,sys
def walk(node):
    if node.get("app_id") == "au.com.infiltrator.files":
        yield node["rect"]["x"]
    for child in node.get("nodes", []):
        yield from walk(child)
print(*sorted(walk(json.load(sys.stdin))))'
}
check_views() {
    for n in {1..80}; do
        kill -0 "$client"
        if [[ $(views) == "$1" ]]; then return 0; fi
        sleep .05
    done
    echo "Unexpected window positions: $(views)"
    return 1
}
step=launch
check_views 0
sleep .45
step=new-window
xdotool key ctrl+n
check_views '0 720'
sleep .45
# Navigate only the new tab. Its location and history must survive the drag.
xdotool key Home Return
sleep .45
step=drag
xdotool mousemove 790 83 mousedown 1
sleep .2
xdotool mousemove 835 83
sleep .3
xdotool mousemove 350 83
sleep .2
xdotool mousemove 310 95
sleep .3
grep -q 'start_drag(' "$root/server"
grep -q 'accept(.*application/x-files-tab-' "$root/server"
test "$(views)" = '0 720'
step=release
xdotool mouseup 1
check_views 0
grep -q 'wl_data_device.*\.drop(' "$root/server"
sleep .45
create_folder() {
    xdotool key F7
    xdotool type --delay 25 "$1"
    xdotool key Return
    for n in {1..80}; do
        [[ -d $2/$1 ]] && return 0
        sleep .05
    done
    return 1
}
step=destination
create_folder moved "$root/test/child"
sleep .4
xdotool key alt+Left
sleep .4
step=history
create_folder history "$root/test"
echo 'Passed native Wayland two-window pointer drag, hover, release, location and history'
