# Files qualification and replacement decision

## Keep main

The C++20 rewrite passes the shared operation checks and produces a standalone executable. Replacing the current release would still remove working desktop and time presentation features. Ordinary file manager requirements remain incomplete independently of any work on InfiltratorFS.

This review compares [main 0.1.85](https://github.com/Infiltrator-Projects/Files/tree/d0bf36c5c6987786c2b6ec398f1a109f9a311bed) with [the benchmarked implementation](https://github.com/Infiltrator-Projects/Files/tree/aaf17fc5d9752feeb407c7ba11da5a03d27ae6e2). [Run 52734910525](https://github.com/Infiltrator-Projects/Files/actions/runs/52734910525) passed comparison, acceptance and filesystem checks. The [branch checks](https://github.com/Infiltrator-Projects/Files/actions?query=branch%3Arewrite%2Fcpp20) repeat these jobs on each commit. The figures below identify the measured revision explicitly. This is a branch trial. No production release or package publication is part of this decision.

## Scope of the original specification

The [original 0.1.61 catalogue](https://github.com/Infiltrator-Projects/Files/blob/f59143a805d9bec504fface42821a03691b62798/docs/FEATURES.md) defines 514 labelled requirements. The [line-by-line review](tests/requirements.tsv) preserves the original numbers and wording. [The catalogue check](tests/catalogue.py) pins the text from section 1 onwards, checks order, labels, completeness and classification, and validates the 54 reference build records. Section 35 defines sequencing. It adds no further feature rows.

| Original class | Local | Limited | Open | Platform | Total |
| --- | ---: | ---: | ---: | ---: | ---: |
| Foundation | 17 | 7 | 1 | 0 | 25 |
| Core | 330 | 6 | 0 | 5 | 341 |
| Advanced | 25 | 21 | 27 | 8 | 81 |
| Files review | 372 | 34 | 28 | 13 | 447 |

**Local** means the implementation covers a local case or enforces a stated boundary. **Limited** records partial support or incomplete qualification. **Open** means a function is missing. **Platform** identifies work that also requires an operating system contract, service, device or live test environment. These are engineering judgements. The counts do not measure tests passed or certified features.

The [Core review](CORE.md) identifies 27 formerly absent functions and separately covers the later 142 follow-up requirements. Of those 142, 121 previously limited entries and ten previous platform entries now have local evidence. The [follow-up ledger](tests/core-review.tsv) lists the exact scope and limits of each assessment. Six Core requirements remain partial and five require platform testing. The branch is still incomplete.

The remaining 67 rows comprise 30 deferred InfiltratorFS items, 21 responsibilities explicitly delegated to other products or services and 16 research proposals. All 30 InfiltratorFS entries are excluded from this decision. The mixed matrix records live disk and network results, with its deferred portion left open. Formatting, partitioning, repair, full backup and other delegated functions stay with their owners.

## What the comparison proves

[The comparison script](tests/compare.sh) builds a [test adapter](tests/main_adapter.cpp) against the unchanged original core. It runs the adapter and the rewrite executable in separate temporary homes, using equivalent inputs, assertions and expected refusals. Each passed all **34 shared cases**. The adapter only exposes original engine calls to the harness. It never enters the trial package.

The shared checks cover directory and file creation, UTF-8 names, rename and collision handling, links, permission changes and refusal cases, sparse allocation, name and content search, tree transfers, descendant rejection, keep/skip/replace decisions, move, archive creation and extraction, permanent deletion, binary extended attributes and ZIP traversal. The script checks resulting data and filesystem state. The original tree also passed **25 of 25 original CTest tests** against its own build. Neither result establishes graphical equivalence.

| Measurement on the same hosted runner | Main | Rewrite |
| --- | ---: | ---: |
| Executable bytes | 1,977,960 | 1,138,576 |
| Direct ELF shared libraries | 10 | 0 |
| Exact name search over 2,001 files | 10.45 ms | 9.26 ms |
| Content search over 2,001 files | 21.53 ms | 19.50 ms |
| Copy 16 MiB and wait for completion | 14.99 ms | 16.71 ms |

The [benchmark](tests/benchmark.py) warms each case, alternates execution order and reports the median of six measured trials. It includes process startup and verifies the results outside the timing interval. File sizes refer to the application executables alone. For main, search and copy measurements include the original test adapter. On this runner the rewrite completed both searches sooner and took longer to copy the file. The [preceding run](https://github.com/Infiltrator-Projects/Files/actions/runs/52734274580) also passed all shared cases. That run measured slower content search for the rewrite and faster exact search. The benchmarked executable was 42.4% smaller than main. That measurement predates the mixed-direction display changes. Subsequent runs report their own executable sizes. There is no consistent overall performance win.

## Standalone build and storage evidence

The [54 reference builds](tests/providers.tsv) cover 23 clocks and 31 calendars. Files uses the strict zero-import approach. The pinned [first-party Common sources](https://github.com/Infiltrator-Projects/Libraries/tree/40229eeab44333eb49039826aca43e6e70e5259b) compile into the program. The [ELF audit](tools/audit.sh) rejects a program interpreter, shared libraries, undefined symbols, startup arrays and writable executable segments. The [package test](tools/package.sh) checks both dependency fields and repeats the audit and acceptance tests on the unpacked binary. Portable and CPU-specific profile-guided builds passed. Address and undefined behaviour checks use a separate hosted executable.

The graphical backend needs a local X11-compatible display. Optional device, network, accessibility and notification features require the relevant host services. Files communicates directly with them without loading service libraries. Headless commands and text mode do not require it. The test harness provisions display tools, filesystem utilities and dependencies for the original build separately. No such tools are invoked to implement copying, searching, archiving or decoding in Files.

| Test environment | Observed behaviour |
| --- | --- |
| ext4, XFS and Btrfs | Strict copies matched the original bytes. XFS and Btrfs showed shared extents on same-volume copies. |
| FAT32, exFAT and NTFS3 | Whole-second strict copies matched. All three refused the fractional timestamp without leaving an incomplete destination. Explicit data-only export produced matching bytes on private mounts. |
| UDisks2 on a disposable ext4 loop device | Verified an unprivileged denial, explicitly authorised mount, busy refusal, continued mount and clean unmount. No physical eject was attempted. |
| Full and read-only destinations | Refused publication. |
| Distinct writable volumes | Copied, checked and moved a tree with a symbolic link in both directions. |
| Copy and move interruption | Tested source and destination substitution, process termination, partial deletion, failure to remove a published stage and simultaneous rollback and cleanup failure. Compared both retained files to their journal paths. |
| Mount changes and backing-store loss | [Live mount changes](tests/hotplug.py) appear in one window. [Backing device tests](tests/media_faults.py) lose storage during a read and a staged cross-device move. No partial destination appeared. The original 768 move inputs survived. |
| Crash recovery on ext4 | Two backing images were taken without syncing or unmounting the guest filesystem. Replay during transfer showed a pending entry with its recovery location and no published tree. Replay after success found all 768 files intact and no pending entry. Both retained the saved provider preference. |
| Mounted SFTP, SMB and WebDAV | [Isolated services](tests/providers.sh) supplied search results and byte-checked copies. [WebDAV](tests/webdav.py) disconnected during enumeration and copy. The failed destination remained absent, retry succeeded, and a stalled request allowed location entry and window close. |
| POSIX metadata | [Contract checks](tests/contract.py) compare binary attributes, default and access ACLs, inheritance, ownership, permissions, nanosecond times and cancellation or refusal paths. |
| Large inputs | Checked a sparse 5 GiB file and a directory of one million entries under a 256 MiB virtual memory limit. The view explicitly stops at 100,000 entries. Refresh preserved 100,000 selections. |

An earlier test with an empty executable search path caught a first-use conflict. The [fix and regression tests](https://github.com/Infiltrator-Projects/Files/commit/5b6ad1fe99bd96c08de83a5943e851847b162848) are included in this branch. When the journal directory was first created beside a requested new folder, its parent changed timestamp. The creation check now binds the directory identity, type, permissions and owner and refuses an existing name. The other operations retain their source version checks. The regression suite covers first use, a substituted destination parent and changed parent permissions.

The matrix sets both an even whole-second timestamp and a specific fractional timestamp on the same input for FAT32, exFAT and NTFS3. A strict copy depends on the source metadata and mount options. On success it independently compares bytes, user, group, mode and modification time. A refused strict copy must leave the destination empty.

The [filesystem checks](tests/filesystems.sh) use disposable images in a private mount namespace with the application running unprivileged. The separate [UDisks2 test](tests/udisks.sh) uses a temporary image in an ephemeral hosted VM. After verifying that the ordinary account could not mount it, the harness explicitly authorised individual mount and unmount commands. This demonstrates the OS interface and leaves the interactive desktop policy unverified. The [interruption tests](tests/interruption.py) simulate process and pathname failures. They cannot establish durability after a physical power cut.

## User journeys and remaining gaps

| Catalogue sections and product journeys | Working evidence and limits |
| --- | --- |
| 1–4, 26. Open, navigate and retain context. GJ-01 to GJ-03 | [Window tests](tests/display.sh) move a live tab to another window and back, then verify its history by creating a folder. [Model checks](tests/driver.cpp) cover panes, selection, session state, inline edits, gallery and preview preferences. Directory scans, previews and location probes run outside the input loop. Grouping by kind or size is supported. Natural ordering includes locale-specific weights for a subset of languages. Cross-application drag and drop and previous-session migration remain incomplete. |
| 5–9, 13. Create, transfer, resolve conflicts and recover. GJ-05 to GJ-08 | [Operation checks](tests/acceptance.sh) exercise staged transfer, rename previews, templates, sparse and hard-linked data, conflict choices, merging, Trash and journal inspection. Windows sharing state coordinate work with ordered device locks. Retry can resume at the failed item. The queue stays with the initiating window. Resume, full recovery and multi-step undo remain incomplete. |
| 10–12, 21–22. Retrieve and inspect. GJ-03 and GJ-04 | Bounded recursive searches, saved queries, tags, privacy exclusions, comparisons, hashes and cancellable tree totals are available. The [incremental index](src/index.cpp) reuses and refreshes directory records across user-selected roots. Selected folders, document text, path, type and collection filters are supported. Durable collections, comprehensive media metadata and automatic reference repair are incomplete. |
| 14–16. Removable and remote storage. GJ-09 and GJ-10 | Files reads kernel media attributes and labels, maps mounted locations and requests UDisks2 or desktop-managed network operations. The [desktop tests](tests/desktop.py) cover individual requests, authentication errors, disconnection and denial. The live mounted-provider tests use only isolated fixtures. Physical removal, live remote sign-in, phone import and unplug recovery remain unqualified. |
| 17–18, 20. Archives, opening and clipboard | [Interoperability checks](tests/interoperability.py) exercise ZIP, TAR and gzip, refusal of unsafe members, text mode and cross-volume moves. [Core tests](tests/core.py) cover ZIP additions, selected member copies and traditional encrypted ZIP input. The [operation contract](tests/contract.py) checks USTAR output with a separate reader. X11 clipboard data is checked in both directions. The chooser preserves the existing default after a failed launch. AES ZIP, full desktop associations, large clipboard transfers and application-to-application drops remain incomplete. |
| 19, 23, 29. Trust and authority | Files changes ownership using numeric IDs and kernel permission checks. Privileged device actions use one OS request per target. A versioned preview capability selects a built-in decoder. [Preview checks](tests/previews.py) cover isolated raster images, Motion JPEG AVI, embedded document previews and first-page PDF thumbnails. Live policy-agent grant expiry remains unverified. |
| 24. InfiltratorFS | Deferred in full. Ordinary mounted filesystem behaviour continues through Linux. |
| 25, 27–28, 32. Integration, keyboard and appearance. GJ-11 and GJ-12 | X11 tests exercise actual keyboard input, clipboard, themes and decoded image pixels. The original [desktop contract](https://github.com/Infiltrator-Projects/Files/blob/d0bf36c5c6987786c2b6ec398f1a109f9a311bed/README.md) supports installed clock and calendar providers. The rewrite uses a disclosed fallback. Common font lookup, desktop text scaling, German properties and conflict prompts, high contrast, pointer target dimensions and [AT-SPI traversal](tests/access.py) are tested. Full temporal provider binding, full translation, input methods and manual screen-reader qualification remain outstanding. |
| 30–31, 33. Performance, reliability and diagnostics | The workflow measures representative engine operations and tests rate-limited completion alerts on an isolated desktop bus. Storage tests exercise measured read-ahead, byte and item counts, and a distinct flushing stage. Further evidence is needed for cold launch, sustained desktop responsiveness, physical faults, visual quality and accessibility. The operation journal does not cover every diagnostic or recovery request. |
| 34–35. Product boundaries and sequencing | Delegated responsibilities remain external. Research proposals retain their original classification. |

The rewrite improves local independence and gives repeatable evidence for the tested operations. It also introduces a substantial maintenance burden in display protocol, codec and storage code. The unresolved desktop regressions, incomplete core requirements and physical qualification gaps are sufficient reasons to keep main.
