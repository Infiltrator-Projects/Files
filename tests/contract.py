# SPDX-License-Identifier: GPL-3.0-or-later
"""Independent operation and metadata checks in disposable user directories."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import struct
import zipfile
import tarfile

exe = Path(sys.argv[1]).resolve()


def invoke(*args, fail=False):
    r = subprocess.run([exe, *args], env=env, cwd=root, capture_output=True, timeout=120 if "empty-trash" in args else 25)
    assert r.returncode == int(fail), (args, r.returncode, r.stderr)
    return (r.stderr if fail else r.stdout).decode()


def op(*args, fail=False):
    return invoke("--file", *args, fail=fail)


def acl(*rows):
    return struct.pack("<I", 2) + b"".join(struct.pack("<HHI", t, p, uid) for t, p, uid in rows)


with tempfile.TemporaryDirectory(dir=Path.cwd()) as home:
    env = dict(PATH="/missing", HOME=home, LC_ALL="C", XDG_STATE_HOME=home+"/state",
               XDG_CONFIG_HOME=home+"/config", XDG_DATA_HOME=home+"/data")
    root = Path(home)/"workspace"
    root.mkdir()
    # Search never consumes bytes left by a longer previous read. Exercise
    # repeated suffixes, byte alignment and non-ASCII matches in the fast path.
    scan = root/"patterns"
    scan.mkdir()
    fixtures = ["x"*65527+"aaab"+"漢字"*11, "z", "", "AaaaB", "aaaaba", "漢字", "k"*88,
                "a"*1009+"AAB", "hello"*128, "Last one", "last ONE"]
    for i, body in enumerate(fixtures):
        (scan/str(i)).write_text(body)
    for pattern in ("a", "aa", "aaab", "aaaba", "AAB", "漢字", "B漢", "k"*88,
                    "k"*89, "hello", "elloh", "last ONE", "ast one", "XAAa"):
        for sensitive in [False, True]:
            prefix = "case:" if sensitive else ""
            expected = {str(scan/str(i)) for i, body in enumerate(fixtures)
                        if (pattern in body if sensitive else pattern.lower() in body.lower())}
            results = set(invoke("--find", scan, prefix+"text:"+pattern).splitlines())
            assert results == expected, (prefix, pattern, results, expected)
    print("Passed content search boundaries, overlapping matches, sensitivity and buffer reuse")
    identity = dict(s.split("=", 1) for s in invoke("--build-info").splitlines())
    assert identity["application-id"] == "au.com.infiltrator.files" and identity["build-profile"]
    assert identity["common-library"].startswith("infiltratr-common-")
    assert invoke("--version").strip() == "Files "+identity["version"]
    print("Passed Common project identity, application ID, build profile and version")

    unusual = root/"names"
    unusual.mkdir()
    for name in ("a\u202eb", "a\\u202eb", "c\u200bd", "e\u2069f", "g\u00a0h", "i\u034fj", "k\nl"):
        (unusual/name).touch()
    with open(os.fsencode(unusual)+b"/m\xffn", "wb"):
        pass
    mixed = "אבג 123.txt"
    (unusual/mixed).touch()
    exposed = invoke("--accessibility-tree", unusual)
    assert mixed in exposed and mixed in invoke("--list", unusual)
    op("rename", unusual/mixed, unusual/"ملف 123.txt")
    assert "ملف 123.txt" in os.listdir(unusual)
    for name in (r"a\u202eb", r"a\\u202eb", r"c\u200bd", r"e\u2069f", r"g\u00a0h",
                 r"i\u034fj", r"k\x0al", r"m\xffn"):
        assert name in exposed, (name, exposed)
    assert not any(c in exposed for c in "\u202e\u200b\u2069\u00a0\u034f")
    print("Passed distinguishable literal escapes, invalid bytes, bidi and invisible filename controls")

    src, out = root/"folder", root/"destination"
    src.mkdir()
    out.mkdir()
    f = src/"résumé"
    f.write_bytes(os.urandom(9*1024*1024+253))
    stamp = (1704067200123456789, 1714067200123456789)
    os.utime(f, ns=stamp)
    os.setxattr(f, "user.contract", b"\0binary\xff\x00")
    access, default = "system.posix_acl_access", "system.posix_acl_default"
    named = os.getuid()
    rules = f"u::rw-,u:{named}:r--,g::---,m::r--,o::---"
    fallback = f"u::rwx,u:{named}:r-x,g::---,m::r-x,o::---"
    undefined = 0xffffffff
    raw = acl((1, 6, undefined), (2, 4, named), (4, 0, undefined), (16, 4, undefined), (32, 0, undefined))
    op("acl", f, rules)
    assert os.getxattr(f, access) == raw
    props = invoke("--properties", f)
    assert rules in props and "user.contract" in props and f.stat().st_atime_ns == stamp[0]
    for bad in ["", "u::rwx", "g::rwx,u::rw-,o::---", "u::rw-,u:17777:r--,g::---,o::---",
                rules+",o::rwx", rules.replace("r--", "rwxz"), rules.replace(str(named), "-1")]:
        op("acl", f, bad, fail=True)
        assert os.getxattr(f, access) == raw
    symlink = root/"alias"
    symlink.symlink_to(f)
    op("acl", symlink, "u::rwx,g::---,o::---", fail=True)
    assert os.getxattr(f, access) == raw
    op("default-acl", src, fallback)
    child = src/"inherited"
    child.touch()
    assert os.getxattr(child, access) and fallback in invoke("--properties", src)
    op("copy", src, out)
    dest = out/src.name
    result = dest/f.name
    si, di = f.stat(), result.stat()
    assert (di.st_uid, di.st_gid, di.st_mode) == (si.st_uid, si.st_gid, si.st_mode)
    assert (di.st_atime_ns, di.st_mtime_ns) == stamp
    assert os.getxattr(result, access) == raw and os.getxattr(result, "user.contract") == b"\0binary\xff\x00"
    assert os.getxattr(dest, default) == os.getxattr(src, default)
    assert f.read_bytes() == result.read_bytes()
    op("default-acl", src, "none")
    op("acl", f, "u::rw-,g::---,o::---")
    assert default not in os.listxattr(src) and access not in os.listxattr(f)
    assert os.getxattr(dest, default) and os.getxattr(result, access) == raw
    print("Passed real ACL editing, inheritance, byte-exact metadata, times, readback and refusal")

    other = src/"RESUME"
    os.link(f, other)
    reason = op("rename", f, other, fail=True)
    assert str(f) in reason and str(other) in reason and "rename" in reason and "[17]" in reason
    assert other.samefile(f) and other.exists()
    other.unlink()
    for new in ("Résumé", "re\u0301sume\u0301", "📘"*63+"字"):
        target = src/new
        op("rename", f, target)
        assert target.name in os.listdir(src) and not f.exists()
        f = target
    op("trash", f)
    trashed, = (Path(home)/"data/Trash/files").iterdir()
    assert trashed.name.encode("utf-8")
    f.write_bytes(b"new")
    op("restore", trashed, fail=True)
    assert f.read_bytes() == b"new" and trashed.read_bytes() == result.read_bytes()
    op("restore", "--skip", trashed)
    assert f.read_bytes() == b"new" and trashed.exists()
    f.unlink()
    op("restore", trashed)
    assert f.read_bytes() == result.read_bytes()
    assert not invoke("--pending")
    print("Passed UTF-8 and normalisation, collision evidence, restore and original name preservation")


    # The empty request binds the full selection once, including entries
    # beyond the interactive batch size. Recovery objects are never swept.
    trash = Path(home)/"data/Trash/files"
    for i in range(517):
        (trash/f"receipt {i}").touch()
    pending = trash/".files-interrupted"
    pending.mkdir()
    op("empty-trash", "--permanent", fail=True)
    assert len(list(trash.iterdir())) == 518
    pending.rmdir()
    op("empty-trash", "--permanent")
    assert not list(trash.iterdir()) and not invoke("--pending")
    print("Passed emptying more than one batch and preserving interrupted recovery data")

    left, right = root/"Northern", root/"Southern"
    left.mkdir()
    right.mkdir()
    docx, odt, plain = left/"report.docx", right/"report.odt", left/"revocable.txt"
    plain.write_text("Read this text")
    for target, member, paragraph in [(docx, "word/document.xml", "w:p"),
                                       (odt, "content.xml", "text:p")]:
        with zipfile.ZipFile(target, "w", compression=zipfile.ZIP_DEFLATED) as document:
            document.writestr(member, f"<{paragraph}>Zürich &amp; &#x41;lpine</{paragraph}>")
            document.writestr("notes.xml", "irrelevant")
    assert set(invoke("--find-in", "text:Zürich & Alpine", left, right).splitlines()) == {str(odt), str(docx)}
    assert not invoke("--find-in", "text:irrelevant", left)
    invoke("--find-in", "text:test", left, root, fail=True)
    assert invoke("--find-in", "type:text/plain", left, right).strip() == str(plain)
    invoke("--tag", "reference", odt)
    for folder in [left, right]:
        invoke("--index-add", folder)
    for query, expected in [("collection:reference", {str(odt)}), ("in:Northern", {str(docx), str(plain)}),
                            ("text:Zürich", {str(docx), str(odt)})]:
        assert set(invoke("--indexed", query).splitlines()) == expected
        assert set(invoke("--find-in", query, left, right).splitlines()) == expected
    cache, = Path(home, "state").rglob("index-names-v1")
    assert plain.name in cache.read_text()
    if os.geteuid():
        plain.chmod(0)
        assert not invoke("--indexed", plain.name)
        assert plain.name not in cache.read_text()
        assert not invoke("--find-in", "text:Read this", left)
        plain.chmod(0o600)
        assert invoke("--indexed", plain.name).strip() == str(plain)
    invoke("--index-clear")
    assert not cache.exists() and plain.read_text() == "Read this text"
    assert "Scanned 2, reused 0" in invoke("--index-refresh")
    assert plain.name in cache.read_text()
    with zipfile.ZipFile(odt, "w") as document:
        document.writestr("content.xml", "<!DOCTYPE test><x>unsafe</x>")
    invoke("--find-in", "text:unsafe", right, fail=True)
    print("Passed selected roots, document text, type, collection, ACL changes and clearing derived names")

    for content, mime in [(b"\x7fELF"+bytes(80), "application/x-executable"),
                          (b"#!/bin/sh\n", "text/x-script"),
                          (b"%PDF-1.5", "application/pdf")]:
        plain.write_bytes(content)
        before = plain.stat().st_atime_ns
        report = invoke("--properties", plain)
        assert mime in report and "Type differs from filename" in report
        assert plain.stat().st_atime_ns == before
    plain.write_text("normal")
    os.setxattr(plain, "user.xdg.origin.url", b"https://example.invalid/personal?private=value")
    report = invoke("--properties", plain)
    assert "View only" in report and "example.invalid" in report and "personal" not in report
    os.removexattr(plain, "user.xdg.origin.url")
    os.setxattr(plain, "user.quarantine", b"1")
    assert "View only" in invoke("--properties", plain)
    print("Passed content-based classification, no atime changes, origin redaction and quarantine")

    nested = left/("n"*96)
    nested.mkdir()
    target = nested/"résumé.txt"
    target.write_bytes(bytes(range(256))*34+b"odd")
    (nested/"empty").mkdir()
    op("tar", left, right)
    archive = right/"Northern.tar"
    key = target.relative_to(left).as_posix()
    with tarfile.open(archive, "r:") as reader:
        assert reader.extractfile(key).read() == target.read_bytes()
        assert reader.getmember(nested.name+"/empty").isdir()
    assert "Expanded bytes" in invoke("--archive-list", archive)
    assert not (right/left.name).exists()
    op("extract", archive, right)
    assert (right/left.name/key).read_bytes() == target.read_bytes()
    op("tar", left, right, fail=True)
    (left/"unsupported").symlink_to(plain)
    op("tar", left, root, fail=True)
    assert not (root/"Northern.tar").exists() and not list(root.glob(".files-*"))
    print("Passed TAR creation, USTAR prefix, empty directory, independent readback and cleanup")
