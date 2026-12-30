#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Integration fixture for an ephemeral hosted VM. Never accept a device argument.
set -euo pipefail
[[ $EUID != 0 && ${GITHUB_ACTIONS:-} == true && ${RUNNER_ENVIRONMENT:-} == github-hosted && $# == 1 ]]
exe=$(realpath "$1")
work=$(mktemp -d)
image="$work/fixture.img"
device=
owns_loop() {
    [[ $device =~ ^/dev/loop[0-9]+$ && -b $device ]] &&
        [[ $(sudo losetup --noheadings --output BACK-FILE "$device") == "$image" ]]
}
cleanup() {
    if [[ -n $device ]]; then
        owns_loop || return 1
        if findmnt --source "$device" >/dev/null; then
            sudo udisksctl unmount --no-user-interaction --block-device "$device" || return 1
        fi
        sudo losetup -d "$device" || return 1
    fi
    sudo rm -rf -- "$work"
}
trap cleanup EXIT
trap 'echo "UDisks2 fixture failed on line $LINENO"; sudo findmnt -o SOURCE,TARGET --source "$device" || true' ERR
truncate -s 48M "$image"
mkfs.ext4 -q -L FilesFixture "$image"
device=$(sudo losetup --find --show "$image")
owns_loop
sudo udevadm settle
sudo udisksctl info --block-device "$device" | grep -F org.freedesktop.UDisks2.Filesystem
if findmnt --source "$device"; then exit 1; fi
mkdir "$work/user"
sudo install -d -m 700 "$work/owner"
# Never change host policy. First try a regular user. On a headless runner
# policy may deny the operation. In that case check the refusal and test
# only the fixture with an explicitly authorised one-command CLI process.
as_owner=()
profile=user
app() {
    owns_loop || return 1
    [[ $1 == --mount || $1 == --unmount ]] && [[ $# == 1 ]] || return 1
    "${as_owner[@]}" env -i HOME="$work/$profile" XDG_STATE_HOME="$work/$profile/state" "$exe" "$1" "$device"
}
if ! where=$(app --mount 2>"$work/err"); then
    cat "$work/err"
    grep -F 'operating system denied' "$work/err"
    if findmnt --source "$device"; then exit 1; fi
    echo 'Observed real policy refusal and an unchanged device'
    as_owner=(sudo)
    profile=owner
    where=$(app --mount)
fi
echo "UDisks2 returned $where for $device"
[[ "$where" == /* ]]
sudo test -d "$where"
[[ $(sudo findmnt -n -o TARGET --source "$device") == "$where" ]]
echo "Verified real UDisks2 mount using the $profile profile"
# An open working directory held by the harness keeps the filesystem busy.
coproc HOLD { sudo bash -c 'cd "$1" && echo ready && read -r line' fixture "$where"; }
holder=$HOLD_PID
read -r -t 5 ready <&"${HOLD[0]}"
[[ $ready == ready ]]
if app --unmount 2>"$work/busy"; then exit 1; fi
cat "$work/busy"
grep -F 'Device busy' "$work/busy"
[[ $(sudo findmnt -n -o TARGET --source "$device") == "$where" ]]
echo release >&"${HOLD[1]}"
wait "$holder"
app --unmount
if findmnt --source "$device"; then exit 1; fi
echo 'Verified real UDisks2 busy refusal followed by clean unmount'
sudo awk -F '\t' -v node="$device" '
    $5 != node {exit 1}
    $7 == "request" {if (seen[$2]++) exit 1; requests++}
    $7 == "accepted" {if (seen[$2] != 1) exit 1; allowed++}
    $7 == "error=16" {if (seen[$2] != 1) exit 1; busy++}
    END {if(requests != 3 || allowed != 2 || busy != 1) exit 1}
' "$work/$profile/state/files/device-requests.log"
echo "Passed real UDisks per-request audit"
# A successful separately authorised operation must not leave a usable
# grant with the original Files identity. Exercise the same real loop node
# after the authorised client and its system bus connection have exited.
if [[ $profile == owner ]]; then
    as_owner=()
    profile=user
    if app --mount >"$work/retry" 2>"$work/retry-error"; then exit 1; fi
    grep -F 'operating system denied' "$work/retry-error"
    if findmnt --source "$device"; then exit 1; fi
    echo "Passed fresh unprivileged denial after authorised UDisks actions"
fi
