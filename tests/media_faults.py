# SPDX-License-Identifier: GPL-3.0-or-later
"""Loss of the backing store in a private mount namespace on an ephemeral VM.
Only the disposable image generated here can be mapped. Never accept a device.
"""
import os
from pathlib import Path
import signal
import subprocess as sp
import sys
import tempfile
import time
import uuid

assert os.geteuid() == 0 and os.environ.get("RUNNER_ENVIRONMENT") == "github-hosted"
assert os.readlink("/proc/self/ns/mnt") != os.readlink("/proc/1/ns/mnt")
exe = Path(sys.argv[1]).resolve(strict=True)
uid, gid = map(int, sys.argv[2:4])
assert uid > 0 and gid > 0


def command(*args):
    return sp.check_output(args, text=True, timeout=45).strip()


def scenario(read):
    name = "files-"+uuid.uuid4().hex
    with tempfile.TemporaryDirectory() as tmp:
        home = Path(tmp)
        image, mount, output = home/"test.img", home/"media", home/"out"
        home.chmod(0o711)
        mount.mkdir()
        output.mkdir()
        os.chown(output, uid, gid)
        with image.open("xb") as handle:
            handle.truncate(192 << 20)
        command("mkfs.ext4", "-q", "-E", "lazy_itable_init=0,lazy_journal_init=0", image)
        loop = command("losetup", "--find", "--show", image)
        path = Path("/dev/mapper", name)
        mapped = mounted = suspended = False
        child = None
        try:
            assert command("losetup", "-n", "-O", "BACK-FILE", loop) == str(image)
            sectors = command("blockdev", "--getsz", loop)
            linear = f"0 {sectors} linear {loop} 0"
            command("dmsetup", "create", name, "--uuid", name, "--table", linear)
            mapped = True

            def change(table):
                nonlocal suspended
                assert command("dmsetup", "info", "-c", "--noheadings", "-o", "uuid", name) == name
                command("dmsetup", "suspend", "--nolockfs", "--noflush", name)
                suspended = True
                command("dmsetup", "load", name, "--table", table)
                command("dmsetup", "resume", name)
                suspended = False

            command("mount", "-o", "nodev,nosuid,noexec", path, mount)
            mounted = True
            os.chown(mount, uid, gid)
            src, dest = (mount/"source", output) if read else (output/"source", mount)
            src.mkdir()
            os.chown(src, uid, gid)
            block = os.urandom(65536)
            for i in range(768):
                file = src/str(i)
                file.write_bytes(block)
                os.chown(file, uid, gid)
            # A fresh mount avoids satisfying the interrupted read from cache.
            command("umount", mount)
            mounted = False
            command("mount", "-o", "nodev,nosuid,noexec", path, mount)
            mounted = True
            env = dict(HOME=str(output), XDG_STATE_HOME=str(output/"state"), PATH="/absent")
            child = sp.Popen([exe, "--file", "copy" if read else "move", src, dest],
                             stdout=sp.PIPE, stderr=sp.PIPE, env=env, user=uid, group=gid,
                             extra_groups=[])
            deadline = time.monotonic()+15
            while True:
                stages = list(dest.glob(".files-*/new"))
                if stages and next(stages[0].iterdir(), None):
                    break
                if child.poll() is not None:
                    raise AssertionError(("copy stopped before fault", child.returncode, child.communicate()))
                assert time.monotonic() < deadline, "stage not reached"
                time.sleep(.0002)
            child.send_signal(signal.SIGSTOP)
            assert os.WIFSTOPPED(os.waitpid(child.pid, os.WUNTRACED)[1])
            assert not (dest/"source").exists()
            change(f"0 {sectors} error")
            child.send_signal(signal.SIGCONT)
            stdout, stderr = child.communicate(timeout=40)
            print(stderr[:600].decode(), flush=True)
            assert child.returncode == 1 and b"source" in stderr and b"0 completed" in stderr
            log = (output/"state/files/operations.log").read_text()
            assert "\tSTART\t" in log and "\tEND\t" in log and "errno=" in log
            change(linear)
            assert not (dest/"source").exists()
            if read:
                assert not list(output.glob(".files-*"))
            else:
                assert len(list(src.iterdir())) == 768
                assert all((src/str(i)).read_bytes() == block for i in range(768))
            print("Passed lost block device during", "read" if read else "staged cross-volume move",
                  "with explicit failure and no partial publication", flush=True)
        finally:
            if child and child.poll() is None:
                child.kill()
                child.wait(timeout=15)
            if suspended:
                command("dmsetup", "resume", name)
            if mounted:
                command("umount", mount)
            if mapped:
                assert command("dmsetup", "info", "-c", "--noheadings", "-o", "uuid", name) == name
                command("dmsetup", "remove", "--retry", name)
            assert command("losetup", "-n", "-O", "BACK-FILE", loop) == str(image)
            command("losetup", "-d", loop)


scenario(True)
scenario(False)
