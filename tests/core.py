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
    props = run("--properties", one/"Home", locale="de_DE.UTF-8")
    assert "Home" in props and "Zugriff " in props and "ACL-Regeln" in props
    refusal = run("--file", "rename", one/"Home", one/"Zara2", locale="de_DE.UTF-8", ok=False)
    assert "Vorgang" in refusal and "Quelle" in refusal and "[17]" in refusal
    assert str(one/"Home") in refusal and str(one/"Zara2") in refusal
    assert (one/"Home").exists() and (one/"Zara2").exists()
    print("Passed Common localisation, property and conflict labels, locale sorting and unchanged filenames")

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
    assert str(two) not in (state/"index-names-v1").read_text()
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
    other_groups = [gid for gid in os.getgroups() if gid != f.stat().st_gid]
    if other_groups:
        alternate = other_groups[0]
        run("--file", "ownership", f, f"{os.getuid()}:{alternate}")
        assert f.stat().st_gid == alternate
        run("--file", "ownership", f, pair)
        assert f.stat().st_gid == os.getgid()
        print("Passed a real group change and restoration under ordinary user authority")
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

    import base64
    import pty
    import select
    import termios
    import zipfile
    import tarfile

    archive = root/"sample.zip"
    file = root/"addition.txt"
    file.write_bytes(b"new member data")
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as z:
        z.comment = b"archive comment"
        z.writestr("original/node", b"payload" * 300)
    archive.chmod(0o640)
    run("--file", "archive-add", file, archive)
    assert archive.stat().st_mode & 0o777 == 0o640
    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None and z.comment == b"archive comment"
        assert z.read(file.name) == file.read_bytes() and z.read("original/node") == b"payload"*300
    before = archive.read_bytes()
    run("--file", "archive-add", file, archive, ok=False)
    assert archive.read_bytes() == before
    run("--file", "archive-copy", archive, "original/node", two)
    assert (two/"node").read_bytes() == b"payload"*300 and not (two/"addition.txt").exists()
    for member in ("original/node", "../unsafe", "missing"):
        run("--file", "archive-copy", archive, member, two, ok=False)
    with tarfile.open(root/"sample.tgz", "w:gz", format=tarfile.USTAR_FORMAT) as tar:
        tar.add(file, arcname="nested/in-tar")
    run("--file", "archive-copy", root/"sample.tgz", "nested/in-tar", two)
    assert (two/"in-tar").read_bytes() == file.read_bytes()
    print("Passed ZIP staged additions, collision handling, selective ZIP and compressed TAR copy")

    # Public interoperability fixture produced independently with Info-ZIP.
    locked = root/"locked.zip"
    locked.write_bytes(base64.b64decode(
        "UEsDBBQACQAIAO+dnl3unKxKIwAAAOYCAAAJAAAAc21hbGwudHh0rnC5nqV7X+wrwTM8wlgicz/iafzY"
        "cKv1sos/2RnmRjeDA8ZQSwcI7pysSiMAAADmAgAAUEsBAh4DFAAJAAgA752eXe6crEojAAAA5gIAAAkA"
        "AAAAAAAAAQAAAKSBAAAAAHNtYWxsLnR4dFBLBQYAAAAAAQABADcAAABaAAAAAAA="))
    def enter_password(answer, expected):
        pid, term = pty.fork()
        if pid == 0:
            os.execve(exe, [str(exe), "--file", "extract", str(locked), str(two)], env)
        output = b""
        sent = False
        try:
            while select.select([term], [], [], 6)[0]:
                try:
                    block = os.read(term, 4096)
                except OSError:
                    break
                if not block:
                    break
                output += block
                if not sent and b"hidden" in output:
                    assert not termios.tcgetattr(term)[3] & termios.ECHO
                    os.write(term, answer + b"\n")
                    sent = True
            status = os.waitpid(pid, os.WNOHANG)
            if status[0] == 0:
                time.sleep(0.1)
                status = os.waitpid(pid, os.WNOHANG)
            if status[0] == 0:
                os.kill(pid, 9)
                os.waitpid(pid, 0)
                raise AssertionError("Password prompt hung")
            assert sent and os.waitstatus_to_exitcode(status[1]) == expected, (output, status)
            assert answer not in output and termios.tcgetattr(term)[3] & termios.ECHO
        finally:
            os.close(term)
    enter_password(b"invalid-test-string", 1)
    assert not (two/"locked").exists()
    enter_password(b"public-test-string", 0)
    assert (two/"locked/small.txt").read_bytes() == b"verified data\n" * 53
    for item in state.rglob("*"):
        if item.is_file():
            assert b"public-test-string" not in item.read_bytes()
            assert b"invalid-test-string" not in item.read_bytes()
    print("Passed encrypted ZIP prompt, no echo, rejection, restoration and no saved password")

# Choose names that also occur as UI messages. Changing the language must
# leave the saved key, query, result filenames and index roots intact.
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    env = dict(HOME=tmp, PATH="/absent", XDG_STATE_HOME=tmp+"/state", XDG_CONFIG_HOME=tmp+"/cfg")
    directories = [root/f"Vol {i:02d}" for i in range(33)]
    for i, folder in enumerate(directories):
        folder.mkdir()
        (folder/"Home").write_text("Zürich 日本語", encoding="utf-8")
        (folder/"Datei").write_text("Ordner", encoding="utf-8")
        run("--index-add", folder, ok=i < 32)
    assert "Scanned 32, reused 0" in run("--index-rebuild")
    assert "Scanned 0, reused 32" in run("--index-refresh")
    assert set(run("--indexed", "=Home").splitlines()) == {str(d/"Home") for d in directories[:32]}
    assert len(run("--indexed", "text:Zürich").splitlines()) == 32
    run("--index-remove", directories[1])
    run("--index-add", directories[32])
    expected = {str(d/"Home") for d in directories if d != directories[1]}
    assert set(run("--indexed", "=Home").splitlines()) == expected
    print("Passed 32-root index, overflow refusal, Unicode content and root replacement at capacity")

    run("--save-search", "Home", directories[0], "=Home", locale="de_DE.UTF-8")
    for language in ("de_DE.UTF-8", "fr_FR.UTF-8", "C"):
        assert run("--search", "Home", locale=language).strip() == str(directories[0]/"Home")
        run("--search", "Persönlicher Ordner", locale=language, ok=False)
    tree = run("--accessibility-tree", directories[0], locale="de_DE.UTF-8")
    assert "Listeneintrag  Home" in tree and "Listeneintrag  Datei" in tree and "fokussiert" in tree
    print("Passed saved search identity and literal filenames across locales")
