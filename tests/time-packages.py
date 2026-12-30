# SPDX-License-Identifier: GPL-3.0-or-later
"""Hosted integration only. Build pinned time packages after Files is built."""
import concurrent.futures
import csv
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

exe = Path(sys.argv[1]).resolve(strict=True)
assert os.getuid() and os.getenv("RUNNER_ENVIRONMENT") == "github-hosted"
with open("tests/providers.tsv") as manifest:
    rows = list(csv.DictReader(manifest, delimiter="\t"))
assert len(rows) == 54


def run(*args, cwd=None):
    return subprocess.check_output(args, cwd=cwd, text=True, timeout=100).strip()


def checkout(folder, name, sha):
    assert re.fullmatch(r"(?:Libraries|(?:Clock|Calendar)-[a-zA-Z0-9-]+)", name)
    assert re.fullmatch("[0-9a-f]{40}", sha)
    run("git", "init", "-q", folder)
    for attempt in range(3):
        try:
            run("git", "fetch", "-q", "--depth=1",
                f"https://github.com/Infiltrator-Projects/{name}.git", sha, cwd=folder)
            break
        except subprocess.CalledProcessError:
            if attempt == 2:
                raise
            time.sleep(2)
    run("git", "checkout", "--detach", "-q", sha, cwd=folder)
    assert run("git", "rev-parse", "HEAD", cwd=folder) == sha


def package(row):
    name, pin = row["Repository"], row["Common"]
    folder = build/name
    checkout(folder, name, row["Revision"])
    assert run("git", "rev-parse", "HEAD:common", cwd=folder) == pin
    (folder/"common").rmdir()
    (folder/"common").symlink_to(build/pin)
    options = []
    if name.startswith("Clock-"):
        lib = folder/"build/common/libinfiltratr-common.a"
        lib.parent.mkdir(parents=True)
        lib.symlink_to(build/"objects/libinfiltratr-common.a")
        options = ["-o", str(lib.relative_to(folder))]
    run("make", "-s", *options, "all", cwd=folder)
    obj, = (folder/"build").glob("*.so")
    assert "NEEDED" not in run("readelf", "-dW", obj)
    return (name.split("-")[0]+"s", obj)


with tempfile.TemporaryDirectory() as scratch:
    build = Path(scratch)
    for pin in set(row["Common"] for row in rows):
        checkout(build/pin, "Libraries", pin)
    pin, = set(row["Common"] for row in rows if row["Repository"].startswith("Clock-"))
    run("make", "-s", "-j3", "BUILD_DIR="+str(build/"objects"),
        "CFLAGS=-fPIC -flto -fvisibility=hidden -fstack-protector-strong "
        "-ffunction-sections -fdata-sections -O2 -march=x86-64 -mtune=generic",
        "all", cwd=build/pin)
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        modules = list(pool.map(package, rows))
    # No system installation or user settings changes. Only disposable files
    # under this fresh tree are owned by root. Files runs as the runner user.
    root = build/"root"
    resources = root/"System/Resources"
    uid, gid = str(os.getuid()), str(os.getgid())
    try:
        run("sudo", "install", "-d", "-m755", resources/"Calendars", resources/"Clocks")
        run("sudo", "install", "-d", "-o", uid, "-g", gid, "-m700", root/"home")
        run("sudo", "install", "-m755", exe, root/"files")
        for group in ("Clocks", "Calendars"):
            run("sudo", "install", "-m644", *(f for kind, f in modules if kind == group), resources/group)
        assert len(list(resources.glob("*/*.so"))) == len(modules)
        command = ["sudo", "env", "-i", "HOME=/home", "XDG_CONFIG_HOME=/home", "TZ=UTC",
                   "LC_ALL=C", "/usr/sbin/chroot", "--userspec="+uid+":"+gid, root, "/files"]
        subprocess.run([sys.executable, "tests/temporal.py", resources, root/"home", *command],
                       env=dict(os.environ, LC_ALL="C"), check=True, timeout=80)
        # An otherwise valid replacement from a writeable directory must be ignored.
        run("sudo", "chmod", "0777", resources/"Clocks")
        (root/"home/infiltrator/presentation.conf").write_text(
            "version=3\nclock-mode=binary\ncalendar=gregorian\nshow-seconds=true\n"
            "location-configured=false\nlatitude=0\nlongitude=0\n")
        assert "clock resource unavailable" in run(*command, "--timestamp", "1704067200")
        print("Passed untrusted resource directory refusal")
    finally:
        run("sudo", "rm", "-rf", "--", root)
