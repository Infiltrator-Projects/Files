# Files qualification and replacement decision

## Keep main

The rewrite implements the fifteen items below. Retain the release while broader compatibility is being established. The [branch workflow](https://github.com/Infiltrator-Projects/Files/actions?query=branch%3Arewrite%2Fcpp20) builds [main 0.1.85](https://github.com/Infiltrator-Projects/Files/tree/d0bf36c5c6987786c2b6ec398f1a109f9a311bed) alongside the current candidate. Test tools and the original libraries are isolated from the product build. No package is published by this workflow.

The [filesystem boundary review](docs/FILESYSTEM-BOUNDARY.md) records the formatter and mount findings, the differences from main and the independent test provider.

## Functional comparison with main

| Area | Implementation and reproducible evidence |
| --- | --- |
| 1. Format Volume | [Device tests](tests/format.sh) exercise the [Common v2 host](src/format.cpp) on two disposable 2 GB loop partitions and a 4 MB fixture that checks every byte. They test an exclusive UDisks2 descriptor, stale identities, invalid choices, mounted targets, cancellation and confirmed formats. With both first-party FAT32 and EXT2 installed, the test selects EXT2 on both a blank partition and one previously formatted as FAT32. [Automatic detection on reused media](#format-volume-on-reused-media) is required with the corrected provider. |
| 2. Bookmarks | Up to 128 entries with labels, identity checks, scrolling, reordering and a context menu. [Display tests](tests/display.sh) save a bookmark from a secondary window and check the primary workspace after that window closes. |
| 3. Folder views | Up to 128 per-folder modes. When full, a new mode applies to the current pane without evicting earlier preferences. [Migration](src/legacy.cpp) reads the main bookmark, view and appearance files independently of session availability. |
| 4. Archive member size | The 1 GB per-file boundary is exercised on real data and the metadata check rejects an entry one byte over it. |
| 5. Total expansion | [Capacity tests](tests/archive_capacity.py) extract the full 8 GB in eight files with both engines and check every byte. [The boundary cases](tests/extended_archives.py) also check rejection above the total. The 50,000-entry limit is unchanged. |
| 6. Archive readers | Native 7z and Zstandard processing complements the existing readers. [Forty-five additional comparisons](tests/extended_archives.py) include solid and non-solid archives, Unicode, compressed headers, XZ inside ZIP, PPMd in ZIP and 7z under memory pressure, BCJ2 with raw and compressed side streams, single and concatenated LZ4 frames around TAR, 7z with DEFLATE, delta and architecture-specific filters and concatenated Zstandard frames. Arbitrary optional libarchive filters and encrypted 7z remain outside this set. |
| 7. Clipboard | [X11](tests/display.sh) and [Wayland](tests/driver.cpp) test 256 KB transfers. The Wayland transport handles backpressure and early closure. |
| 8. Remote sessions | [Import tests](tests/driver.cpp) exercise mixed local and remote tab histories and reject embedded credentials. SMB, SFTP and secure WebDAV locations can be restored offline. Reconnection is explicit. |
| 9. Window geometry | The workspace records size and maximisation. Model tests check import and persistence. X11 tests reopen the actual application to verify the restored dimensions. |
| 10. Native Wayland | [Weston](tests/wayland.sh) checks xdg-shell and shared buffers without an X display. Keyboard tests cover group, level and Unicode handling. A paired Wayland protocol test exercises text-input-v3 focus, surrounding text, preedit, serial tracking, selection replacement, deletion and password exclusion. Full compositor, input-method and assistive technology coverage remains unverified. |
| 11. Image previews | [Preview tests](tests/previews.py) cover progressive JPEG, GIF, indexed BMP, interlaced and 16-bit PNG, TIFF strips, TGA, Netpbm, ICO, CUR, ANI, XBM, XPM, classic and PNG-backed ICNS, PNG or JPEG in QTIF and static SVG or SVGZ geometry. The static SVG reader handles lines, Bézier curves, elliptical arcs, local shape reuse, colour rules, linear gradients, clipping and rectangular masks. Text, scripts, external resources, radial gradients and general CSS remain outside the renderer. Local images accept up to 32 MB. The comparison runner installs the optional SVG loader for main only after the standalone build. It checks sampled colours on ten required SVG fixtures and eight classic ICNS fixtures. It records any additional variants declined by the original loader. The set of built-in codecs is finite. Optional desktop plug-ins are not loaded. |
| 12. Tag interchange | [Interactive tests](tests/driver.cpp) check TSV import and export through paths and clipboard controls. A typed confirmation precedes catalogue replacement. |
| 13. Open With | [XDG fixtures](tests/workspace.sh) include uncached entries, nested desktop IDs, custom MIME suffix rules, aliases, cycles, inherited handlers, exact-match priority, removals, defaults and rejected launches. [The GIO comparison](tests/associations.py) checks the order, IDs and display names of the handlers for three file types using the original desktop API. Full desktop-specific resolution, including arbitrary GIO handlers, is unverified. |
| 14. Tab transfer | The X11 test moves a live tab back by pointer and navigates its saved history. The [Wayland test](tests/wayland-drag.sh) uses a nested Sway compositor with Xwayland disabled. It checks that dragging over the other window leaves both windows open until release. Creating folders before and after Back checks the transferred tab and history. Simulated offers separately check leaving a window without dropping. |
| 15. New window | Ctrl+N creates a window at the current location. Ctrl+Alt+N creates an empty file. The [interaction suite](tests/driver.cpp) checks the routing. |

## Format Volume on reused media

[Filesystem-EXT2 issue 7](https://github.com/Infiltrator-Projects/Filesystem-EXT2/issues/7) recorded a conflict between boot area preservation and automatic detection. The earlier 1.0.35 provider preserved the first 1,024 bytes even when they identified the previous filesystem. [EXT2 1.0.36](https://github.com/Infiltrator-Projects/Filesystem-EXT2/commit/a65b4e9e94b6ce26b28156442c3bf3d13610f78f) handles this in its own formatter. The workflow pins that release for integration testing. Files receives no new filesystem-specific instructions.

The [original test](https://github.com/Infiltrator-Projects/Files/actions/runs/52800961553/job/163438035302) exposed the problem. The [later passing run](https://github.com/Infiltrator-Projects/Files/actions/runs/52801616381/job/163440260062) included a Files workaround that edited the first sector. It cannot establish independent provider compatibility. The workaround has been removed.

The [regression test](tests/format.sh) feeds the same initial 1,024 bytes to the selected module through a separate [in-memory Common v2 test host](tests/provider_reference.cpp). It compares that reference output with the entire first 1,024 bytes after desktop formatting. The control must stay unchanged and the reused image must match the provider’s correction. Unfiltered Linux detection must return the new type and label on both targets. The test also checks filesystem consistency and a read-only Linux mount. The independent sentinel provider checks every byte of a separate partition.

## Scope of the original specification

The [original 0.1.61 catalogue](https://github.com/Infiltrator-Projects/Files/blob/f59143a805d9bec504fface42821a03691b62798/docs/FEATURES.md) defines 514 labelled requirements. The [line-by-line review](tests/requirements.tsv) preserves the original numbers and wording. [The catalogue check](tests/catalogue.py) pins the text from section 1 onwards, checks order, labels, completeness and classification, and validates the 54 reference build records. Section 35 defines sequencing. It adds no further feature rows.

| Original class | Local | Limited | Open | Platform | Total |
| --- | ---: | ---: | ---: | ---: | ---: |
| Foundation | 21 | 3 | 1 | 0 | 25 |
| Core | 340 | 1 | 0 | 0 | 341 |
| Advanced | 25 | 21 | 27 | 8 | 81 |
| Files review | 386 | 25 | 28 | 8 | 447 |

**Local** means the implementation covers a local case or enforces a stated boundary. **Limited** records partial support or incomplete qualification. **Open** means a function is missing. **Platform** identifies work that also requires an operating system contract, service, device or live test environment. These are engineering judgements. The counts do not measure tests passed or certified features.

The [Core review](CORE.md) identifies 27 formerly absent functions and a partly overlapping group of 142 follow-up requirements. Of these 142, 126 previously limited entries and 15 previous platform entries have local evidence. The remaining mixed filesystem matrix has a deferred component. The [follow-up ledger](tests/core-review.tsv) describes the scope of every test. Virtual USB devices, a guest MTP endpoint, automated Orca output and a desktop broker fixture provide reproducible checks. Physical hardware, a live remote account and a human screen-reader trial remain unverified.

The remaining 67 rows comprise 30 deferred InfiltratorFS items, 21 responsibilities explicitly delegated to other products or services and 16 research proposals. All 30 InfiltratorFS entries are excluded from this decision. The mixed matrix records live disk and network results, with its deferred portion left open. Files hosts the Format Volume workflow through Common v2. The selected provider owns filesystem layout. Partitioning, repair, full backup and other delegated functions stay with their owners.

## What the comparison proves

[The comparison script](tests/compare.sh) builds a [test adapter](tests/main_adapter.cpp) against the unchanged original core. It runs the adapter and the rewrite executable in separate temporary homes, using equivalent inputs, assertions and expected refusals. The suite covers **92 shared cases**. The 34 operations, 13 [original archive comparisons](tests/archives.py) and 45 [additional archive cases](tests/extended_archives.py) are counted separately. The 257 MB and 8 GB data checks are additional. The additional archive checks compare whole destination trees including the top-level directory, empty directories and member bytes. Files preserves the original folder names for extraction into another directory. When extracting beside the source, Files strips additional recognised suffixes such as `.tar.lz4` so the folder can coexist with the input archive. This case separately checks the original bytes after extraction. The adapter only exposes original engine calls to the harness. It never enters the trial package.

The shared checks cover directory and file creation, UTF-8 names, rename and collision handling, links, permission changes and refusal cases, sparse allocation, name and content search, tree transfers, descendant rejection, keep/skip/replace decisions, move, archive creation and extraction, permanent deletion, binary extended attributes and ZIP traversal. The first archive group checks five TAR cases and eight ZIP combinations, including forced 64-bit records on small files. The capacity group uses actual full-size files. The script checks actual extracted bytes and filesystem state. The original tree also passed **25 of 25 original CTest tests** against its own build. Neither result establishes graphical equivalence.

## Twelve-trial comparison

[Run 52833472343](https://github.com/Infiltrator-Projects/Files/actions/runs/52833472343/job/163548806021) compared [the candidate at that revision](https://github.com/Infiltrator-Projects/Files/tree/63ccc3b9130f6551702539ef7b005a169d3f358c) with main 0.1.85. Both passed 86 shared cases and full 8 GB extraction. All 25 original tests passed on main. The provider test in this run still used EXT2 1.0.35. [Run 52835736841](https://github.com/Infiltrator-Projects/Files/actions/runs/52835736841) passed with 1.0.36 before the expanded folder-name checks. Times include process startup. Each paired trial used the same files for both programs. The desktop figures use the separate X11 startup test.

| Measurement | Main | Rewrite | Faster rewrite trials |
| --- | ---: | ---: | ---: |
| Exact name | 13.72 ms | 8.13 ms | 12 of 12 |
| Content | 29.23 ms | 16.97 ms | 12 of 12 |
| Verified 16 MB copy | 17.78 ms | 13.73 ms | 12 of 12 |
| Verified 64 MB copy | 56.66 ms | 36.94 ms | 12 of 12 |
| Copy 48 files in four folders | 19.42 ms | 17.86 ms | 9 of 12 |
| Desktop first map | 86.98 ms | 12.95 ms | |
| Proportional memory after one second | 93.12 MB | 34.42 MB | |

## Historical timing baseline

The table records [run 52750129186](https://github.com/Infiltrator-Projects/Files/actions/runs/52750129186) for [the earlier rewrite](https://github.com/Infiltrator-Projects/Files/tree/22c3dd9c0292745cfc0c371c9b608ecf9fdb1fdb). For the current executable and performance measurements use the comparison job at the branch head.

Before the writeback change, [run 52749546458](https://github.com/Infiltrator-Projects/Files/actions/runs/52749546458) measured 70.79 ms on main and 79.10 ms on the rewrite for a 16 MB copy. The next revision started writeback after the first verified MB and separated block sampling from that work. The table shows the next same-run comparison. Absolute times from different runners are not directly comparable.

| Same-run medians and executable sizes | Main | Rewrite | Rewrite relative to main |
| --- | ---: | ---: | ---: |
| Exact name, 2,001 files | 13.58 ms (13.45 ms CPU) | 9.07 ms (8.83 ms CPU) | 33.2% lower |
| Content, 2,001 files | 30.28 ms (30.16 ms CPU) | 18.70 ms (18.47 ms CPU) | 38.2% lower |
| Verified 16 MB copy | 75.94 ms (14.95 ms CPU) | 67.05 ms (12.94 ms CPU) | 11.7% lower |
| Verified 64 MB copy | 305.25 ms (45.26 ms CPU) | 267.01 ms (37.20 ms CPU) | 12.5% lower |
| Copy 48 files in four folders | 30.51 ms (10.32 ms CPU) | 28.67 ms (7.67 ms CPU) | 6.0% lower |
| Desktop first map | 90.91 ms | 12.23 ms | 86.5% lower |
| Process memory after one second | 93.74 MB | 32.54 MB | 65.3% lower |
| Executable size | 1,977,960 bytes | 1,311,656 bytes | 33.7% lower |
| Direct ELF shared libraries | 10 | 0 | |

[The benchmark](tests/benchmark.py) warms each operation, alternates execution order and takes twelve measured trials per engine. The historical benchmark used six. The current job also reports paired changes and the number of trials won. Startup is included and the harness verifies results outside the timed interval. Main uses the test adapter for engine timings. Both program sizes refer to the actual application executables. [The desktop test](tests/startup.py) starts the two real applications on the same disposable X11 display with the same 128 documents. It measures the first top-level window mapping and the proportional set size of the foreground process one second later. The first map precedes full directory readiness. GTK uses Cairo rendering. The test excludes desktop services and is a warm-launch comparison.

Storage timings vary across hosted runners. In [run 52747503316](https://github.com/Infiltrator-Projects/Files/actions/runs/52747503316), the 64 MB copy took 234.46 ms on main and 236.60 ms on the rewrite. In [run 52748553952](https://github.com/Infiltrator-Projects/Files/actions/runs/52748553952), the same operation took 275.42 ms and 262.92 ms respectively. That second run measured 63.22 ms and 64.28 ms for the 16 MB copy. Both runs used less process CPU on the rewrite for all five operations. Overlapping kernel writeback applies only to verified data and preserves the final file and directory syncs. A single faster median cannot establish a general throughput guarantee.

## Standalone build and storage evidence

The [54 reference builds](tests/providers.tsv) cover 23 clocks and 31 calendars. Files uses the strict zero-import approach. The pinned [first-party Common sources](https://github.com/Infiltrator-Projects/Libraries/tree/40229eeab44333eb49039826aca43e6e70e5259b) compile into the program. The [ELF audit](tools/audit.sh) rejects a program interpreter, shared libraries, undefined symbols, startup arrays and writable executable segments. The [package test](tools/package.sh) checks both dependency fields and repeats the audit and acceptance tests on the unpacked binary. The [installation test](tests/time-packages.py) also exercised all 54 first-party time resources inside an isolated root without system shared libraries. The [format comparison](tests/temporal.py) checks 93 independent results. Portable and CPU-specific profile-guided builds passed. Address and undefined behaviour checks use a separate hosted executable.

Graphical mode uses native Wayland or a local X11-compatible display. Optional device, network, accessibility and notification features require the relevant host services. Files communicates directly with them without loading service libraries. Headless commands and text mode work without a display server. The test harness provisions display tools, filesystem utilities and dependencies for the original build separately. No such tools are invoked to implement copying, searching, archiving or decoding in Files.

| Test environment | Observed behaviour |
| --- | --- |
| ext4, XFS and Btrfs | Strict copies matched the original bytes. XFS and Btrfs showed shared extents on same-volume copies. |
| FAT32, exFAT and NTFS3 | Whole-second strict copies matched. All three refused the fractional timestamp without leaving an incomplete destination. Explicit data-only export produced matching bytes on private mounts. |
| UDisks2 on a disposable ext4 loop device | Verified an unprivileged denial, separately authorised mount, busy refusal, continued mount, clean unmount and a second unprivileged refusal. |
| USB and portable devices | A [Linux guest](tests/usb-init.sh) exercised actual drive eject and power off through UDisks2 on virtual USB media. The [test controller](tests/usb.py) detached virtual media during transfer. An MTP endpoint supplied a verified file and then disappeared during a second import. The failed transfer left no published file. |
| Desktop integration | [Orca](tests/reader.py) spoke the selection and a lock-wait status on a virtual audio sink. A [private provider and portal](tests/desktop.py) exercised cancellation, explicit sign-in and revocation with a real session keyring. The test checks for leaked credentials in Files state. |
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
| 1–4, 26. Open, navigate and retain context. GJ-01 to GJ-03 | [Window tests](tests/display.sh) move a live tab to another window and back, then verify its history by creating a folder. [Model checks](tests/driver.cpp) cover panes, selection, session state, inline edits, gallery and preview preferences. Directory scans, previews and location probes run outside the input loop. Grouping by kind or size is supported. Natural ordering includes locale-specific weights for a subset of languages. The [workspace tests](tests/driver.cpp) verify 128 tabs, 128 history visits, 1,024 selection names and custom desktop, document and download folders. Migration handles supported remote and local sessions, window dimensions and maximisation. Xdnd between independent Files processes requires confirmation and negotiates copy only. Tests cover Escape and Shift on a bare X server. |
| 5–9, 13. Create, transfer, resolve conflicts and recover. GJ-05 to GJ-08 | [Operation checks](tests/acceptance.sh) exercise staged transfer, rename previews, templates, sparse and hard-linked data, conflict choices, merging, Trash and journal inspection. Windows sharing state coordinate work with ordered device locks. Retry can resume at the failed item. The queue stays with the initiating window. Resume, full recovery and multi-step undo remain incomplete. |
| 10–12, 21–22. Retrieve and inspect. GJ-03 and GJ-04 | Bounded recursive searches, saved queries, tags, privacy exclusions, comparisons, hashes and cancellable tree totals are available. The [incremental index](src/index.cpp) reuses and refreshes directory records across user-selected roots. Selected folders, document text, path, type and collection filters are supported. Durable collections, comprehensive media metadata and automatic reference repair are incomplete. |
| 14–16. Removable and remote storage. GJ-09 and GJ-10 | Files reads kernel media attributes and labels, maps mounted locations and requests UDisks2 or desktop-managed network operations. The [desktop tests](tests/desktop.py) cover individual requests, authentication errors, disconnection and denial. The live mounted-provider tests use only isolated fixtures. The USB and MTP cases use virtual devices. A physical controller and phone, a live account and real policy-agent expiry still require verification. |
| 17–18, 20. Archives, opening and clipboard | [Interoperability checks](tests/interoperability.py) exercise ZIP, TAR and gzip, refusal of unsafe members, text mode and cross-volume moves. [Core tests](tests/core.py) cover ZIP additions, selected member copies and traditional encrypted ZIP input. The [operation contract](tests/contract.py) checks USTAR output with a separate reader. X11 clipboard data is checked in both directions. The chooser preserves the existing default after a failed launch. The XDG tests include desktop-specific defaults, removed associations and a custom data path. Cross-application interoperability, optional desktop handlers, AES ZIP and the full set of libarchive filters remain incomplete. |
| 19, 23, 29. Trust and authority | Files changes ownership using numeric IDs and kernel permission checks. Privileged device actions use one OS request per target. A versioned preview capability selects a built-in decoder. [Preview checks](tests/previews.py) cover isolated raster images, Motion JPEG AVI, embedded document previews and first-page PDF thumbnails. Live policy-agent grant expiry remains unverified. |
| 24. InfiltratorFS | Deferred in full. Ordinary mounted filesystem behaviour continues through Linux. |
| 25, 27–28, 32. Integration, keyboard and appearance. GJ-11 and GJ-12 | X11 tests exercise actual keyboard input, clipboard, themes and decoded image pixels. The original [desktop contract](https://github.com/Infiltrator-Projects/Files/blob/d0bf36c5c6987786c2b6ec398f1a109f9a311bed/README.md) supports installed clock and calendar providers. The rewrite loads protected first-party time resources and uses built-in formatting if the selected package is unavailable. Common font lookup, desktop text scaling, German properties and conflict prompts, high contrast, pointer target dimensions and [AT-SPI traversal, selected children, text, caret and selection queries](tests/access.py) are tested. Native Wayland runs under a private compositor. Complete translations, additional input methods, original font files and human screen-reader qualification remain outstanding. |
| 30–31, 33. Performance, reliability and diagnostics | The workflow measures representative engine operations and tests rate-limited completion alerts on an isolated desktop bus. Storage tests exercise measured read-ahead, byte and item counts, and a distinct flushing stage. Further evidence is needed for cold launch, sustained desktop responsiveness, physical faults, visual quality and accessibility. The operation journal does not cover every diagnostic or recovery request. |
| 34–35. Product boundaries and sequencing | Delegated responsibilities remain external. Research proposals retain their original classification. |

The original [reader](https://github.com/Infiltrator-Projects/Files/blob/d0bf36c5c6987786c2b6ec398f1a109f9a311bed/src/core/archive_engine.cpp) enables all available libarchive formats and filters. The [replacement](src/zip.cpp) uses built-in readers. Matching the original named archive families and the tested limits does not establish equivalence to every optional reader. Storage medians also vary between runners. Keep production decisions separate from a single benchmark result.
