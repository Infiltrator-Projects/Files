#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# A private test VM. The host only supplies new regular files in this scratch
# directory. No host disks, USB redirection, networking, credentials or shares.
set -euo pipefail
[[ $EUID != 0 && ${RUNNER_ENVIRONMENT:-} == github-hosted && $# == 1 ]]
exe=$(realpath "$1")
harness=$PWD/tests
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$scratch"
qemu-system-x86_64 -device usb-mtp,help | head -20
mkdir -p root/{bin,etc,dev,proc,sys,tmp,run,modules,mnt,home} packages phone/DCIM
cp "$exe" root/files
cp "$harness/usb-init.sh" root/init
chmod 755 root/init
cp /bin/busybox root/bin/busybox
ln -s busybox root/bin/sh
cp "$(command -v jmtpfs)" root/bin/jmtpfs
# Real drive methods run in the guest too. Include only stock desktop
# executables, their dependencies and the rules for the synthetic disks.
daemon=$(dpkg-query -L udisks2 | grep '/udisksd$' | head -1)
test -x "$daemon"
mkdir -p root/usr/{bin,lib/udev/rules.d,share} root/etc/udev/rules.d root/run/dbus root/var/{lib/udisks2,log}
cp -L "$daemon" root/bin/udisksd
cp -L /usr/lib/systemd/systemd-udevd root/bin/
for tool in udevadm udisksctl dbus-daemon dbus-send eject; do
    cp -L "$(command -v "$tool")" root/usr/bin/
done
for file in /usr/lib/udev/rules.d/{60-persistent-storage,60-block,80-udisks2}.rules; do
    if [[ -e $file ]]; then cp "$file" root/usr/lib/udev/rules.d/; fi
done
for dir in /usr/share/udisks2 /usr/share/dbus-1/system.conf /usr/share/dbus-1/system.d /etc/libblockdev /etc/udisks2; do
    if [[ -e "$dir" ]]; then cp -rL --parents "$dir" root; fi
done
plugins=(/usr/lib/x86_64-linux-gnu/libbd_*.so.*)
for lib in "${plugins[@]}"; do cp -L --parents "$lib" root; done
while read -r lib; do
    cp -L --parents "$lib" root
done < <(ldd root/bin/udisksd root/bin/systemd-udevd root/usr/bin/* "${plugins[@]}" |
    awk '$2=="=>" && $3~/^\//{print $3} NF>1 && $1~/^\//{print $1}' | sort -u)
mkdir -p root/lib root/usr/share/misc
cp -L /usr/share/misc/magic.mgc root/usr/share/misc/
ln -s ../usr/lib/udev root/lib/udev
ln -s ../run root/var/run
for lib in $(ldd root/bin/jmtpfs | awk '$2=="=>" && $3~/^\//{print $3} NF>1 && $1~/^\//{print $1}'); do
    cp -L --parents "$lib" root
done
# libmtp needs the guest glibc UCS-2 converters. They are VM test data.
cp -a --parents /usr/lib/x86_64-linux-gnu/gconv root
printf 'root:x:0:0:root:/home:/bin/sh\nmessagebus:x:101:101:bus:/run:/bin/false\nnobody:x:65534:65534:nobody:/:/bin/false\n' >root/etc/passwd
printf 'root:x:0:\nmessagebus:x:101:\ndisk:x:6:\nplugdev:x:46:\nnogroup:x:65534:\n' >root/etc/group
ln -s /proc/mounts root/etc/mtab
# Unpack a matched stock kernel and modules without installing a kernel.
image=$(apt-cache depends linux-image-virtual | awk '$2~/^linux-image-[0-9]/ && !n++ {print $2}')
[[ $image =~ ^linux-image-[0-9.]+-[0-9]+-generic$ ]]
rev=${image#linux-image-}
echo "Guest kernel $rev"
apt-get download "$image" "linux-modules-$rev" "linux-modules-extra-$rev"
for package in *.deb; do dpkg-deb -x "$package" packages; done
if [[ ! -e packages/lib/modules ]]; then ln -s usr/lib packages/lib; fi
depmod -b "$scratch/packages" "$rev"
for mod in xhci_pci usb_storage sd_mod ext4 fuse; do
    modprobe -d "$scratch/packages" --show-depends -S "$rev" "$mod"
done >deps
n=0
while read -r file; do
    n=$((n+1))
    dst=$(printf 'root/modules/%04d.ko' "$n")
    case "$file" in
      *.zst) zstd -qdc "$file" >"$dst";;
      *.xz) xz -dc "$file" >"$dst";;
      *) cp "$file" "$dst";;
    esac
done < <(awk '$1=="insmod" && !seen[$2]++ {print $2}' deps)
(cd root && find . -print0 | cpio --quiet --null -o -H newc) >initrd
printf 'Camera image fixture\n' >phone/DCIM/picture.txt
python3 - <<'PY'
from pathlib import Path
with Path("phone/DCIM/capture.bin").open("wb") as f:
    for _ in range(96):
        f.write(bytes(range(256))*4096)
PY
for disk in source target; do truncate -s 192M "$disk.img"; done
mkfs.ext4 -q -F -d phone source.img
mkfs.ext4 -q -F target.img
truncate -s 8M eject.img
truncate -s 12M power.img
python3 -u "$harness/usb.py" "packages/boot/vmlinuz-$rev"
