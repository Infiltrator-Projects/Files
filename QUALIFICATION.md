# Files qualification and replacement decision

## Keep main

The C++20 rewrite passes the shared operation checks and produces a standalone executable. Replacing the current release would still remove working desktop and time presentation features. Ordinary file manager requirements remain incomplete independently of any work on InfiltratorFS.

This review compares [main 0.1.85](https://github.com/Infiltrator-Projects/Files/tree/d0bf36c5c6987786c2b6ec398f1a109f9a311bed) with [the benchmarked implementation](https://github.com/Infiltrator-Projects/Files/tree/7a1e7a79a74c28b755a2f86fc3f82f782ba78740). [Run 52700028735](https://github.com/Infiltrator-Projects/Files/actions/runs/52700028735) passed the comparison, acceptance and filesystem jobs. The [branch checks](https://github.com/Infiltrator-Projects/Files/actions?query=branch%3Arewrite%2Fcpp20) repeat these jobs on each commit. The figures below identify the measured revision explicitly. This is a branch trial. No production release or package publication is part of this decision.

## Scope of the original specification

The [original 0.1.61 catalogue](https://github.com/Infiltrator-Projects/Files/blob/f59143a805d9bec504fface42821a03691b62798/docs/FEATURES.md) defines 514 labelled requirements. The [line-by-line review](tests/requirements.tsv) preserves the original numbers and wording. [The catalogue check](tests/catalogue.py) pins the text from section 1 onwards, checks order, labels, completeness and classification, and validates the 54 reference build records. Section 35 defines sequencing. It adds no further feature rows.

| Original class | Local | Limited | Open | Platform | Total |
| --- | ---: | ---: | ---: | ---: | ---: |
| Foundation | 17 | 7 | 1 | 0 | 25 |
| Core | 180 | 124 | 27 | 10 | 341 |
| Advanced | 25 | 21 | 27 | 8 | 81 |
| Files review | 222 | 152 | 55 | 18 | 447 |

**Local** means the implementation covers a local case or enforces a stated boundary. **Limited** records partial support or incomplete qualification. **Open** means a function is missing. **Platform** identifies work that also requires an operating system contract, service, device or live test environment. These are engineering judgements. The counts do not measure tests passed or certified features.

The remaining 67 rows comprise 30 deferred InfiltratorFS items, 21 responsibilities explicitly delegated to other products or services and 16 research proposals. All 30 InfiltratorFS entries are excluded from this decision. The mixed filesystem matrix still requires live network testing. Formatting, partitioning, repair, full backup and other delegated functions stay with their owners.

## What the comparison proves

[The comparison script](tests/compare.sh) builds a [test adapter](tests/main_adapter.cpp) against the unchanged original core. It runs the adapter and the rewrite executable in separate temporary homes, using equivalent inputs, assertions and expected refusals. Each passed all **34 shared cases**. The adapter only exposes original engine calls to the harness. It never enters the trial package.

The shared checks cover directory and file creation, UTF-8 names, rename and collision handling, links, permission changes and refusal cases, sparse allocation, name and content search, tree transfers, descendant rejection, keep/skip/replace decisions, move, archive creation and extraction, permanent deletion, binary extended attributes and ZIP traversal. The script checks resulting data and filesystem state. The original tree also passed **25 of 25 original CTest tests** against its own build. Neither result establishes graphical equivalence.

| Measurement on the same hosted runner | Main | Rewrite |
| --- | ---: | ---: |
| Executable bytes | 1,977,960 | 629,976 |
| Direct ELF shared libraries | 10 | 0 |
| Exact name search over 2,001 files | 15.38 ms | 12.65 ms |
| Content search over 2,001 files | 33.14 ms | 37.54 ms |
| Copy 16 MiB and wait for completion | 59.85 ms | 60.39 ms |

The [benchmark](tests/benchmark.py) warms each case, alternates execution order and reports the median of six measured trials. It includes process startup and verifies the results outside the timing interval. File sizes refer to the application executables alone. Search and copy measurements include the original test adapter. The copy ranges overlapped. The [preceding runner](https://github.com/Infiltrator-Projects/Files/actions/runs/52699395986) reported different absolute timings. There is no consistent overall performance win.

## Standalone build and storage evidence

The [54 reference builds](tests/providers.tsv) cover 23 clocks and 31 calendars. Files uses the strict zero-import approach. The pinned [first-party Common sources](https://github.com/Infiltrator-Projects/Libraries/tree/40229eeab44333eb49039826aca43e6e70e5259b) compile into the program. The [ELF audit](tools/audit.sh) rejects a program interpreter, shared libraries, undefined symbols, startup arrays and writable executable segments. The [package test](tools/package.sh) checks both dependency fields and repeats the audit and acceptance tests on the unpacked binary. Portable and CPU-specific profile-guided builds passed. Address and undefined behaviour checks use a separate hosted executable.

The graphical backend needs a local X11-compatible display. Headless commands and text mode do not require it. The test harness provisions display tools, filesystem utilities and dependencies for the original build separately. No such tools are invoked to implement copying, searching, archiving or decoding in Files.

| Test environment | Observed behaviour |
| --- | --- |
| ext4, XFS and Btrfs | Strict copies matched the original bytes. XFS and Btrfs showed shared extents on same-volume copies. |
| FAT32, exFAT and NTFS3 | Strict copy refused unsupported metadata and published no partial destination. Explicit data-only export produced matching bytes on private mounts. |
| Full and read-only destinations | Refused publication. |
| Distinct writable volumes | Copied, checked and moved a tree with a symbolic link in both directions. |
| Staged copy interruption | Tested source and destination substitution and process termination, then inspected remaining objects and incomplete operation records. |
| Large inputs | Checked a sparse 5 GiB file and a bounded listing of 100,001 entries. The listing reports truncation. |

A subsequent test with an empty executable search path caught a first-use conflict. The [fix and regression tests](https://github.com/Infiltrator-Projects/Files/commit/5b6ad1fe99bd96c08de83a5943e851847b162848) are included in this branch. When the journal directory was first created beside a requested new folder, its parent changed timestamp. The creation check now binds the directory identity, type, permissions and owner and refuses an existing name. The other operations retain their source version checks. The regression suite covers first use, a substituted destination parent and changed parent permissions.

The table describes the benchmarked revision. On a [later run](https://github.com/Infiltrator-Projects/Files/actions/runs/52701060943) NTFS3 accepted the strict copy. A successful copy depends on the particular source metadata and mount options. The matrix now sets both an even whole-second timestamp and a specific fractional timestamp on the same input for each of FAT32, exFAT and NTFS3. On success it independently compares bytes, user, group, mode and modification time. A refused strict copy must leave the destination empty.

The [filesystem checks](tests/filesystems.sh) use disposable images in a private mount namespace with the application running unprivileged. The [interruption tests](tests/interruption.py) simulate process and pathname failures. They cannot establish durability after a physical power cut.

## User journeys and remaining gaps

| Catalogue sections and product journeys | Working evidence and limits |
| --- | --- |
| 1–4, 26. Open, navigate and retain context. GJ-01 to GJ-03 | [Window tests](tests/display.sh) move a live tab to another window and back, then verify its history by creating a folder. [Model checks](tests/driver.cpp) cover panes, selection, session state, inline edits, gallery and preview preferences. Some synchronous path probes remain. Cross-application drag and drop, locale-aware ordering, grouping and previous-session migration are incomplete. |
| 5–9, 13. Create, transfer, resolve conflicts and recover. GJ-05 to GJ-08 | [Operation checks](tests/acceptance.sh) exercise staged transfer, rename previews, templates, sparse and hard-linked data, conflict choices, merging, Trash and journal inspection. A queue belongs to one window. Resume, cross-window device scheduling, full recovery and multi-step undo remain incomplete. |
| 10–12, 21–22. Retrieve and inspect. GJ-03 and GJ-04 | Bounded recursive searches, saved queries, tags, privacy exclusions, comparisons, hashes and cancellable tree totals are available. An incremental multi-root index, durable collections, comprehensive origin and media metadata and automatic reference repair are missing. |
| 14–16. Removable and remote storage. GJ-09 and GJ-10 | Mounted volumes, kernel media attributes, labels and some already-mounted network URI mappings work. Test fixtures cover empty readers, removable partitions and fixed disks. Mount, unmount, safe eject, live authentication, phone import, unplug and network disconnect remain unqualified or absent. |
| 17–18, 20. Archives, opening and clipboard | [Interoperability checks](tests/interoperability.py) exercise ZIP, TAR and gzip, refusal of unsafe members, text mode and cross-volume moves. X11 clipboard data is checked in both directions. Archive editing, encrypted formats, full desktop associations, large clipboard transfers and application-to-application drops remain incomplete. |
| 19, 23, 29. Trust and authority | Ordinary permission changes are bounded. ACL editing, owner changes, a scoped privilege service and an external versioned provider interface are missing. [Preview checks](tests/previews.py) cover isolated PNG, BMP and baseline JPEG decoding and rejection of unsupported inputs. |
| 24. InfiltratorFS | Deferred in full. Ordinary mounted filesystem behaviour continues through Linux. |
| 25, 27–28, 32. Integration, keyboard and appearance. GJ-11 and GJ-12 | X11 tests exercise actual keyboard input, clipboard, themes and decoded image pixels. The original [desktop contract](https://github.com/Infiltrator-Projects/Files/blob/d0bf36c5c6987786c2b6ec398f1a109f9a311bed/README.md) supports installed clock and calendar providers. The rewrite uses a disclosed fallback. Common typography, provider binding, full localisation, input methods, assistive roles, platform scaling and real screen-reader use remain open. |
| 30–31, 33. Performance, reliability and diagnostics | The workflow measures representative engine operations. Further evidence is needed for cold launch, sustained desktop responsiveness, real device faults, power loss, visual quality and accessibility. The operation journal does not cover every diagnostic or recovery request. |
| 34–35. Product boundaries and sequencing | Delegated responsibilities remain external. Research proposals retain their original classification. |

The rewrite improves local independence and gives repeatable evidence for the tested operations. It also introduces a substantial maintenance burden in display protocol, codec and storage code. The unresolved desktop regressions, incomplete core requirements and physical qualification gaps are sufficient reasons to keep main.
