# Files rewrite review

## Baseline

The reviewed [0.1.85 tree](https://github.com/Infiltrator-Projects/Files/tree/d0bf36c5c6987786c2b6ec398f1a109f9a311bed) already used C++20. Its README, design, Common integration, product quality and feature catalogue set out a general-purpose file manager. The filesystem owns identity and storage policy. Files owns navigation, presentation and the user's decisions about a mutation. The catalogue covers future work as well as shipped behaviour.

This branch began with an empty implementation tree. Its parent preserves the full project history. The original design documents, changelog and base version remain for comparison. The file manager, interface, operation engine, ZIP handling, build and tests were written afresh. Common is the pinned first-party submodule.

## Findings and design decisions

| Evidence in the baseline | Decision in this implementation |
| --- | --- |
| `CMakeLists.txt` required GTK 4, GIO, GdkPixbuf and libarchive. The Debian control definition also required certificates, fontconfig, a downloader and util-linux. | One freestanding executable has a small Linux syscall boundary, local X11 transport, terminal renderer and internal ZIP reader and writer. There is no installer download step. |
| `src/ui/file_manager_window.cpp` tied a primary selection on the directory model to a multiple selection on the presentation model. `sync_primary_from_multi` and `sync_multi_from_primary` had to translate between them. | A pane has one catalogue. Sort changes an index array. A file action carries the raw name, device, inode, mode, length and modification time. |
| The same window coordinated navigation, tab restoration, selection and presentation. | Each tab has two independent histories. A workspace checkpoint contains display state. A separate locked log describes file operations. Restoring a window never authorises an operation. |
| `src/core/search_engine.cpp` mixed traversal, content inspection and duplicate hashing. Queries and metadata could require substantial work before returning. | Each scan parses the query once and runs outside the event loop. It bounds traversal and rechecks the open file after reading. Duplicate lookup groups equal sizes before reading and confirms equality byte for byte. Incomplete results are signalled. |
| The transfer and recovery contracts give users explicit conflict decisions and require evidence when something changes. | A batch has a preflight, then per-item admission and completion. Replacement decisions are tied to the destination identities and timestamps seen at the prompt. Copies stage into private directories, read back data and check ordinary modes, modification times and supported extended attributes. Cross-device moves check the published copy again before discarding the staged source. |

## Clock and calendar comparison

The review covered all 23 clock and 31 calendar repositories listed in the baseline temporal provider manifest. The [inspection ledger](tests/providers.tsv) identifies each revision, Common pin, local portable module size and undefined symbols. The builds used each repository's portable build rules, sharing the same Common object archive for clocks with the same pin. These sizes describe that build machine.

All 54 declared an empty dependency list. The resulting modules had no `DT_NEEDED` entries or loader initialisation and termination hooks. The clocks had no unresolved symbols. Thirty calendars allowed optional weak locale or environment imports. Files requires zero imports, even weak ones. The build checks the pinned Common revision, uses freestanding C++20, disables exceptions and RTTI, and links with `-nostdlib`. A separate audit rejects an ELF interpreter, unresolved symbols, dynamic linkage, startup arrays and writable executable segments. The package check verifies its dependency fields and repeats the executable tests on the unpacked payload.

## Current limits

- Linux amd64 only. The graphical interface uses the local X11 core protocol and server fonts. Full Unicode shaping, native Wayland, assistive technology, desktop drag and drop, external clipboard exchange, thumbnails and launching associated applications remain open.
- The browser supports 16 tabs, two panes per tab and 32 history entries per pane during use. A scan visits up to 100,000 entries with 16 MiB for names. Recursive results stop at 500 hits and traversal at 64 levels. Content search considers UTF-8 text up to 1 MiB. A mutation batch holds up to 512 items.
- Search and Recent share up to 64 local privacy exclusions. A malformed policy blocks discovery. Duplicate search inspects up to 4,096 regular candidates, 8 MiB per file and a 1 GiB read budget, then reports up to 500 matches. A hard-link pair alone does not establish duplication. Duplicate search needs Linux `openat2` support.
- ZIP creation stores entries without compression. Reading supports stored and DEFLATE entries with CRC checks during extraction. Limits include 50,000 entries, 256 MiB per file and 1 GiB for archive and expanded data. Other archive formats, encrypted archives, ZIP64 and symlink members are outside this version.
- UTC dates, internal workspace persistence and local folders are available. Previous session migration, per-user temporal provider selection, templates, tags, saved searches, remote providers and device formatting need separate implementation or qualification.
- The journal records completed and interrupted items. There is no whole-batch transaction, automatic rollback or power-loss certification. Staging relies on filesystem rename and synchronisation support. Copies do not promise ownership, hard-link topology, sparse extent layout, privileged metadata or full InfiltratorFS semantics.
- The project still needs filesystem-specific and physical desktop acceptance against the product catalogue. This branch is a working trial. It does not establish release parity or a performance improvement over the original.
