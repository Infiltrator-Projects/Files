# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare Files output against the same trusted first-party packages via the Common ABI."""
import ctypes as c
from pathlib import Path
import subprocess
import sys
import os

resources, config = map(Path, sys.argv[1:3])
command = sys.argv[3:]
policy = config/"infiltrator"/"presentation.conf"
policy.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
env = dict(os.environ, LC_ALL="C", TZ="UTC", XDG_CONFIG_HOME=str(config.resolve()))
clock_format = c.CFUNCTYPE(c.c_bool, c.c_void_p, c.c_char_p, c.c_int64, c.c_int32,
                           c.c_bool, c.c_bool, c.c_double, c.c_double,
                           c.c_char_p, c.c_size_t, c.POINTER(c.c_size_t))
date_format = c.CFUNCTYPE(c.c_bool, c.c_void_p, c.c_int64, c.c_int, c.c_char_p,
                          c.c_size_t, c.POINTER(c.c_size_t))


class Clock(c.Structure):
    _fields_ = [("size", c.c_size_t), ("abi", c.c_uint32), ("id", c.c_char_p),
                ("format", clock_format)]


class Calendar(c.Structure):
    _fields_ = Clock._fields_[:3]+[("fields", c.c_void_p), ("format", date_format)]


def modules(kind, api):
    results = {}
    for file in sorted((resources/(kind.title()+"s")).glob("*.so")):
        library = c.CDLL(str(file.resolve()))
        entry = getattr(library, f"infiltratr_temporal_{kind}_provider_v1")
        entry.restype = c.POINTER(api)
        instance = entry()
        name = instance.contents.id.decode()
        assert name not in results and instance.contents.abi == 1
        results[name] = (library, instance)
    assert results
    return results


def render(provider, *args):
    n = c.c_size_t()
    buffer = c.create_string_buffer(512)
    ok = provider.contents.format(provider, *args, buffer, len(buffer), c.byref(n))
    assert ok and n.value == len(buffer.value) and n.value > 0, provider.contents.id
    return buffer.value.decode()


def show(epoch, clock, calendar, seconds):
    policy.write_text(f"version=3\nclock-mode={clock}\ncalendar={calendar}\n"
                      f"show-seconds={'true' if seconds else 'false'}\n"
                      "location-configured=true\nlatitude=-36.0\nlongitude=145.0\n")
    return subprocess.check_output([*command, "--timestamp", str(epoch)], env=env,
                                   timeout=10).decode().rstrip("\n")


clocks = modules("clock", Clock)
calendars = modules("calendar", Calendar)
checks = 0
for i in range(max(len(clocks), len(calendars))):
    clock = list(clocks)[i % len(clocks)]
    calendar = list(calendars)[i % len(calendars)]
    for instant, seconds in ((1704067200, False), (1709246096, True), (1780090041, True)):
        day = render(calendars[calendar][1], 2440588+instant//86400, 4)
        time = render(clocks[clock][1], b"C", instant*1000000, 0, seconds, False, -36., 145.)
        actual = show(instant, clock, calendar, seconds)
        assert actual == day+" "+time+"Z", (calendar, clock, instant, actual, day, time)
        checks += 1
print(f"Passed {checks} independent time comparisons for {len(clocks)} clocks and "
      f"{len(calendars)} calendars")
assert show(-1, "standard", "missing-calendar", True) == "calendar resource unavailable 23:59:59Z"
print("Passed explicit missing resource and pre-epoch presentation")
