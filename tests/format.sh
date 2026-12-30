#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Private CI mount namespace. All targets belong to one new disposable loop image.
set -euo pipefail
[[ $EUID == 0 && $(readlink /proc/self/ns/mnt) != "$(readlink /proc/1/ns/mnt)" ]]
exe=$(realpath "$1")
module=$(realpath "$2")
driver=$(realpath "$3")
other=$(realpath "$4")
root=$(mktemp -d)
loop=
client=
made=false
cleanup(){
    if [[ -n $client ]]; then kill "$client" 2>/dev/null || true; wait "$client" || true; fi
    if mountpoint -q "$root/view"; then umount "$root/view" || return; fi
    if [[ -n $loop ]]; then losetup -d "$loop"; fi
    umount /System || return
    if $made; then rmdir /System; fi
    rm -rf -- "$root"
}
if ! test -d /System; then mkdir /System; made=true; fi
mount -t tmpfs -o mode=0755 tmpfs /System
trap cleanup EXIT
install -D -m 0644 "$module" /System/Filesystems/FAT32.so
ln -s FAT32.so /System/Filesystems/Alias.so
install -m 0666 "$module" /System/Filesystems/Writable.so
test "$("$exe" --list-formats)" = $'fat32\tFAT32.so'
"$exe" --list-format-choices | grep -F $'fat32\tFAT32.so\t32\t2\t0\tdefault'
python3 - "$root/disk" <<'PY'
import struct,sys
with open(sys.argv[1],"xb") as disk:
    # Two independent 2 GB partitions and one 4 MB sentinel fixture.
    disk.truncate((1<<32)+(6<<20))
    disk.seek(446)
    disk.write(struct.pack("<B3xB3xII",0,12,2048,1<<22))
    disk.write(struct.pack("<B3xB3xII",0,0x83,2048+(1<<22),1<<22))
    first = 2048+(1<<23)
    disk.write(struct.pack("<B3xB3xII",0,0xda,first,8192))
    disk.seek(510)
    disk.write(b"\x55\xaa")
    disk.seek(first*512)
    disk.write(b"Z"*(4<<20))
PY
loop=$(losetup --find --show --partscan "$root/disk")
[[ "$loop" =~ ^/dev/loop[0-9]+$ ]]
target=$loop'p1'
blank=$loop'p2'
fixture=$loop'p3'
for i in {1..50}; do [[ -b $target && -b $blank && -b $fixture ]] && break; sleep .1; done
[[ -b $target && -b $blank && -b $fixture && $(losetup -n -O BACK-FILE "$loop") == "$root/disk" ]]
sys=/sys/class/block/$(basename "$target")
IFS=: read -r major minor < "$sys/dev"
sequence=$(cat "$sys/../diskseq")
run=("$exe" --format fat32 FAT32.so 32)
partition=("$target" "$major" "$minor" "$sequence")
reject(){ if "$@"; then echo "unexpected success"; exit 1; fi; }
reject "$exe" --format fat32 FAT32.so 32 "$root/disk" "$major" "$minor" "$sequence"
reject "${run[@]}" "$loop" "$major" "$minor" "$sequence"
reject "${run[@]}" "$target" "$major" "$minor" "$((sequence+1))"
reject "${run[@]}" "${partition[@]}" "" 2147483648
reject "$exe" --format fat32 Alias.so 32 "${partition[@]}"
reject "$exe" --format fat32 FAT32.so 16 "${partition[@]}"
udevadm settle
udisksctl info --block-device "$target" | grep 'org.freedesktop.UDisks2.Block'
mkdir -p "$root/broker"
HOME="$root/broker" XDG_STATE_HOME="$root/broker" "$driver" --check-exclusive "$target"
grep -q $'open-exclusive\t.*\taccepted$' "$root/broker/files/device-requests.log"
cmp -n 4096 "$target" /dev/zero
"${run[@]}" "${partition[@]}"
mkdir "$root/view"
mount -o nodev,nosuid,noexec -t vfat "$target" "$root/view"
touch "$root/view/qualified"
reject "${run[@]}" "${partition[@]}"
test -e "$root/view/qualified"
umount "$root/view"
fsck.fat -n "$target"
echo 'Passed Common v2 FAT32 formatting, refusal, probe, kernel mount and independent read-only check'

# Exercise the application itself in a fresh home and a private X server.
# Start outside the mount. Confirm the partition by typing its exact name.
[[ -n $DISPLAY && -b $target && $(losetup -n -O BACK-FILE "$loop") == "$root/disk" ]]
export HOME="$root/home" XDG_STATE_HOME="$root/state" XDG_CONFIG_HOME="$root/config"
mkdir -p "$HOME"
"$exe" --window "$HOME" &
client=$!
wid=$(timeout 10 xdotool search --sync --onlyvisible --name '^Files$' | head -1)
xdotool windowfocus --sync "$wid"
request(){
    xdotool key alt+shift+j
    sleep .2
    xdotool type --delay 20 "$(basename "$target")"
    xdotool key Return
    sleep .4
    if [[ $# == 2 && $2 == 1 ]]; then xdotool key Down; fi
    xdotool key --delay 180 Return Return
    if [[ $# == 2 ]]; then
        sleep .2
        xdotool type --delay 30 'TEST_EXT2'
        xdotool key Return
    fi
    sleep .2
    xdotool type --delay 25 "$1"
    xdotool key Return
}
request "CANCEL"
sleep .4
mount -o ro,nodev,nosuid,noexec -t vfat "$target" "$root/view"
test -f "$root/view/qualified"
umount "$root/view"
[[ $(cat "$sys/../diskseq") == "$sequence" && $(losetup -n -O BACK-FILE "$loop") == "$root/disk" ]]
request "ERASE $(basename "$target")"
sleep 1
stop_client(){
    xdotool key ctrl+q
    for n in {1..150}; do
        if ! kill -0 "$client" 2>/dev/null; then break; fi
        sleep .1
    done
    if kill -0 "$client" 2>/dev/null; then exit 1; fi
    wait "$client"
    client=
}
stop_client
mount -o ro,nodev,nosuid,noexec -t vfat "$target" "$root/view"
test ! -e "$root/view/qualified"
umount "$root/view"
fsck.fat -n "$target"
echo 'Passed desktop Format Volume cancellation, selection and confirmed reformat on an isolated partition'

# Install a second real first-party module. Select its row by ID even if
# directory order differs. Write a label only accepted by this provider.
install -m 0644 "$other" /System/Filesystems/EXT2.so
choices=$("$exe" --list-format-choices)
printf '%s\n' "$choices"
[[ $(wc -l <<<"$choices") == 2 ]]
which_row=$(awk -F '\t' '$1=="ext2" && $2=="EXT2.so" && $3==2 {print NR-1}' <<<"$choices")
[[ $which_row == 0 || $which_row == 1 ]]

# The pinned provider preserves its boot area. A host-side write after
# VOLUME.format, even one that improves auto-detection, must fail this test.
reused=$target
cmp -n 4096 "$blank" /dev/zero
[[ $(blkid -p -s TYPE -o value "$reused") == vfat ]]
for target in "$blank" "$reused"; do
    [[ -b $target && $(cat "$sys/../diskseq") == "$sequence" ]]
    [[ $(losetup -n -O BACK-FILE "$loop") == "$root/disk" ]]
    head -c 1024 "$target" >"$root/before"
    "$exe" --window "$HOME" &
    client=$!
    wid=$(timeout 10 xdotool search --sync --onlyvisible --name '^Files$' | head -1)
    xdotool windowfocus --sync "$wid"
    request "ERASE $(basename "$target")" "$which_row"
    for n in {1..100}; do
        if [[ $(blkid -p -n ext2 -s LABEL -o value "$target") == TEST_EXT2 ]]; then break; fi
        sleep .1
    done
    sleep 1
    stop_client
    cmp -n 1024 "$root/before" "$target"
    wipefs --no-act "$target"
    [[ $(blkid -p -n ext2 -s LABEL -o value "$target") == TEST_EXT2 ]]
    [[ $(blkid -p -n ext2 -s TYPE -o value "$target") == ext2 ]]
    e2fsck -fn "$target"
    mount -o ro,nodev,nosuid,noexec -t ext2 "$target" "$root/view"
    mountpoint -q "$root/view"
    umount "$root/view"
    echo "Passed EXT2 selection, boot area preservation, label, read-only check and explicit kernel mount on $target"

    # Keep unfiltered detection separate from the provider's own checks.
    # Only the independently reproduced EXT2 #7 collision is recognised.
    status=0
    detected=$(blkid -p -s TYPE -o value "$target") || status=$?
    if [[ $status == 0 ]]; then
        [[ $detected == ext2 && $(blkid -p -s LABEL -o value "$target") == TEST_EXT2 ]]
        echo "Passed automatic EXT2 detection on $target"
    else
        [[ $target == "$reused" && -z $detected && ( $status == 2 || $status == 8 ) ]]
        [[ $(blkid -p -n vfat -s TYPE -o value "$target") == vfat ]]
        types=$(wipefs --no-act --noheadings --output TYPE "$target" | awk '{print $1}' | LC_ALL=C sort -u)
        [[ $types == $'ext2\nvfat' ]]
        echo "::warning::Automatic detection failed on reused media (blkid exit $status, ext2 and vfat signatures). See https://github.com/Infiltrator-Projects/Filesystem-EXT2/issues/7"
    fi
done

# A provider that Files has never seen. Its filename, ID, chosen input and
# expected probe value are deliberately unrelated. No write by the host is OK.
g++ -std=c++20 -O2 -ffreestanding -fno-exceptions -fno-rtti -fPIC -fvisibility=hidden \
    -Icommon/include -nostdlib -shared -Wl,-z,defs,-z,relro,-z,now,-z,noexecstack,--build-id=none \
    tests/format_provider.cpp -o "$root/Unrelated.so"
install -m 0644 "$root/Unrelated.so" /System/Filesystems/Unrelated.so
"$exe" --list-format-choices | grep -F $'fixture_73\tUnrelated.so\t701\t2\t0\tdefault'
[[ $(losetup -n -O BACK-FILE "$loop") == "$root/disk" ]]
IFS=: read -r major minor <"/sys/class/block/$(basename "$fixture")/dev"
synthetic(){
    "$exe" --format fixture_73 Unrelated.so "$1" "$fixture" "$major" "$minor" "$sequence" "${@:2}"
}
unchanged_except_marker(){
    python3 - "$fixture" "$1" <<'PY'
import struct, sys
expected = bytearray(b"Z" * (4 << 20))
struct.pack_into("<I", expected, 123457, int(sys.argv[2]))
with open(sys.argv[1], "rb") as part:
    actual = part.read(len(expected) + 1)
if actual != expected:
    raise SystemExit("The partition differs from the provider's requested writes")
PY
}
synthetic 701
unchanged_except_marker 701
reject synthetic 946 forbidden-label
reject synthetic 946 "" 256
unchanged_except_marker 701
synthetic 946
unchanged_except_marker 946
reject synthetic 947  # Required check reports errors after the write.
unchanged_except_marker 947
reject synthetic 948  # Probe disagrees.
unchanged_except_marker 948
reject synthetic 950  # Formatter reports failure after the write.
unchanged_except_marker 950
reject synthetic 951  # Formatter returns success without writing.
unchanged_except_marker 950
echo "Passed unfamiliar Common v2 provider, exact partition bytes and required checks on edited variants"
