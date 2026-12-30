# SPDX-License-Identifier: GPL-3.0-or-later
"""Check review coverage against the original text, independently of test results."""
from collections import Counter
import hashlib
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
CLASSES = Counter(FOUNDATION=25, CORE=341, ADVANCED=81, IFS=30, RESEARCH=16, DELEGATED=21)
SEPARATE = {"DELEGATED": "Delegated", "RESEARCH": "Research", "IFS": "Deferred"}
BODY_HASH = "4acd7d283e06f9fd8f2e4baa39a113288c886904068fedf5e7fe278ba48a1da8"


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def rows(filename, heading):
    records = (ROOT / "tests" / filename).read_text(encoding="utf-8").splitlines()
    require(records and records[0].split("\t") == heading, f"Bad header in {filename}")
    for record in records[1:]:
        columns = record.split("\t")
        require(len(columns) == len(heading), f"Column mismatch in {record!r}")
        yield columns


def check_core_review(reviews):
    # Original Core rows classified as Open at revision 194f59a.
    original = {169, 333, 358, 464, 465, 466, 467, 491, 515, 516, 545, 598, 599,
                600, 640, 643, 644, 654, 678, 679, 680, 696, 708, 710, 711, 732, 776}
    content = (ROOT / "CORE.md").read_text(encoding="utf-8")
    items = re.findall(r"^\| (\d+) \| (\w+) \| (.+) \|$", content, re.MULTILINE)
    require(Counter(int(n) for n, _, _ in items) == Counter(original),
            "Missing, duplicate or unexpected rows in the Core review")
    for number, classification, evidence in items:
        require(reviews.get(number) == classification, f"Stale Core review at {number}")
        require(evidence.strip(), f"Missing review notes at {number}")
    for path in re.findall(r"\]\(((?:src|tests|\.github)/[^)]+)\)", content):
        require((ROOT / path).is_file(), f"Missing Core evidence file {path}")
    totals = Counter(classification for _, classification, _ in items)
    print("Reconciled all 27 original Core gaps with the review ledger", dict(totals))


def check():
    data = (ROOT / "docs" / "FEATURES.md").read_bytes()
    body = data[data.index(b"# 1. Product shell and session model"):]
    require(hashlib.sha256(body).hexdigest() == BODY_HASH,
            "Original catalogue changed. Review the entire specification before updating its digest.")
    spec = []
    section = 0
    # The introduction grew after 0.1.61. Preserve the original tag's line numbers.
    for line_number, line in enumerate(body.decode("utf-8").splitlines(), 65):
        title = re.match(r"^# (\d+)\. ", line)
        if title:
            section += 1
            require(int(title[1]) == section, "Missing or out-of-order section")
        requirement = re.fullmatch(r"- \*\*(\S+)\*\* (.*)", line)
        if requirement:
            spec.append((str(line_number), str(section), requirement[1], requirement[2]))
    require(section == 35 and Counter(item[2] for item in spec) == CLASSES,
            "Unexpected catalogue classes or section count")
    ledger = rows("requirements.tsv", ["v0.1.61 line", "Section", "Class", "Review",
                                       "Original requirement"])
    counts = Counter()
    core = {}
    for expected, entry in zip(spec, ledger, strict=True):
        number, section, category, review, description = entry
        require((number, section, category, description) == expected,
                f"Review does not match catalogue line {expected[0]}")
        allowed = {SEPARATE[category]} if category in SEPARATE else {"Local", "Limited", "Platform", "Open"}
        require(review in allowed, f"Bad review class at line {number}")
        counts[review] += 1
        if category == "CORE":
            core[number] = review
    check_core_review(core)
    print(f"Reviewed {len(spec)} requirements across 35 sections, including release sequencing.")
    print("Review categories, not test results", dict(sorted(counts.items())))
    providers = list(rows("providers.tsv", ["Repository", "Revision", "Common", "ELF_bytes", "Undefined"]))
    require(len({p[0] for p in providers}) == 54 and
            Counter(p[0].split("-")[0] for p in providers) == {"Clock": 23, "Calendar": 31},
            "Unexpected provider inventory")
    for name, revision, common, size, symbols in providers:
        require(all(re.fullmatch("[0-9a-f]{40}", item) for item in (revision, common)) and
                size.isdigit() and int(size) > 0, f"Bad provider record for {name}")
        require(symbols == "-" or (name.startswith("Calendar-") and
                all(token.startswith("w ") for token in symbols.split(","))),
                f"Unexpected provider import for {name}")
    print("Verified 54 provider records")


if __name__ == "__main__":
    check()
