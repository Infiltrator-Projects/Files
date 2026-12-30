# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the same independent archives with main and Files. No installed codecs in Files."""
import bz2
from io import BytesIO
import lzma
import os
from pathlib import Path
import random
import subprocess
import sys
import tarfile
import tempfile
import zipfile


def archive(name, data, kind=tarfile.USTAR_FORMAT, timestamp=0, pax=None):
    buf = BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=kind) as stream:
        info = tarfile.TarInfo(name)
        info.mtime = timestamp
        info.size = len(data)
        if pax:
            info.pax_headers = pax
        stream.addfile(info, BytesIO(data))
    return buf.getvalue()


def run(program, *args, ok=True):
    result = subprocess.run([program, *args], capture_output=True, timeout=25)
    assert result.returncode == (0 if ok else 1), (args, result.returncode, result.stderr[:500])
    return result.stdout


def extract(program, filename, data, expected_name, expected_bytes):
    path = Path(filename)
    path.write_bytes(data)
    dest = Path(filename + "-extracted")
    dest.mkdir()
    run(program, "--file", "extract", path, dest)
    files = [file for file in dest.rglob("*") if file.is_file()]
    assert len(files) == 1 and files[0].name == expected_name, (filename, files)
    assert files[0].read_bytes() == expected_bytes, filename


def zip_sample(method, extended):
    plain = b"Files archive comparison\n" * 160
    buf = BytesIO()
    limit = zipfile.ZIP64_LIMIT
    try:
        # Exercise real 64-bit end records and extra fields on small inputs.
        if extended:
            zipfile.ZIP64_LIMIT = 100
        with zipfile.ZipFile(buf, "w", compression=method) as writer:
            writer.writestr("item.txt", plain)
    finally:
        zipfile.ZIP64_LIMIT = limit
    encoded = buf.getvalue()
    assert (b"PK\x06\x06" in encoded) == extended
    return encoded, plain


def compare(program):
    data = b"Files archive comparison\n"
    long_name = "Examples " * 18 + "photo.txt"
    for style, kind in [("pax", tarfile.PAX_FORMAT), ("gnu", tarfile.GNU_FORMAT)]:
        extract(program, style + ".tar", archive(long_name, data, kind), long_name, data)
    extract(program, "fraction.tar", archive("name", data, tarfile.PAX_FORMAT, 17342567.55),
            "name", data)
    plain = archive("inner/document", data)
    extract(program, "book.tar.bz2", bz2.compress(plain), "document", data)
    extract(program, "book.tar.xz", lzma.compress(plain), "document", data)
    for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED, zipfile.ZIP_BZIP2, zipfile.ZIP_LZMA):
        for extended in (False, True):
            packed, plain = zip_sample(method, extended)
            extract(program, f"member-{method}-{int(extended)}.zip", packed, "item.txt", plain)


def additional(program):
    # Multiple bzip2 blocks, runs spanning block boundaries, raw and
    # compressed LZMA2 chunks, a dictionary wrap and distinct check types.
    content = random.Random(241).randbytes(213400) + b"ABCD" * 510000 + bytes(270013)
    plain = archive("example", content)
    extract(program, "relative.tar", archive("./sub/item", b"from-root"), "item", b"from-root")
    samples = {
        "small-block.tar.bz2": bz2.compress(plain, 1),
        "large-block.tbz2": bz2.compress(plain, 9),
        "dict.txz": lzma.compress(plain, preset=0),
        "crc32.tar.xz": lzma.compress(plain, check=lzma.CHECK_CRC32,
                                      filters=[dict(id=lzma.FILTER_LZMA2, dict_size=65536,
                                                    lc=2, lp=2, pb=1)]),
        "unchecked.tar.xz": lzma.compress(plain, check=lzma.CHECK_NONE),
    }
    for filename, packed in samples.items():
        extract(program, filename, packed, "example", content)
        assert b"example" in run(program, "--archive-list", filename)
        for i, sample in enumerate([packed[:-4], packed[:32] + bytes([packed[32] ^ 32]) +
                                    packed[33:], packed[:-5] + bytes([packed[-5] ^ 4]) + packed[-4:]]):
            damaged = f"bad{i}-{filename}"
            Path(damaged).write_bytes(sample)
            dest = Path(damaged + "-rejected")
            dest.mkdir()
            run(program, "--file", "extract", damaged, dest, ok=False)
            assert not list(dest.iterdir())
    run(program, "--file", "archive-copy", "dict.txz", "example", ".")
    assert Path("example").read_bytes() == content
    for i, extra in enumerate([{"path": "../outside"}, {"path": "/absolute"},
                               {"path": "dir/../other"}, {"linkpath": "other"},
                               {"GNU.sparse.size": "1"}]):
        bad = Path(f"pax{i}.tar")
        bad.write_bytes(archive("safe", b"hello", tarfile.PAX_FORMAT, pax=extra))
        run(program, "--archive-list", bad, ok=False)
        run(program, "--file", "extract", bad, ".", ok=False)
        assert not bad.with_suffix("").exists() and not Path("outside").exists()
    packed, _ = zip_sample(zipfile.ZIP_DEFLATED, True)
    end = packed.rindex(b"PK\x06\x06")
    locator = packed.rindex(b"PK\x06\x07")
    entry = packed.rindex(b"PK\x01\x02")
    for i, pos in enumerate((locator + 8, end + 32, end + 40, end + 48,
                             entry + 46 + len("item.txt") + 4)):
        damaged = bytearray(packed)
        damaged[pos:pos+8] = b"\xff" * 8
        bad = Path(f"broken{i}.zip")
        bad.write_bytes(damaged)
        run(program, "--archive-list", bad, ok=False)
        run(program, "--file", "extract", bad, ".", ok=False)
        assert not bad.with_suffix("").exists()
    path = Path("malformed.tar")
    wrong = bytearray(archive("safe", b"data", tarfile.PAX_FORMAT, pax={"path": "renamed"}))
    wrong[512:514] = b"99"
    path.write_bytes(wrong)
    run(program, "--archive-list", path, ok=False)
    print("Passed extended TAR and compressed stream checks, integrity refusals and selective copy")


programs = [Path(arg).resolve() for arg in sys.argv[1:]]
assert len(programs) in (1, 2)
for i, binary in enumerate(programs):
    with tempfile.TemporaryDirectory() as folder:
        original = Path.cwd()
        try:
            os.chdir(folder)
            os.environ.update(HOME=folder, XDG_DATA_HOME=folder + "/data",
                              XDG_CONFIG_HOME=folder + "/config", XDG_STATE_HOME=folder + "/state")
            compare(binary)
            if i == len(programs) - 1:
                additional(binary)
        finally:
            os.chdir(original)
if len(programs) == 2:
    print("Both implementations passed 13 shared archive cases (five TAR and eight ZIP variants)")
