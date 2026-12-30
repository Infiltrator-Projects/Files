#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
binary=$(realpath "$1")
profile=$2
version=$(<VERSION)
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
# Keep a trial build below the current release in Debian version order.
version+="~rewrite1"
if [[ $profile == aggressive ]]; then version+="+native1"; fi
tree=$(mktemp -d)
trap 'rm -rf -- "$tree"' EXIT
root=$tree/package
mkdir -p "$root/DEBIAN" dist
install -Dm755 "$binary" "$root/Programs/files"
install -Dm644 data/files.desktop "$root/usr/share/applications/files.desktop"
doc="$root/System/Resources/Documentation"
mkdir -p "$doc"
printf 'Files %s\nProfile: %s\nCommon: %s\n' "$version" "$profile" "$(cat common/VERSION)" >"$doc/Files-BUILD-INFO"
cat >"$root/DEBIAN/control" <<EOF
Package: files
Version: $version
Architecture: amd64
Maintainer: Infiltrator Projects
Section: utils
Priority: optional
Description: Files desktop file manager for InfiltratorOS
EOF
deb="dist/files_${version}_amd64.deb"
dpkg-deb --root-owner-group --build "$root" "$deb"
[[ -z $(dpkg-deb -f "$deb" Depends) && -z $(dpkg-deb -f "$deb" Pre-Depends) ]]
dpkg-deb -x "$deb" "$tree/unpacked"
cmp "$binary" "$tree/unpacked/Programs/files"
bash tools/audit.sh "$tree/unpacked/Programs/files"
bash tests/acceptance.sh "$tree/unpacked/Programs/files"
sha256sum "$deb" > "$deb.sha256"
sha256sum -c "$deb.sha256"
