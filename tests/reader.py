# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise a real Orca session on a private X server with disposable content."""
import fcntl
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as temp:
    base = Path(temp)
    folder = base/"listing"
    folder.mkdir()
    for n in ("alpha", "bravo"):
        (folder/n).touch()
    env = dict(os.environ, HOME=temp, LC_ALL="C.UTF-8", XDG_CONFIG_HOME=temp+"/config",
               XDG_STATE_HOME=temp+"/state", XDG_DATA_HOME=temp+"/resources",
               XDG_CACHE_HOME=temp+"/cache", GSETTINGS_BACKEND="memory", PYTHONUNBUFFERED="1")
    log = base/"reader.log"
    err = base/"stderr"

    def key(k):
        subprocess.run(["xdotool", "key", "--clearmodifiers", k], check=True, env=env)
        time.sleep(.25)

    def wait(check, description):
        until = time.monotonic()+9
        while time.monotonic() < until:
            if check():
                return
            time.sleep(.1)
        raise AssertionError(description)

    def speech():
        if not log.exists():
            return ""
        return "\n".join(s for s in log.read_text(errors="replace").lower().splitlines()
                         if "speak message" in s or "speech output" in s or "braille line" in s)

    reader = subprocess.Popen(["orca", "--debug", "--debug-file="+str(log)], env=env,
                              stdout=err.open("wb"), stderr=subprocess.STDOUT)
    p = None
    try:
        wait(lambda: log.exists() and log.stat().st_size > 3000, "Orca startup")
        time.sleep(2)
        assert reader.poll() is None
        p = subprocess.Popen([exe, folder], env=env)
        window = subprocess.check_output(["xdotool", "search", "--sync", "--onlyvisible",
                                          "--name", "^Files$"], text=True, timeout=6).splitlines()[0]
        subprocess.run(["xdotool", "windowfocus", "--sync", window], check=True)
        time.sleep(1)
        key("Down")
        wait(lambda: "bravo" in speech(), "Orca row output")
        print("Passed Orca output for keyboard selection")
        schedule = base/"state/files/schedule"
        schedule.mkdir(mode=0o700, parents=True, exist_ok=True)
        lock = schedule/("volume-"+format(folder.stat().st_dev, "x"))
        lock.touch(mode=0o600)
        with lock.open("r+") as f:
            fcntl.flock(f, fcntl.LOCK_EX)
            key("F7")
            subprocess.run(["xdotool", "type", "zulu"], check=True)
            key("Return")
            # The debug file uses block buffering. The last spoken line can
            # remain in Orca until its normal shutdown. Keep the writer
            # blocked throughout and check the flushed speech log as well.
            until = time.monotonic() + 4
            while "waiting for storage" not in speech() and time.monotonic() < until:
                time.sleep(.1)
            assert reader.poll() is None
            reader.terminate()
            reader.wait(timeout=5)
            assert "waiting for storage" in speech(), "Orca operation state"
            assert not (folder/"zulu").exists()
        wait(lambda: (folder/"zulu").is_dir(), "folder commit")
        key("ctrl+q")
        assert p.wait(timeout=4) == 0
        print("Passed Orca output for an operation waiting on another writer")
    except Exception:
        reader.terminate()
        try:
            reader.wait(timeout=2)
        except subprocess.TimeoutExpired:
            reader.kill()
            reader.wait()
        print(err.read_text(errors="replace")[-3800:])
        if log.exists():
            lines = log.read_text(errors="replace").splitlines()
            print("\n".join(x[:200] for x in [s for s in lines if any(term in s.lower()
                  for term in ("alpha", "bravo", "waiting for storage", "error", "traceback",
                               "exception", "speech output", "braille line"))][-28:]))
            print("\n".join(x[:200] for x in lines[-40:]))
            print("\n".join(x[:200] for x in [s for s in lines if any(term in s.lower() for term in
                ("speech", "focus manager", "activated", "active window", "exception"))][-30:]))
        raise
    finally:
        for process in (p, reader):
            if process and process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
