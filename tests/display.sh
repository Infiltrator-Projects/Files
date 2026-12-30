#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
bin=$(realpath "$1")
root=$(mktemp -d)
pid=
cleanup() {
    if [[ -n $pid ]]; then kill "$pid" 2>/dev/null || true; wait "$pid" || true; fi
    cat "$root/stdout" "$root/errors" || true
    rm -rf -- "$root"
}
trap cleanup EXIT
export HOME="$root" XDG_CONFIG_HOME="$root/config" XDG_STATE_HOME="$root/state" XDG_DATA_HOME="$root/data"
mkdir "$root/test"
printf 'Files display acceptance\n' >"$root/test/sample.txt"
python3 tests/previews.py "$bin" "$root/test/zz-image.png"
"$bin" "$root/test" >"$root/stdout" 2>"$root/errors" &
pid=$!
for n in {1..100}; do
    if ! kill -0 "$pid" 2>/dev/null; then cat "$root/errors"; exit 1; fi
    wid=$(xdotool search --onlyvisible --name '^Files$' 2>/dev/null | head -1 || true)
    [[ -n $wid ]] && break
    sleep 0.05
done
[[ -n $wid ]]
xdotool windowfocus --sync "$wid"
xdotool windowsize "$wid" 920 620
xdotool key F7
xdotool type --delay 20 'graphical'
xdotool key Return
for n in {1..100}; do
    [[ -d $root/test/graphical ]] && break
    sleep 0.05
done
test -d "$root/test/graphical"
sleep 0.35
xdotool key Home ctrl+c
sleep 0.1
test "$(timeout 5 xclip -o -selection clipboard -target text/uri-list | tr -d '\r')" = "file://$root/test/graphical"
xdotool key ctrl+shift+c
sleep 0.1
test "$(timeout 5 xclip -o -selection clipboard -target UTF8_STRING)" = "$root/test/graphical"
printf 'External paste\n' >"$root/outside file"
python3 - "$root" <<'LONG_SELECTION' | xclip -selection clipboard -in -target text/uri-list
import sys
uri=f"file://{sys.argv[1]}/outside%20file\r\n"
print("#"+"x"*(262144-len(uri)-3)+"\r\n"+uri,end="")
LONG_SELECTION
sleep 0.15
xdotool key ctrl+v
sleep 0.4
test ! -e "$root/test/outside file"
xdotool key Return
for n in {1..100}; do
    [[ -f "$root/test/outside file" ]] && break
    sleep 0.05
done
cmp "$root/outside file" "$root/test/outside file"
echo "Passed desktop clipboard send, receive and paste confirmation"
sleep 0.4
xdotool key ctrl+2 End F3
python3 - "$wid" <<'IMAGE_PROBE'
# Read two pixels from the disposable X server independently of the application's decoder.
import ctypes as c
import sys
import time
x = c.CDLL("libX11.so.6")
x.XOpenDisplay.restype = c.c_void_p
x.XGetImage.restype = c.c_void_p
x.XGetPixel.restype = c.c_ulong
display = c.c_void_p(x.XOpenDisplay(None))
assert display
window = c.c_ulong(int(sys.argv[1]))
def sample(xpos):
    image = c.c_void_p(x.XGetImage(display, window, xpos, 300, 1, 1, c.c_ulong(0xffffff), 2))
    assert image
    pixel = x.XGetPixel(image, 0, 0)
    x.XDestroyImage(image)
    return pixel
for attempt in range(80):
    pixels = sample(300), sample(640)
    if pixels == (0xff0000, 0x0000ff):
        break
    time.sleep(.05)
else:
    raise RuntimeError(("image colours not rendered", pixels))
x.XCloseDisplay(display)
print("Passed independent X11 image pixel check")
IMAGE_PROBE
xdotool key Escape ctrl+1 Home ctrl+t
sleep 0.3
xdotool key Home Return
sleep 0.35
# Move a tab with its own navigation history into a fresh window.
xdotool key alt+shift+w
other=
for n in {1..100}; do
    other=$(xdotool search --onlyvisible --name '^Files$' 2>/dev/null | grep -vx "$wid" | head -1 || true)
    [[ -n $other ]] && break
    sleep 0.05
done
test -n "$other"
xdotool windowfocus --sync "$other"
sleep 0.4
xdotool key F7
xdotool type --delay 20 'fromsecond'
xdotool key Return
for n in {1..100}; do
    [[ -d $root/test/graphical/fromsecond ]] && break
    sleep 0.05
done
test -d "$root/test/graphical/fromsecond"
sleep 0.45
# Both windows belong to this process, and the two active folders differ.
# Drag sample.txt (row 8, 24px cells) across the gap to the second window.
xdotool windowsize "$wid" 580 510 windowmove "$wid" 0 0
xdotool windowsize "$other" 580 510 windowmove "$other" 640 0
xdotool windowfocus --sync "$wid"
sleep 0.4
xdotool mousemove --window "$wid" 368 204 mousedown 1
xdotool mousemove --window "$wid" 445 204
xdotool mousemove --window "$other" 320 318 mouseup 1
sleep 0.45
test ! -e "$root/test/graphical/sample.txt"
xdotool key Return
for n in {1..100}; do
    [[ -f "$root/test/graphical/sample.txt" ]] && break
    sleep 0.05
done
cmp "$root/test/sample.txt" "$root/test/graphical/sample.txt"
echo "Passed X11 confirmed file drop between separate windows"
xdotool windowfocus --sync "$other"
sleep 0.35
# A pin made in the secondary window must survive closing that window.
xdotool key ctrl+d
sleep .25
# Leaving the first window open, send the sole tab back and restore its history.
xdotool mousemove --window "$other" 70 83 mousedown 1
xdotool mousemove --window "$wid" 120 83 mouseup 1
for n in {1..100}; do
    if ! xdotool search --onlyvisible --name '^Files$' 2>/dev/null | grep -qx "$other"; then break; fi
    sleep 0.05
done
if xdotool search --onlyvisible --name '^Files$' 2>/dev/null | grep -qx "$other"; then exit 1; fi
xdotool windowfocus --sync "$wid"
sleep 0.3
xdotool key alt+Left
sleep 0.4
xdotool key F7
xdotool type --delay 20 'fromhistory'
xdotool key Return
for n in {1..100}; do
    [[ -d $root/test/fromhistory ]] && break
    sleep 0.05
done
test -d "$root/test/fromhistory"
echo "Passed X11 tab movement to new and existing windows with independent history"
sleep 0.35
xdotool key ctrl+w F9 Tab ctrl+t ctrl+w F10 F10 ctrl+q
for n in {1..100}; do
    if ! kill -0 "$pid" 2>/dev/null; then break; fi
    sleep 0.05
done
if kill -0 "$pid" 2>/dev/null; then cat "$root/errors"; exit 1; fi
wait "$pid"
pid=
cat "$root/errors"
test ! -s "$root/errors"
test -s "$root/state/files/workspace-v2"
[[ $(awk -F '\t' 'NR==1{print $4}' "$root/state/files/workspace-v2") == 1 ]]
[[ $(sed -n '2p' "$root/state/files/workspace-v2") == "$root/test/graphical" ]]
echo 'Passed pin propagation from the secondary window to the persisted workspace'
echo "Passed X11 window, resize, input, create, split, tabs, theme and close"
# Start a fresh client without arguments to exercise the saved X11 geometry.
"$bin" >>"$root/stdout" 2>>"$root/errors" &
pid=$!
wid=$(timeout 7 xdotool search --sync --onlyvisible --name '^Files$' | head -1)
for n in {1..100}; do
    actual=$(xdotool getwindowgeometry --shell "$wid" | grep -E '^(WIDTH|HEIGHT)=')
    [[ $actual == $'WIDTH=580\nHEIGHT=510' ]] && break
    sleep .05
done
[[ $actual == $'WIDTH=580\nHEIGHT=510' ]]
xdotool windowfocus --sync "$wid" key ctrl+q
wait "$pid"
pid=
echo 'Passed X11 size restoration on clean restart'
# A second process cannot be reached by the in-process tab/window router.
# Require a real Xdnd URI exchange. Even Shift cannot turn it into a move.
mkdir "$root/source" "$root/receiver"
printf 'external drop test\n' >"$root/source/item #1"
"$bin" --window "$root/source" >>"$root/stdout" 2>>"$root/errors" &
pid=$!
other_pid=
cleanup_pair(){
    if [[ -n $other_pid ]]; then kill "$other_pid" 2>/dev/null || true; wait "$other_pid" || true; fi
    cleanup
}
trap cleanup_pair EXIT
wid=$(timeout 7 xdotool search --sync --onlyvisible --name '^Files$' |head -1)
xdotool windowsize "$wid" 580 510 windowmove "$wid" 0 0
"$bin" --window "$root/receiver" >>"$root/stdout" 2>>"$root/errors" &
other_pid=$!
for i in {1..100}; do
    target=$(xdotool search --onlyvisible --name '^Files$' | grep -vx "$wid" | head -1 || true)
    if [[ -n $target ]]; then break; fi
    sleep .05
done
test -n "$target"
xdotool windowsize "$target" 580 510 windowmove "$target" 640 0
sleep .5
for key in Escape Return; do
    xdotool windowfocus --sync "$wid"
    # The only item is row 6 in the details view, at y=144..167.
    xdotool mousemove --window "$wid" 370 156 mousedown 1
    xdotool mousemove --window "$wid" 442 156
    xdotool keydown Shift mousemove --window "$target" 310 300 mouseup 1 keyup Shift
    sleep .85
    test ! -e "$root/receiver/item #1"
    xdotool windowfocus --sync "$target"
    xdotool key "$key"
    sleep .5
    test -s "$root/source/item #1"
    if [[ $key == Escape ]]; then test ! -e "$root/receiver/item #1"; fi
done
for i in {1..100}; do
    if [[ -f "$root/receiver/item #1" ]]; then break; fi
    sleep .05
done
cmp "$root/source/item #1" "$root/receiver/item #1"
xdotool windowfocus --sync "$target" key ctrl+q
xdotool windowfocus --sync "$wid" key ctrl+q
wait "$other_pid"
other_pid=
wait "$pid"
pid=
test ! -s "$root/errors"
echo "Passed Xdnd transfer between separate processes, cancellation, confirmation and copy-only semantics"
