# SPDX-License-Identifier: GPL-3.0-or-later
"""Disconnect only explicitly named virtual devices when the guest signals an active transfer."""
from pathlib import Path
import socket
import ctypes
import os
import select
import json
import subprocess
import sys
import time

args = ["qemu-system-x86_64", "-no-user-config", "-nodefaults", "-no-reboot",
        "-display", "none", "-serial", "stdio", "-qmp", "unix:monitor,server=on,wait=off",
        "-machine", "q35,accel=tcg", "-cpu", "max", "-smp", "2", "-m", "1024",
        "-kernel", sys.argv[1], "-initrd", "initrd", "-append",
        "console=ttyS0 rdinit=/init panic=-1 quiet loglevel=3 random.trust_cpu=on",
        "-device", "qemu-xhci,id=controller",
        "-device", "usb-mtp,id=phone,bus=controller.0,rootdir="+str(Path("phone").resolve())]
for name in ("source", "target"):
    args.extend(["-drive", f"file={name}.img,format=raw,if=none,id={name}disk",
                 "-device", f"usb-storage,id={name},drive={name}disk,bus=controller.0,removable=on"])
for name in ("eject", "power"):
    args.extend(["-drive", f"file={name}.img,format=raw,if=none,id={name}disk"])
requested = set()
complete = False
vm = subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
try:
    with socket.socket(socket.AF_UNIX) as sock:
        for i in range(100):
            if Path("monitor").exists() or vm.poll() is not None:
                break
            time.sleep(.1)
        if vm.poll() is not None:
            raise RuntimeError(vm.stdout.read().decode(errors="replace"))
        sock.connect("monitor")
        sock.settimeout(10)
        stream = sock.makefile("rb")
        assert "QMP" in json.loads(stream.readline())

        def command(method, **args):
            sock.sendall(json.dumps({"execute":method, "arguments":args}).encode()+b"\n")
            while True:
                result = json.loads(stream.readline())
                if "event" not in result:
                    assert "return" in result, result
                    return
        command("qmp_capabilities")
        for data in vm.stdout:
            line = data.decode(errors="replace").strip()
            print(line[:320])
            if line == "START PHONE READ":
                libc = ctypes.CDLL(None, use_errno=True)
                notify = libc.inotify_init1(os.O_CLOEXEC)
                assert notify >= 0 and libc.inotify_add_watch(notify, b"phone/DCIM/capture.bin", 1) >= 0
                try:
                    assert select.select([notify], [], [], 25)[0], "No MTP payload reached the guest"
                    os.read(notify, 4096)
                    command("device_del", id="phone")
                    requested.add("phone")
                    print("Removed the active MTP endpoint")
                finally:
                    os.close(notify)
            if line == "ADD BLANK USB DISKS":
                for name in ("eject", "power"):
                    command("device_add", driver="usb-storage", bus="controller.0", id=name,
                            drive=name+"disk", serial="Files"+name, removable=True)
            if line.startswith("REMOVE "):
                name = line[7:]
                assert name in ("phone", "source", "target") and name not in requested
                command("device_del", id=name)
                requested.add(name)
            if line == "USB TESTS PASSED":
                complete = True
        assert vm.wait(timeout=10) == 0 and complete and requested == {"source", "target", "phone"}
finally:
    if vm.poll() is None:
        vm.kill()
        vm.wait()
