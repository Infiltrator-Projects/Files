# SPDX-License-Identifier: GPL-3.0-or-later
"""Matched, warm-cache operation timings. No thresholds on shared runners."""
import os
import shutil
from pathlib import Path
import statistics
import resource
import subprocess
import sys
import tempfile
import time


def measure(root, programs):
    cases = ("exact", "content", "copy", "bulk", "tree")
    samples = {(case, name): [] for case in cases for name in programs}
    cpu = {pair: [] for pair in samples}
    needle = "unique-reference-2026"
    source = root / "inputs"
    source.mkdir()
    for i in range(20):
        folder = source / f"group{i:02}"
        folder.mkdir()
        for j in range(100):
            (folder / f"record{j:03}.txt").write_text("plain text\n" * 36)
    match = source / "group17" / "marked.txt"
    match.write_text(needle + "\n")
    payload = root / "fixture.bin"
    payload.write_bytes(bytes(range(256)) * 65536)
    bulk = root / "bulk.bin"
    with bulk.open("wb") as stream:
        for _ in range(64):
            stream.write(bytes(range(256)) * 4096)
    tree = root / "tree"
    tree.mkdir()
    for i in range(4):
        sub = tree / str(i)
        sub.mkdir()
        for j in range(12):
            (sub / str(j)).write_bytes(bytes([i, j])*6144)
    copies = {"copy": payload, "bulk": bulk, "tree": tree}
    for name in programs:
        (root / name / "destination").mkdir(parents=True)
    for iteration in range(13):
        for case in cases:
            order = tuple(programs)
            for name in (order if iteration % 2 else reversed(order)):
                home = root / name
                destination = home / "destination"
                env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home / "config"),
                           XDG_STATE_HOME=str(home / "state"), XDG_DATA_HOME=str(home / "data"),
                           XDG_CACHE_HOME=str(home / "cache"), LC_ALL="C.UTF-8")
                if case in copies:
                    args = ["--file", "copy", copies[case], destination]
                else:
                    query = "=marked.txt" if case == "exact" else "text:" + needle
                    args = ["--find", source, query]
                before = resource.getrusage(resource.RUSAGE_CHILDREN)
                start = time.perf_counter_ns()
                result = subprocess.run([programs[name], *args], env=env, cwd=home, timeout=45,
                                        check=True, stdout=subprocess.PIPE)
                elapsed = (time.perf_counter_ns() - start) / 1e6
                after = resource.getrusage(resource.RUSAGE_CHILDREN)
                if case == "tree":
                    target = destination / tree.name
                    def contents(folder):
                        return {p.relative_to(folder): None if p.is_dir() else p.read_bytes()
                                for p in folder.rglob("*")}
                    if contents(tree) != contents(target):
                        raise RuntimeError(f"{name} tree differs")
                    shutil.rmtree(target)
                elif case in copies:
                    target = destination / copies[case].name
                    if target.read_bytes() != copies[case].read_bytes():
                        raise RuntimeError(f"{name} copy differs")
                    target.unlink()
                elif result.stdout.splitlines() != [os.fsencode(match)]:
                    raise RuntimeError(f"{name} {case} matched unexpected paths")
                if iteration:
                    samples[case, name].append(elapsed)
                    cpu[case, name].append(1000*(after.ru_utime-before.ru_utime+
                                                  after.ru_stime-before.ru_stime))
    print("Warm medians, twelve alternating runs, including process start. "
          "Search covers 2001 files. Copy covers 16 MiB, bulk 64 MiB, tree 48 files in 4 folders.")
    for (case, name), timings in samples.items():
        print(f"Timing {case:7} {name:8} {statistics.median(timings):.2f} ms "
              f"(range {min(timings):.2f} to {max(timings):.2f}, "
              f"median process CPU {statistics.median(cpu[case, name]):.2f} ms)")

    for case in cases:
        ratios = [trial / baseline for baseline, trial in
                  zip(samples[case, "main"], samples[case, "rewrite"])]
        wins = sum(value < 1 for value in ratios)
        print(f"Paired {case:7} rewrite faster in {wins}/{len(ratios)}, "
              f"median matched time change {100*(statistics.median(ratios)-1):+.1f}%")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        measure(Path(directory), {"main": Path(sys.argv[1]).resolve(strict=True),
                                  "rewrite": Path(sys.argv[2]).resolve(strict=True)})
