#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# This script is PID 1 only in the disposable initramfs built by tests/usb.sh.
[ "$$" = 1 ] && [ -f /files ] && [ -d /modules ] || exit 1
/bin/busybox --install -s /bin
export PATH=/bin HOME=/home LC_ALL=C TZ=UTC
mount -t proc proc /proc
mount -t sysfs sys /sys
mount -t devtmpfs devtmpfs /dev
mount -t tmpfs tmpfs /tmp
exec </dev/console >/dev/console 2>&1
trap 'echo "USB fixture shutting down"; poweroff -f' EXIT
set -eu
for f in /modules/*.ko; do insmod "$f"; done
sleep 3
mkdir /mnt/source /mnt/target /mnt/phone /tmp/import /tmp/out
ls /sys/block
for dev in /dev/sda /dev/sdb; do
    name=${dev##*/}
    test "$(cat /sys/block/$name/removable)" = 1
    mount -t ext4 "$dev" /mnt/source
    if test -f /mnt/source/DCIM/picture.txt; then
        input=$dev
    else
        output=$dev
    fi
    umount /mnt/source
done
mount -t ext4 "$input" /mnt/source
mount -t ext4 "$output" /mnt/target
dd if=/dev/zero of=/tmp/writing.bin bs=1M count=96
# Wait for real syscall traffic in the single Files process. Freeze only
# that process until QEMU has detached the named virtual USB peripheral.
interrupt() {
    tag=$1
    source=$2
    destination=$3
    counter=$4
    export XDG_STATE_HOME=/tmp/state-$tag
    /files --file copy --contents "$source" "$destination" >/tmp/result 2>/tmp/error &
    pid=$!
    ready=false
    while kill -0 "$pid" 2>/dev/null; do
        while read -r key n; do
            if [ "$key" = "$counter:" ] && [ "$n" -gt 262144 ]; then
                kill -STOP "$pid"
                ready=true
                break 2
            fi
        done </proc/$pid/io
    done
    if ! $ready; then cat /tmp/error; echo "No live $tag transfer"; return 1; fi
    echo "REMOVE $tag"
    sleep 2
    kill -CONT "$pid"
    if wait "$pid"; then echo "Unexpected commit after $tag removal"; return 1; else rc=$?; fi
    cat /tmp/error
    test "$rc" = 1
    if test "$tag" != target; then test ! -e "$destination/${source##*/}"; fi
    echo "Passed virtual USB $tag loss during transfer"
}
interrupt source /mnt/source/DCIM/capture.bin /tmp/out rchar
interrupt target /tmp/writing.bin /mnt/target wchar
export XDG_STATE_HOME=/tmp/phone
jmtpfs -l
jmtpfs /mnt/phone
/files --volumes
/files --list /mnt/phone
small=$(find /mnt/phone -name picture.txt | head -1)
test -n "$small"
album=${small%/*}
/files --list "$album" | grep 'picture.txt'
/files --file copy --contents "$small" /tmp/import
cmp "$small" /tmp/import/picture.txt
echo "Passed virtual MTP phone enumeration and import"
# A provider is allowed to cache an entire object before satisfying the
# first read. Synchronise removal to the first read on the actual MTP
# backing file in the test harness, not to a read of that private cache.
export XDG_STATE_HOME=/tmp/phone-transfer
echo "START PHONE READ"
sleep 1
if /files --file copy --contents "$album/capture.bin" /tmp/import >/tmp/result 2>/tmp/error; then
    echo "Unexpected commit after phone removal"; exit 1
else
    rc=$?
fi
cat /tmp/error
test "$rc" = 1
test ! -e /tmp/import/capture.bin
grep -q "Portable device" /tmp/error
echo "Passed virtual phone loss during an MTP object read"
# Use separate, blank, removable devices with distinct sizes. The system
# bus, udev and UDisks2 all live inside the test guest.
export PATH=/usr/bin:/bin
export XDG_STATE_HOME=/tmp/drives
mkdir -p /run/udev /run/dbus /var/lib/dbus /etc/dbus-1/system.d /tmp/drives
tr -d - </proc/sys/kernel/random/uuid >/etc/machine-id
ln -s /etc/machine-id /var/lib/dbus/machine-id
dbus-daemon --system --fork
systemd-udevd --daemon
udevadm trigger --action=add
udevadm settle --timeout=10
echo "ADD BLANK USB DISKS"
sleep 4
udevadm settle --timeout=10
udisksd >/tmp/udisks.log 2>&1 &
sleep 3
cat /tmp/udisks.log
udisksctl status
for device in /sys/block/sd*; do
    if [ "$(cat "$device/removable")" != 1 ]; then continue; fi
    case "$(cat "$device/size")" in
        16384) ejector=/dev/${device##*/};;
        24576) power=/dev/${device##*/};;
    esac
done
test -b "$ejector" && test -b "$power"
/files --eject "$ejector"
sleep 1
test ! -e "$ejector" || test "$(cat /sys/block/${ejector##*/}/size)" = 0
echo "Passed real UDisks2 eject on virtual USB media"
/files --power-off "$power"
sleep 1
test ! -e "$power"
echo "Passed real UDisks2 power-off and removal from the guest USB bus"
echo "USB TESTS PASSED"
