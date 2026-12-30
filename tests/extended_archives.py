# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare archive bytes with independent writers installed only on the test runner."""
import lzma
import os
import struct
import zipfile
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tarfile
import tempfile

binary = str(Path(sys.argv[1]).resolve(strict=True))
reference = str(Path(sys.argv[2]).resolve(strict=True)) if len(sys.argv)>2 else None
seven = os.environ.get("TEST_7Z") or shutil.which("7zz") or shutil.which("7z")
assert seven and shutil.which("zstd")
with tempfile.TemporaryDirectory() as root:
    os.chdir(root)
    os.environ.update(HOME=root, XDG_STATE_HOME=root+"/state")
    out = Path("out")
    out.mkdir()
    payload = Path("source")
    payload.mkdir()
    (payload/"empty").mkdir()
    rng = random.Random(72)
    for name, data in [("part", b"abc" * 120000), ("hello 🌎", b""),
                       ("escapes", bytes(range(256))*1024),
                       ("words", b"".join(rng.choice([b"hello ", b" world", b"go"]) for _ in range(80000))),
                       ("noise", rng.randbytes(150000))]:
        (payload/name).write_bytes(data)

    compared = set()

    def check(archive, folder, valid=True):
        path = out/folder
        assert not path.exists()
        cmd = [binary, "--file", "extract", archive, out]
        p = subprocess.run(cmd, capture_output=True, timeout=40)
        if not valid:
            assert p.returncode != 0 and not path.exists(), (archive,p.stderr)
            return
        assert not p.returncode, (archive, p.stderr)
        listing = subprocess.check_output([binary, "--archive-list", archive], timeout=25)
        assert b"Members" in listing and b"words" in listing
        for item in payload.iterdir():
            copy = path/item
            if item.is_dir():
                assert copy.is_dir()
            else:
                assert copy.read_bytes() == item.read_bytes()
        if reference:
            destination=Path("main") / folder
            destination.mkdir(parents=True)
            subprocess.run([reference,"--file","extract",archive,destination],check=True,
                           timeout=40,stdout=subprocess.DEVNULL)
            def tree(directory):
                return {str(p.relative_to(directory)):p.read_bytes() if p.is_file() else None
                        for p in directory.rglob("*")}
            assert tree(destination/folder)==tree(path), archive
            compared.add(str(archive))
        print("Passed", archive, flush=True)
    # Test bytes chosen to exercise overlapping x86 operands as well as
    # fixed-width branch and delta transforms. The data is never executed.
    (payload/"bytes").write_bytes(bytes(rng.choices([232, 233, 0, 255, 70, 100], k=64000)))
    encodings = [[], ["-mhc=off"], ["-m0=Copy"], ["-m0=LZMA", "-ms=off"],
                 ["-m0=BZip2"], ["-m0=LZMA2","-ms=off"], ["-m0=Deflate"],
                 ["-m0=BCJ","-m1=Deflate"]]
    encodings.extend([[f"-m0={name}", "-m1=LZMA2"] for name in
                      ("Delta:4", "BCJ", "PPC", "IA64", "ARM", "ARMT", "SPARC", "ARM64")])
    for i, opts in enumerate(encodings):
        name = "seven"+str(i)
        archive = Path(name+".7z")
        subprocess.run([seven, "a", "-t7z", "-bd", "-y", *opts, archive, payload],
                       check=True, stdout=subprocess.DEVNULL)
        check(archive,name)
        bad = bytearray(archive.read_bytes())
        bad[8] ^= 16
        Path("bad.7z").write_bytes(bad)
        check("bad.7z", "bad",False)
    subprocess.run([seven, "a", "-tzip", "-mm=XZ", "-bd", "-y", "xz.zip", payload],
                   check=True, stdout=subprocess.DEVNULL)
    with zipfile.ZipFile("xz.zip") as archive:
        assert any(info.compress_type == 95 for info in archive.infolist())
    check("xz.zip", "xz")
    with tarfile.open("plain.tar","w",format=tarfile.PAX_FORMAT) as tar:
        tar.add(payload)
    raw = Path("plain.tar").read_bytes()
    transforms = [lzma.FILTER_DELTA, lzma.FILTER_X86, lzma.FILTER_POWERPC, lzma.FILTER_IA64,
                  lzma.FILTER_ARM, lzma.FILTER_ARMTHUMB, lzma.FILTER_SPARC]
    for kind in transforms:
        options = {"dist": 4} if kind == lzma.FILTER_DELTA else {"start_offset": 65536}
        filters = [{"id": kind, **options}, {"id": lzma.FILTER_LZMA2, "preset": 1}]
        archive = Path(f"filter{kind}.tar.xz")
        archive.write_bytes(lzma.compress(raw, filters=filters))
        check(archive, f"filter{kind}")
    for level in (1,3,6,12,19):
        data = subprocess.check_output(["zstd","-q",f"-{level}","--check","-c"], input=raw)
        archive = Path(f"z{level}.tar.zst")
        archive.write_bytes(data)
        check(archive, f"z{level}")
        Path("bad.tar.zst").write_bytes(data[:-1]+bytes([data[-1]^1]))
        check("bad.tar.zst", "bad", False)
    # Plain directories and zero-length files are preserved across frame boundaries.
    packed = b"".join(subprocess.check_output(["zstd", "-q", "-c"], input=part)
                      for part in [raw[:3333], raw[3333:]])
    Path("frames.tar.zst").write_bytes(packed)
    check("frames.tar.zst", "frames")
    if reference:
        assert len(compared) == 30, compared
        print(f"Both implementations passed {len(compared)} additional archive comparisons")
    # Materialise a member beyond the former 256 MB ceiling, checking all bytes.
    archive = Path("large.zip")
    block = bytes(range(256)) * 4096
    with zipfile.ZipFile(archive,"w",compression=zipfile.ZIP_DEFLATED) as z:
        with z.open("large.bin", "w") as member:
            for _ in range(257):
                member.write(block)
    for exe, target in [(binary, out)] + ([(reference, Path("main"))] if reference else []):
        subprocess.run([exe, "--file", "extract", archive, target],
                       check=True, timeout=100, stdout=subprocess.DEVNULL)
        path = target/"large"/"large.bin"
        with path.open("rb") as stream:
            for _ in range(257):
                assert stream.read(len(block)) == block
            assert stream.read(1) == b""
        path.unlink()
    print("Passed 257 MB ZIP extraction and full byte comparison")
    # Check declared expansion limits without materialising an 8 GB test tree.
    for count, size, accept in ((1,1<<30,True),(1,(1<<30)+1,False),
                                (8,1<<30,True),(9,1<<30,False)):
        archive = Path("bound.zip")
        with zipfile.ZipFile(archive,"w",compression=zipfile.ZIP_DEFLATED) as z:
            for i in range(count):
                z.writestr(str(i),b"")
        data = bytearray(archive.read_bytes())
        offset=0
        for i in range(count):
            offset=data.index(b'PK\x01\x02',offset)
            struct.pack_into("<I",data,offset+24,size)
            offset+=4
        archive.write_bytes(data)
        result=subprocess.run([binary,"--archive-list",archive],capture_output=True)
        assert (result.returncode==0)==accept,(count,size,result.stderr)
        if accept:
            assert str(count*size).encode() in result.stdout
    print("Passed archive metadata boundaries at 1 GB per member and 8 GB total")
