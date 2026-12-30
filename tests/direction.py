# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare logical indexes with a supplied Unicode BidiCharacterTest file.
The graphical filename field has an explicit left-to-right base. Files makes
formatting controls visible before this step, so they are excluded here.
No data file is needed to build or run the program or its ordinary checks.
"""
from pathlib import Path
import subprocess
import sys

exe = Path(sys.argv[1]).resolve(strict=True)
corpus = Path(sys.argv[2]).read_text(encoding="utf-8").splitlines()
print(corpus[0], flush=True)
controls = {0x61c, 0x200e, 0x200f, *range(0x202a, 0x202f), *range(0x2066, 0x206a)}
requests, expected, lines = [], [], []
for i, line in enumerate(corpus, 1):
    if not line.strip() or line.startswith("#"):
        continue
    codes, direction, _, _, order = line.split(";")
    if direction != "0":
        continue
    points = [int(x, 16) for x in codes.split()]
    if any(x in controls for x in points):
        continue
    assert len(points) <= 288 and max(points) <= 0xffff
    requests.append(f"{len(points)} {codes}\n")
    expected.append(order.strip())
    lines.append(i)

assert len(requests) > 40000
r = subprocess.run([exe, "--direction"], input="".join(requests), text=True,
                   capture_output=True, check=True, timeout=60)
failures = []
for i, (got, want) in enumerate(zip(r.stdout.splitlines(), expected, strict=True)):
    if got != want:
        failures.append((lines[i], requests[i].strip(), want, got))
print(f"Compared {len(expected)} explicit LTR cases without direction controls. "
      f"{len(failures)} mismatches")
for item in failures[:4]:
    print(item)
assert not failures
