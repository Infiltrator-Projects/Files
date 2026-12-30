# SPDX-License-Identifier: GPL-3.0-or-later
"""Test-only X11 observer. Run alone on a disposable display and session bus."""
import ctypes as c
import os
from pathlib import Path
import select
from statistics import median
import subprocess
import sys
import tempfile
import time


class MapEvent(c.Structure):
    _fields_ = [("type", c.c_int), ("serial", c.c_ulong), ("synthetic", c.c_int),
                ("display", c.c_void_p), ("parent", c.c_ulong), ("window", c.c_ulong),
                ("override_redirect", c.c_int)]


x = c.CDLL("libX11.so.6")
x.XOpenDisplay.restype = c.c_void_p
x.XDefaultRootWindow.restype = c.c_ulong
display = c.c_void_p(x.XOpenDisplay(None))
assert display.value, "X11 display unavailable"
descriptor = x.XConnectionNumber(display)
root = c.c_ulong(x.XDefaultRootWindow(display))
x.XSelectInput(display, root, c.c_long(1 << 19))  # SubstructureNotifyMask
event = (c.c_long * 24)()


def first_map(process):
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        assert process.poll() is None, "Files exited before mapping a window"
        if not x.XPending(display):
            select.select([descriptor], [], [], .05)
            continue
        x.XNextEvent(display, event)
        mapped = MapEvent.from_buffer(event)
        if mapped.type != 19 or mapped.synthetic or mapped.override_redirect:
            continue
        geometry = [c.c_ulong(), c.c_int(), c.c_int(), c.c_uint(), c.c_uint(),
                    c.c_uint(), c.c_uint()]
        if (mapped.parent == root.value and
                x.XGetGeometry(display, c.c_ulong(mapped.window),
                               *(c.byref(part) for part in geometry)) and
                geometry[3].value >= 320 and geometry[4].value >= 240):
            return time.monotonic()
    raise TimeoutError("No visible top-level window")


def run(binary, home, folder):
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home / "config"),
               XDG_DATA_HOME=str(home / "data"), XDG_STATE_HOME=str(home / "state"),
               XDG_CACHE_HOME=str(home / "cache"), LC_ALL="C.UTF-8", GDK_BACKEND="x11",
               GSK_RENDERER="cairo", GTK_A11Y="none", GSETTINGS_BACKEND="memory")
    x.XSync(display, 1)
    start = time.monotonic()
    process = subprocess.Popen([binary, folder], cwd=home, env=env)
    try:
        mapped = first_map(process)
        time.sleep(1)
        assert process.poll() is None, "Files exited after mapping"
        rollup = Path(f"/proc/{process.pid}/smaps_rollup").read_text()
        pss = next(int(line.split()[1]) for line in rollup.splitlines()
                   if line.startswith("Pss:"))
        return (mapped - start) * 1000, pss / 1024
    finally:
        if process.poll() is None:
            process.terminate()
        try:
            process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


programs = dict(main=Path(sys.argv[1]).resolve(), rewrite=Path(sys.argv[2]).resolve())
results = {name: [] for name in programs}
with tempfile.TemporaryDirectory() as directory:
    base = Path(directory)
    target = base / "documents"
    target.mkdir()
    for i in range(128):
        (target / f"item-{i:03}.txt").write_bytes(b"local document\n")
    for name in programs:
        (base / name).mkdir()
    for iteration in range(7):
        for name in (programs if iteration % 2 else reversed(programs)):
            sample = run(programs[name], base / name, target)
            if iteration:
                results[name].append(sample)
x.XCloseDisplay(display)
for name, pairs in results.items():
    times, footprints = zip(*pairs)
    print(f"Desktop {name:7} first map {median(times):.2f} ms "
          f"(range {min(times):.2f} to {max(times):.2f}), "
          f"median process PSS after 1 s {median(footprints):.2f} MB "
          f"(range {min(footprints):.2f} to {max(footprints):.2f})")
