#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Disposable disk images only. Execute inside a private mount namespace on a hosted runner.
set -euo pipefail
[[ $EUID == 0 && $2 =~ ^[1-9][0-9]*$ && $3 =~ ^[1-9][0-9]*$ ]]
[[ $(readlink /proc/self/ns/mnt) != "$(readlink /proc/1/ns/mnt)" ]]
exe=$(realpath "$1")
owner=$2
group=$3
tmp=$(mktemp -d)
mnt="$tmp/media"
home="$tmp/account"
cleanup(){
    if mountpoint -q "$mnt"; then umount "$mnt" || return; fi
    rm -rf -- "$tmp"
}
trap cleanup EXIT
trap 'echo "Storage fixture failed on line $LINENO"; cat "$tmp/err" "$tmp/reason" 2>/dev/null || true' ERR
chmod 711 "$tmp"
mkdir "$mnt" "$home"
mkdir "$home/return"
chown "$owner:$group" "$home" "$home/return"
chmod 700 "$home"
app(){
    setpriv --reuid="$owner" --regid="$group" --clear-groups --no-new-privs \
        env -i HOME="$home" XDG_STATE_HOME="$home/state" XDG_DATA_HOME="$home/data" "$exe" "$@"
}
head -c 4194304 /dev/urandom >"$home/content"
chown "$owner:$group" "$home/content"
chmod 600 "$home/content"
mount -t tmpfs -o "size=1m,mode=0700,uid=$owner,gid=$group" none "$mnt"
if app --file copy "$home/content" "$mnt" 2>"$tmp/err"; then exit 1; fi
grep -i 'no space' "$tmp/err"
test -z "$(ls -A "$mnt")"
mount -o remount,ro "$mnt"
if app --file new-file "$mnt/impossible" 2>"$tmp/err"; then exit 1; fi
grep -i 'read-only' "$tmp/err"
test -z "$(ls -A "$mnt")"
umount "$mnt"
echo "Passed full volume and read-only destination"
for system in ext4 xfs btrfs vfat exfat ntfs3; do
    image="$tmp/$system.img"
    truncate -s 512M "$image"
    [[ -f $image && ! -L $image ]]
    opts=loop,nodev,nosuid,noexec
    case "$system" in
        ext4) mkfs.ext4 -q "$image" ;;
        xfs) mkfs.xfs -q "$image" ;;
        btrfs) mkfs.btrfs -q "$image" ;;
        vfat) mkfs.fat -F 32 "$image" ;;
        exfat) mkfs.exfat "$image" ;;
        ntfs3) mkfs.ntfs --quick --force "$image" ;;
    esac
    case "$system" in
        vfat|exfat|ntfs3) opts="$opts,uid=$owner,gid=$group,fmask=0177,dmask=0077" ;;
    esac
    if ! mount -t "$system" -o "$opts" "$image" "$mnt"; then
        if [[ $system == ext4 ]]; then exit 1; fi
        echo "Unavailable on runner kernel - $system"
        continue
    fi
    case "$system" in
        ext4|xfs|btrfs) chown "$owner:$group" "$mnt" ;;
    esac
    stat -c '%a %u:%g %n' "$mnt"
    setpriv --reuid="$owner" --regid="$group" --clear-groups --no-new-privs mkdir "$mnt/test"
    stat -c '%a %u:%g %n' "$mnt/test"
    app --list "$mnt" | grep -F "$mnt/test"
    app --file new-file "$mnt/test/Alpha"
    app --file rename "$mnt/test/Alpha" "$mnt/test/aLPHa"
    test "$(ls -A "$mnt/test")" = aLPHa
    app --file delete --permanent "$mnt/test/aLPHa"
    echo "Verified case-only rename on $system"
    # A source stamped at creation time can accidentally land on a precision
    # boundary. Exercise both a whole even second and a fractional timestamp.
    if [[ $system == vfat || $system == exfat || $system == ntfs3 ]]; then
        touch -m -d '@1704067200' "$home/content"
        if app --file copy "$home/content" "$mnt/test" 2>"$tmp/reason"; then
            cmp "$home/content" "$mnt/test/content"
            test "$(stat -c '%u %g %a %y' "$home/content")" = "$(stat -c '%u %g %a %y' "$mnt/test/content")"
            echo "Verified strict whole-second copy on $system"
            rm "$mnt/test/content"
        else
            test -z "$(ls -A "$mnt/test")"
            cat "$tmp/reason"
            echo "Whole-second metadata refused on $system"
        fi
    fi
    touch -m -d '@1704067200.123456789' "$home/content"
    if app --file copy "$home/content" "$mnt/test" 2>"$tmp/reason"; then
        cmp "$home/content" "$mnt/test/content"
        test "$(stat -c '%u %g %a %y' "$home/content")" = "$(stat -c '%u %g %a %y' "$mnt/test/content")"
        echo "Verified byte-for-byte copy on $system with fractional timestamp and ownership"
        if [[ $system == ext4 || $system == xfs || $system == btrfs ]]; then
            app --file folder "$mnt/test/other"
            app --file copy "$mnt/test/content" "$mnt/test/other"
            cmp "$mnt/test/content" "$mnt/test/other/content"
            sync -f "$mnt"
            if filefrag -v "$mnt/test/other/content" | grep 'shared'; then
                echo "Observed shared extents on $system"
            else
                echo "Verified ordinary copy on $system"
            fi
            app --file move "$mnt/test/other/content" "$tmp/account/return"
            cmp "$mnt/test/content" "$home/return/content"
            rm -f "$home/return/content"
        fi
    else
        cat "$tmp/reason"
        [[ $system == vfat || $system == exfat || $system == ntfs3 ]]
        test -z "$(ls -A "$mnt/test")"
        echo "Strict copy refused on $system, no incomplete publication"
        app --file copy --contents "$home/content" "$mnt/test"
        cmp "$home/content" "$mnt/test/content"
        test -f "$home/content"
        test "$(stat -c '%u %a' "$mnt/test/content")" = "$owner 600"
        echo "Verified private data export on $system"
    fi
    umount "$mnt"
    if [[ $system == ext4 ]]; then
        python3 -I tests/hotplug.py "$exe" "$owner" "$group" "$tmp"
    fi
    rm "$image"
done
app --pending
