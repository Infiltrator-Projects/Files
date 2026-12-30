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
for lib in $(ldd root/bin/jmtpfs | awk '$2=="=>" && $3~/^\//{print $3} $1~/^\//{print $1}'); do
    cp -L --parents "$lib" root
done
# libmtp needs the guest glibc UCS-2 converters. They are VM test data.
cp -a --parents /usr/lib/x86_64-linux-gnu/gconv root
printf 'root:x:0:0:root:/home:/bin/sh\n' >root/etc/passwd
printf 'root:x:0:\n' >root/etc/group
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
python3 -u "$harness/usb.py" "packages/boot/vmlinuz-$rev"
