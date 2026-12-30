# SPDX-License-Identifier: GPL-3.0-or-later
"""Observe a running Files window while the private test image comes and goes."""
import fcntl
import os
from pathlib import Path
import pty
import re
import select
import struct
import subprocess
import sys
import termios
import time

exe, uid, gid, root = sys.argv[1:]
directory = Path(root)
assert os.geteuid() == 0 and int(uid) > 0 and int(gid) > 0
assert os.readlink("/proc/self/ns/mnt") != os.readlink("/proc/1/ns/mnt")
assert directory.stat().st_uid == 0 and directory.stat().st_mode & 0o022 == 0
image, mount, home = directory/"ext4.img", directory/"LiveDisk", directory/"account"
assert image.is_file() and not image.is_symlink() and image.stat().st_uid == 0
mount.mkdir()
master, slave = pty.openpty()
fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 38, 130, 0, 0))
app = subprocess.Popen(["setpriv", "--reuid="+uid, "--regid="+gid, "--clear-groups",
                        "--no-new-privs", "env", "-i", "HOME="+str(home), "PATH=/absent",
                        exe, "--terminal", home], stdin=slave, stdout=slave, stderr=slave)
data = bytearray()


def observe(present):
    deadline = time.monotonic()+6
    while time.monotonic() < deadline:
        assert app.poll() is None
        if not select.select([master], [], [], .1)[0]:
            continue
        data.extend(os.read(master, 32768))
        while (end := data.find(b"\x1b[38;1H")) >= 0:
            frame = re.sub(rb"\x1b\[[0-9;]*[mH]", b"", data[:end])
            del data[:end+7]
            if b"PLACES" in frame and (b"LiveDisk" in frame) == present:
                return
    raise AssertionError(("mount visibility", present, bytes(data[-120:])))


try:
    observe(False)
    subprocess.run(["mount", "-t", "ext4", "-o", "loop,ro,nodev,nosuid,noexec", image, mount],
                   check=True)
    observe(True)
    subprocess.run(["umount", mount], check=True)
    observe(False)
    os.write(master, b"\x11")
    assert app.wait(timeout=4) == 0
    print("Passed live mount arrival and removal in the same running window without input")
finally:
    if app.poll() is None:
        app.kill()
        app.wait()
    if mount.is_mount():
        subprocess.run(["umount", mount], check=True)
    os.close(slave)
    os.close(master)
    mount.rmdir()
