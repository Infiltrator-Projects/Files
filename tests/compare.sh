#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test-only baseline libraries stay out of the application and both packages.
set -euo pipefail
main=$(realpath "$1")
build=$(realpath "$2")
candidate=$(realpath "$3")
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
g++ -std=c++20 -O2 -I"$main/src/core" -I"$main/src/infiltratr-common/include" \
    tests/main_adapter.cpp "$build/libinfiltrator-files-core.a" \
    "$build/infiltratr-common/libinfiltratr-common.a" \
    $(pkg-config --cflags --libs gio-2.0 libarchive) -ldl -lm -o "$root/original"
export LC_ALL=C.UTF-8
run_contract() (
    local app=$1
    export HOME="$root/$2" XDG_CONFIG_HOME="$root/$2/config" XDG_STATE_HOME="$root/$2/state" XDG_DATA_HOME="$root/$2/data"
    mkdir -p "$HOME"/{inputs,out,spare}
    cd "$HOME"
    act(){ "$app" --file "$@" >/dev/null; }
    refuse(){ local status=0; act "$@" 2>error || status=$?; test "$status" -eq 1; }
    pass(){ printf '%s\n' "$1"; }
    act folder inputs/alpha
    test -d inputs/alpha
    pass folder
    act new-file 'inputs/alpha/café 2.txt'
    test -f 'inputs/alpha/café 2.txt' && test ! -s 'inputs/alpha/café 2.txt' || exit 1
    pass utf8
    printf 'original\n' >inputs/first.txt
    refuse new-file inputs/first.txt
    grep -qx original inputs/first.txt
    pass create-collision
    act rename inputs/first.txt inputs/one.txt
    test ! -e inputs/first.txt
    grep -qx original inputs/one.txt
    pass rename
    act new-file inputs/second
    refuse rename inputs/one.txt inputs/second
    grep -qx original inputs/one.txt
    test ! -s inputs/second
    pass rename-collision
    act hard-link inputs/one.txt inputs/other
    test inputs/one.txt -ef inputs/other
    pass hard-link
    act symlink inputs/one.txt inputs/link
    test -L inputs/link
    test inputs/link -ef inputs/one.txt
    pass symlink
    act permissions inputs/one.txt 000
    test "$(stat -c %a inputs/one.txt)" = 0
    act permissions inputs/one.txt 640
    test "$(stat -c %a inputs/one.txt)" = 640
    pass mode-000
    refuse permissions inputs/link 777
    test "$(stat -c %a inputs/one.txt)" = 640
    pass nofollow
    refuse permissions inputs/one.txt 4755
    pass special-bits
    act sparse spare/gap 33554432
    test "$(stat -c %s spare/gap)" = 33554432
    test "$(stat -c %b spare/gap)" -lt 64
    pass sparse
    touch inputs/.hidden
    "$app" --find inputs '=ONE.txt' >results
    grep -Fxq "$HOME/inputs/one.txt" results
    pass exact
    "$app" --find inputs '*.txt' |sort >results
    test "$(wc -l <results)" = 2
    pass glob
    "$app" --find inputs 'dir:alpha' >results
    grep -Fxq "$HOME/inputs/alpha" results
    pass directories
    "$app" --find inputs hidden >results
    test ! -s results
    pass hidden
    printf 'A second example\n' >'inputs/alpha/café 2.txt'
    "$app" --find inputs/alpha 'text:EXAMPLE' >results
    grep -Fxq "$HOME/inputs/alpha/café 2.txt" results
    pass content
    act copy inputs out
    cmp inputs/one.txt out/inputs/one.txt
    test -L out/inputs/link
    cmp 'inputs/alpha/café 2.txt' 'out/inputs/alpha/café 2.txt'
    test "$(stat -c %a out/inputs/one.txt)" = 640
    test "$(stat -c %y out/inputs/one.txt)" = "$(stat -c %y inputs/one.txt)"
    pass tree
    refuse copy inputs inputs/alpha
    test ! -e inputs/alpha/inputs
    pass descendant
    refuse copy inputs out
    pass collision
    act copy --keep inputs out
    test -d 'out/inputs (copy)'
    pass keep
    act copy inputs/one.txt out
    echo CHANGED >inputs/one.txt
    act copy --skip inputs/one.txt out
    grep -qx original out/one.txt
    pass skip
    act copy --replace inputs/one.txt out
    grep -qx CHANGED out/one.txt
    pass replace
    act move 'out/inputs (copy)' spare
    test -f 'spare/inputs (copy)/one.txt'
    test ! -e 'out/inputs (copy)'
    pass move
    mkdir inputs/alpha/empty
    act zip inputs/alpha spare
    test -s spare/alpha.zip
    refuse zip inputs/alpha spare
    pass zip
    act extract spare/alpha.zip spare
    test -d spare/alpha/empty
    cmp 'inputs/alpha/café 2.txt' 'spare/alpha/café 2.txt'
    refuse extract spare/alpha.zip spare
    pass extract
    act delete --permanent spare/alpha
    test ! -e spare/alpha
    test -d inputs/alpha
    pass delete
)
run_contract "$root/original" main >"$root/main.log"
run_contract "$candidate" trial >"$root/trial.log"
cmp "$root/main.log" "$root/trial.log"
test "$(wc -l <"$root/main.log")" -eq 26
echo "Both implementations passed all 26 shared cases"
cat "$root/main.log"
for binary in "$build/files" "$candidate"; do
    printf '%s bytes, %s direct shared libraries, %s\n' "$(stat -c %s "$binary")" "$(readelf -dW "$binary" |awk '/NEEDED/{n++}END{print n+0}')" "$binary"
done
