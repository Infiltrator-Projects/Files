#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test-only services in isolated network and mount namespaces. Use only loopback.
set -euo pipefail
[[ $EUID == 0 && $2 =~ ^[1-9][0-9]*$ && $3 =~ ^[1-9][0-9]*$ ]]
[[ $(readlink /proc/self/ns/mnt) != "$(readlink /proc/1/ns/mnt)" ]]
[[ $(readlink /proc/self/ns/net) != "$(readlink /proc/1/ns/net)" ]]
exe=$(realpath "$1")
owner=$2
group=$3
server=$(realpath "$4")
work=$(mktemp -d)
media="$work/mnt"
account="$work/account"
pid=
cleanup(){
    if mountpoint -q "$media"; then umount "$media" || return; fi
    if [[ -n $pid ]]; then kill "$pid" || true; wait "$pid" || true; fi
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'echo "Provider fixture failed on line $LINENO"; tail -n 20 "$work"/log* 2>/dev/null || true' ERR
ip link set lo up
chmod 755 "$work"
cd "$work"
mkdir -p "share/Test files" account/local mnt locks private run cache db
chmod 700 private
printf 'mounted byte fixture\n' >"share/Test files/item.txt"
chown -R "$owner:$group" account mnt
ordinary(){
    setpriv --reuid="$owner" --regid="$group" --clear-groups --no-new-privs "$@"
}
app(){
    ordinary env -i HOME="$account" XDG_STATE_HOME="$account/state" PATH=/absent "$exe" "$@"
}
exercise(){
    app --volumes | grep -F "$media" | grep -F remote
    app --list "$media" | grep -F 'Test files'
    app --find "$media" text:fixture | grep -F "Test files/item.txt"
    app --file copy --contents "$media/Test files/item.txt" "$account/local"
    cmp "share/Test files/item.txt" "$account/local/item.txt"
    rm "$account/local/item.txt"
}
# SSHFS speaks SFTP to a local OpenSSH subsystem on its normal pipes.
# No SSH service, login or credentials are needed in this namespace.
printf '#!/bin/sh\nexec /usr/lib/openssh/sftp-server -R\n' >sftp-local
chmod 755 sftp-local
sshfs "files.invalid:$work/share" "$media" -o ro,allow_other,ssh_command="$work/sftp-local"
exercise
umount "$media"
echo "Passed real OpenSSH SFTP subsystem through mounted SSHFS, search and copy"

# Launch only a private, read-only guest share. The test package was extracted
# without installing, enabling or starting any system service.
cat >"$work/fixture.conf" <<CONFIG
[global]
    server role = standalone server
    interfaces = lo
    bind interfaces only = yes
    smb ports = 445
    server min protocol = SMB2
    map to guest = Bad User
    guest account = nobody
    load printers = no
    disable spoolss = yes
    private dir = $work/private
    state directory = $work/db
    lock directory = $work/locks
    cache directory = $work/cache
    pid directory = $work/run
    ncalrpc dir = $work/run/ncalrpc
    log file = $work/log
[fixture]
    path = $work/share
    guest ok = yes
    guest only = yes
    read only = yes
CONFIG
setsid "$server" --foreground --no-process-group --configfile="$work/fixture.conf" >"$work/log.stdout" 2>&1 &
pid=$!
for i in {1..80}; do
    kill -0 "$pid"
    if [[ -r "$work/run/smbd.pid" ]]; then break; fi
    sleep .1
done
sleep .6
mount -t cifs //127.0.0.1/fixture "$media" -o "ro,guest,username=filesguest,uid=$owner,gid=$group,vers=3.0,nosuid,nodev,noexec"
exercise
umount "$media"
echo "Passed loopback Samba, mounted CIFS, search and copy"
