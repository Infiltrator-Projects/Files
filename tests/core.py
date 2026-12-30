#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Integration fixtures only. The Files process has no helper search path."""
import fcntl
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

exe = Path(sys.argv[1]).resolve()


def run(*args, ok=True, locale="C"):
    proc = subprocess.run([exe, *args], env=dict(env, LC_ALL=locale), capture_output=True,
                          timeout=10, text=True)
    assert proc.returncode == (0 if ok else 1), (args, proc.returncode, proc.stderr)
    return proc.stdout if ok else proc.stderr


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    env = dict(os.environ, HOME=tmp, PATH="/absent", XDG_STATE_HOME=tmp+"/state",
               XDG_CONFIG_HOME=tmp+"/config", XDG_DATA_HOME=tmp+"/data")
    state = root/"state/files"
    one, two = root/"one", root/"two"
    one.mkdir()
    two.mkdir()
    for n in ("Åland", "Ärlig", "Örn", "Zara10", "Zara2", "Home"):
        (one/n).touch()
    assert [Path(p).name for p in run("--list", one, locale="sv_SE.UTF-8").splitlines()] == [
        "Home", "Zara2", "Zara10", "Åland", "Ärlig", "Örn"]
    page = run("--snapshot", one, locale="de_DE.UTF-8")
    assert "DATEIEN" in page and "Ordner" in page and "Home" in page
    assert "DATEIEN" not in run("--snapshot", one, locale="ja_JP.UTF-8")
    print("Passed Common localisation, locale sorting and unchanged filenames")

    run("--file", "new-file", one/"test")
    key = state/"schedule"/("volume-"+format(one.stat().st_dev, 'x'))
    with key.open("r+") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        proc = subprocess.Popen([exe, "--file", "folder", one/"waiting"], env=env,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            time.sleep(0.18)
            assert proc.poll() is None and not (one/"waiting").exists()
            shm = Path("/dev/shm")
            if shm.is_dir() and shm.stat().st_dev != one.stat().st_dev and os.access(shm, os.W_OK):
                with tempfile.TemporaryDirectory(dir=shm) as remote:
                    run("--file", "folder", Path(remote)/"independent")
                    assert proc.poll() is None
        finally:
            fcntl.flock(lock, fcntl.LOCK_UN)
            out, err = proc.communicate(timeout=10)
        assert proc.returncode == 0 and (one/"waiting").is_dir(), err
    assert not run("--pending")
    print("Passed cross-process scheduling and journal closure")

    one_file = one/"waiting"/"demo%.txt"
    two_file = two/"demo.txt"
    one_file.write_text("search text")
    two_file.touch()
    (one/".demo").touch()
    (one/"alias").symlink_to(two, target_is_directory=True)
    run("--index-add", one)
    run("--index-add", one/"waiting", ok=False)
    run("--index-add", two)
    assert "Scanned 3, reused 0" in run("--index-rebuild")
    assert "Scanned 0, reused 3" in run("--index-refresh")
    assert set(run("--indexed", "demo").splitlines()) == {str(one_file), str(two_file)}
    assert run("--indexed", "text:search").strip() == str(one_file)
    one_file.rename(one/"waiting"/"moved")
    assert "Scanned 1, reused 2" in run("--index-refresh")
    assert run("--indexed", "demo").strip() == str(two_file)
    private = root/"config/infiltrator/files"
    private.mkdir(parents=True)
    rule = private/"search-private.ini"
    rule.write_text("[Privacy]\nversion=1\ncount=1\nuri-0=file://"+str(two)+"\n")
    assert not run("--indexed", "demo")
    rule.unlink()
    assert run("--indexed", "demo").strip() == str(two_file)
    cache = state/"index-names-v1"
    assert cache.stat().st_mode & 0o777 == 0o600
    cache.write_bytes(b"damaged\x00cache")
    run("--index-refresh", ok=False)
    run("--index-rebuild")
    run("--index-remove", two)
    assert not run("--indexed", "demo")
    assert str(two) not in cache.read_text()
    print("Passed index reuse, changes, privacy, damaged cache and root removal")

    f = one/"test"
    pair = f"{os.getuid()}:{os.getgid()}"
    run("--file", "ownership", f, pair)
    for bad in ["0", "1:", "1:2:3", "-1:0", "4294967295:1"]:
        run("--file", "ownership", f, bad, ok=False)
    run("--file", "ownership", one/"alias", pair, ok=False)
    if os.getuid() != 0:
        run("--file", "ownership", f, "0:0", ok=False)
        assert f.stat().st_uid == os.getuid()
    else:
        run("--file", "ownership", f, "1001:1001")
        assert (f.stat().st_uid, f.stat().st_gid) == (1001, 1001)
        run("--file", "ownership", f, pair)
    print("Passed ownership policy, identity and invalid IDs")

    import struct
    pic = one/"sample.custom"
    pic.write_bytes(struct.pack('<2sI4xI', b'BM', 62, 54) +
                    struct.pack('<IiiHHII16x', 40, 2, 1, 1, 24, 0, 8) + bytes(8))
    def thumb():
        return subprocess.run([exe, "--thumbnail", pic], env=env, timeout=3,
                              capture_output=True).stdout.startswith(b"P6\n")
    assert not thumb()
    for spec in ("2:preview:extra:custom:bmp", "1:delete:extra:custom:bmp",
                 "1:preview:extra:custom:exec", "1:preview:x:png:bmp",
                 "1:preview:png:custom:png", "1:preview:dir/path:custom:bmp"):
        run("--provider-add", spec, ok=False)
    spec = "1:preview:extra:custom:bmp"
    run("--provider-add", spec)
    assert thumb() and spec in run("--providers")
    run("--provider-disable", "extra")
    assert not thumb() and str(pic) in run("--list", one)
    run("--provider-enable", "extra")
    assert thumb()
    run("--provider-remove", "extra")
    assert not thumb()
    (state/"providers-v1").write_text("Files providers 9\ninvalid\n")
    run("--providers", ok=False)
    assert str(pic) in run("--list", one)
    assert not thumb()
    print("Passed provider capabilities, ABI version, conflicts, disabling and browsing")
