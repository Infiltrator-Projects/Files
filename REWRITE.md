# Files rewrite review

## Baseline

The reviewed [0.1.85 tree](https://github.com/Infiltrator-Projects/Files/tree/d0bf36c5c6987786c2b6ec398f1a109f9a311bed) already used C++20. Its README, design, Common integration, product quality and feature catalogue set out a general-purpose file manager. The filesystem owns identity and storage policy. Files owns navigation, presentation and the user's decisions about a mutation. The catalogue covers future work as well as shipped behaviour.

This branch began with an empty implementation tree. Its parent preserves the full project history. The original design documents, changelog and base version remain for comparison. The file manager, interface, operation engine, ZIP handling, build and tests were written afresh. Common is the pinned first-party submodule.

## Findings and design decisions

| Evidence in the baseline | Decision in this implementation |
| --- | --- |
| `CMakeLists.txt` required GTK 4, GIO, GdkPixbuf and libarchive. The Debian control definition also required certificates, fontconfig, a downloader and util-linux. | One freestanding executable has a small Linux syscall boundary, local X11 transport, terminal renderer and built-in ZIP, TAR and gzip processing. There is no installer download step. |
| `src/ui/file_manager_window.cpp` tied a primary selection on the directory model to a multiple selection on the presentation model. `sync_primary_from_multi` and `sync_multi_from_primary` had to translate between them. | A pane has one catalogue. Sort changes an index array. A file action carries the raw name, device, inode, mode, length and modification time. |
| The same window coordinated navigation, tab restoration, selection and presentation. | Each tab has two independent histories. A workspace checkpoint contains display state. A separate locked log describes file operations. Restoring a window never authorises an operation. |
| `src/core/search_engine.cpp` mixed traversal, content inspection and duplicate hashing. Queries and metadata could require substantial work before returning. | Each scan parses the query once and runs outside the event loop. It bounds traversal and rechecks the open file after reading. Duplicate lookup groups equal sizes before reading and confirms equality byte for byte. Incomplete results are signalled. |
| The transfer and recovery contracts give users explicit conflict decisions and require evidence when something changes. | A batch has a preflight, then per-item admission and completion. Replacement decisions are tied to the destination identities and timestamps seen at the prompt. Copies stage into private directories, read back data and check ordinary modes, modification times and supported extended attributes. Cross-device moves check the published copy again before discarding the staged source. |

## Clock and calendar comparison

The review covered all 23 clock and 31 calendar repositories listed in the baseline temporal provider manifest. The [inspection ledger](tests/providers.tsv) identifies each revision, Common pin, local portable module size and undefined symbols. The builds used each repository's portable build rules, sharing the same Common object archive for clocks with the same pin. These sizes describe that build machine.

All 54 declared an empty dependency list. The resulting modules had no `DT_NEEDED` entries or loader initialisation and termination hooks. The clocks had no unresolved symbols. Thirty calendars allowed optional weak locale or environment imports. Files requires zero imports, even weak ones. The build checks the pinned Common revision, uses freestanding C++20, disables exceptions and RTTI, and links with `-nostdlib`. A separate audit rejects an ELF interpreter, unresolved symbols, dynamic linkage, startup arrays and writable executable segments. The package check verifies its dependency fields and repeats the executable tests on the unpacked payload.

## Execution and trust boundaries

The primary process owns its windows, history, selected items and user decisions. Each top-level window has its own display connection, event stream, operation queue and workers. The first frame is sent before loading the saved workspace. Moving a tab transfers browsing state only. A running operation keeps its original owner. Some location and metadata checks still run synchronously.

Enumeration, recursive search, copies, inspections and thumbnail generation use worker processes. An image worker opens and checks its source, reads bounded input and rechecks identity. It closes descriptors and enters a restricted syscall environment before decoding. The parent accepts bounded raster dimensions after a successful worker exit. The executable has no runtime loader for third-party code.

Desktop application choices come from an inspected subset of XDG association and desktop entry files. Files passes separate arguments to the selected executable. Opening a terminal changes directory using a held descriptor in the child. Neither action uses a shell to interpret a filename. Ordinary browsing needs neither an associated application nor a terminal emulator.

[The Core review](CORE.md) maps the 27 functions missing at the previous checkpoint to implementations and test cases. Desktop integrations send individual messages over system and session sockets. The OS handles device authorisation and remote credentials. Files never stores a network password or policy grant. A versioned thumbnail declaration selects a built-in decoder and cannot request filesystem operations.

## Current limits

- Linux amd64. Graphical mode uses the local X11 core protocol, scaled TrueType outlines and server font fallback. The AT-SPI bridge publishes roles, state and focus. The accessible terminal writes plain updates. Full shaping, manual screen-reader qualification and native Wayland support are outstanding. The desktop clipboard exchanges bounded file lists and text. Drag and drop is internal.
- Up to eight windows per session, 16 tabs per window, two panes per tab and 32 history visits per pane. The last workspace can be restored. Independent windows from other processes, previous releases and interrupted file operations are outside that restoration contract.
- A directory scan admits up to 100,000 entries and 16 MiB of names. Recursive results stop at 500 hits, with a traversal depth limit of 64. Content search reads UTF-8 text up to 1 MiB. Duplicate discovery admits up to 4,096 candidates, 8 MiB per file, and a 1 GiB read budget. A hard-link pair alone does not establish duplication.
- Search and Recent share up to 64 local exclusions. Indexed searches refresh up to 32 non-overlapping roots and recheck access before using cached names. A malformed policy blocks discovery. Labels and saved searches refer to paths. A rename outside Files can invalidate a reference.
- The thumbnail cache has 64 slots. Previews support bounded non-interlaced 8-bit PNG, uncompressed 24/32-bit BMP and single-scan baseline greyscale or YCbCr JPEG. Source limits are 16 MiB and 16 million pixels. Progressive JPEG, orientation metadata, video, document and audio previews remain outside the tested subset.
- ZIP creation stores entries. ZIP extraction supports stored and DEFLATE members and checks CRCs. The reader also handles ordinary USTAR and single-member gzip TAR. Limits include 50,000 entries, 256 MiB per file, 1 GiB total and 256 MiB for the decompressed gzip stream. Files can append to a verified unencrypted ZIP, copy an individual member and read traditional encrypted ZIP entries with an interactive password. AES ZIP, ZIP64, encrypted additions, extended TAR records, links and special nodes are unsupported. A listing can abbreviate long member lists and still show totals.
- Common supplies design metrics, palette, font roles, message selection, path and I/O primitives, temporal policy, arithmetic, timing and validation. The system zone must pass ownership and permission checks. Files uses a Gregorian fallback when the selected temporal provider cannot be used. Full clock and calendar provider binding, qualification with the original typefaces and complete translation coverage are outstanding. German strings fall back to English when needed.
- The transfer engine can queue eight additional requests per window. Each batch accepts up to 512 items. Windows sharing a state directory acquire device locks in a common order. Journal changes take a separate lock. Strict copies check supported metadata and refuse loss where possible. Sparse preservation and clone support depend on the mounted filesystem. Hard-link tracking within a copied tree is bounded. Item completion records survive ordinary failures. Whole-batch rollback and recovery from arbitrary power cuts are unqualified.
- Mounted shares can appear through Linux mount information. Removable-media discovery reads kernel attributes and device labels. Device operations request UDisks2 authorisation per action. Remote folders use existing mounts or a desktop provider. Physical media removal, interactive network sign-in, credential retention policy and unmounted phone access still need qualification.

The [qualification report](QUALIFICATION.md) separates observed results, implementation gaps, deferred work and ownership boundaries.
