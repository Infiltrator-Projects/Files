# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify the original 1 GB and 8 GB limits with complete output, one tree at a time."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

programs = [Path(arg).resolve(strict=True) for arg in sys.argv[1:]]
assert programs
with tempfile.TemporaryDirectory(dir=Path.cwd()) as tmp:
    root = Path(tmp)
    if shutil.disk_usage(root).free < 9 * (1 << 30):
        raise RuntimeError("Full archive check needs 9 GB of free scratch space")
    archive = root / "capacity.zip"
    # Distinct, compressible payloads keep the fixture small while making
    # member order, truncation, missing bytes and content mistakes visible.
    blocks = [bytes((i+j) % 256 for j in range(256)) * 4096 for i in range(8)]
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
        for index, block in enumerate(blocks):
            with z.open(f"member{index}", "w") as stream:
                for _ in range(1024):
                    stream.write(block)
    for index, program in enumerate(programs):
        home = root / str(index)
        home.mkdir()
        env = dict(os.environ, HOME=str(home), XDG_STATE_HOME=str(home/"state"),
                   XDG_CONFIG_HOME=str(home/"config"), XDG_DATA_HOME=str(home/"data"))
        subprocess.run([program, "--file", "extract", archive, home], cwd=home, env=env,
                       stdout=subprocess.DEVNULL, check=True, timeout=240)
        result = home/"capacity"
        assert len(list(result.iterdir())) == 8
        for i, expected in enumerate(blocks):
            path = result / f"member{i}"
            assert path.stat().st_size == 1 << 30
            with path.open("rb") as f:
                for _ in range(1024):
                    assert f.read(len(expected)) == expected
                assert f.read(1) == b""
            path.unlink()
        result.rmdir()
        print(f"Passed complete 8 GB extraction with eight 1 GB members and byte checks on {program.name}")
