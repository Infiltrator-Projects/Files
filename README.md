# Files

**InfiltratorOS product family:** [InfiltratorOS](https://github.com/Infiltrator-Projects/InfiltratorOS) · [System Monitor](https://github.com/Infiltrator-Projects/System-Monitor) · [Calculator](https://github.com/Infiltrator-Projects/Calculator) · [Files](https://github.com/Infiltrator-Projects/Files). Independently installable components, one [product-family and UI contract](https://github.com/Infiltrator-Projects/InfiltratorOS/blob/main/docs/PRODUCT-FAMILY.md).

Files is a clean-sheet file-management project for InfiltratorOS.

**Current source version:** authoritative in [`VERSION`](VERSION)\
**Shared foundation:** exact Libraries gitlink, linked through the full Common target on InfiltratorOS/POSIX\
**Desktop implementation:** C++20 + GTK 4/GIO\
**Status:** early implementation; deterministic browsing and mutation foundation with multi-selection transfers/removal, session restoration, interruption inspection and verified metadata preservation

The project does not exist to reproduce Nemo, Dolphin, Explorer, Finder or another existing file manager. Mature products, standards and current research are evidence. The project chooses the strongest justified mechanisms and owns its own interaction, operation and recovery semantics.

The implementation has now started, but the architecture remains deliberately capable of changing while the early model and interaction contracts are being proven. The first tranches establish a real browser and the mutation boundary before semantic indexing, broad parity features or filesystem-specific policy are allowed to accumulate.

## Design position

Files is intended to complement InfiltratorFS while remaining a general-purpose file manager on other filesystems.

The key boundary is:

```text
filesystem exposes capability
        ↓
File Manager discovers and presents capability
        ↓
ordinary fallback remains available elsewhere
```

InfiltratorFS remains authoritative for its persistent format, transactions, allocation, integrity, history and storage policy. File Manager must not parse private InfiltratorFS structures or make ordinary operation depend on InfiltratorFS.

Where stable qualified interfaces exist, InfiltratorFS can enable stronger experiences such as persistent object identity, retained file history, reflink-aware copies, integrity information and richer recovery.

## Product principles

- first-principles engineering rather than competitor imitation;
- navigation, exact search and semantic/contextual retrieval as peer workflows;
- real files and the real filesystem namespace remain authoritative;
- semantic indexes are local, derived and rebuildable;
- deterministic file mutation with explicit failure and verification semantics;
- recovery/reversibility designed with the success path, not after it;
- capability discovery instead of filesystem-name assumptions;
- asynchronous first-paint-oriented UI behaviour;
- progressive disclosure: simple surface, deep capability;
- platform/toolkit details kept below a toolkit-neutral file/object model;
- Common is the canonical first-party substrate for strong product-neutral mechanics rather than a token dependency; and
- Mercedes-Benz-level technical excellence, reliability, effortless interaction and disciplined visual reduction as the execution quality bar.

## Complete intended product surface

The full feature catalogue is maintained in [`docs/FEATURES.md`](docs/FEATURES.md). It covers both mature file-manager parity and the capabilities that make Files an Infiltrator product: deterministic recoverable operations, exact/content/semantic retrieval, contextual activity, first-class InfiltratorFS identity/history/reflinks/integrity, remote/device/archive handling, security, accessibility, performance and qualification.

The catalogue is intentionally broader than the current release. It is the product contract used to plan implementation and to prevent local UI changes from silently becoming architecture.

Common's role is documented separately in [`docs/COMMON-INTEGRATION.md`](docs/COMMON-INTEGRATION.md). That ledger identifies which mechanics Files should inherit from Common, which semantics remain Files-owned, and which capabilities remain InfiltratorFS-owned.

Product-level acceptance is defined in [`docs/PRODUCT-QUALITY.md`](docs/PRODUCT-QUALITY.md). It establishes the golden user journeys, engineering/interaction/aesthetic evidence, proportional-complexity rule and release-quality gate used to decide whether a tranche actually makes Files better for a person.

## Current implementation

Files 0.1.86 retries Move to Trash without a password dialog when a local folder such as `/` blocks removal of a readable regular file. Files first uses the desktop Trash. If that returns permission denied, Files reserves a record in the user's own Trash, asks the installed `/System/Commands/files-trash-move` to rename the held file without replacement, and checks the result. The same operation handles each item in a selection.

On Mint, package configuration makes the helper executable by root and the existing `sudo` group and sets the Linux `CAP_DAC_OVERRIDE` file capability on that helper only. Programs running with this group can also invoke the helper. It accepts open descriptors for one regular file, its directory, a private Trash directory and its metadata record. It has no shell, permanent delete or arbitrary destination operation. No process stays running. This requires a filesystem that honours file capabilities, a source directory without group or other write access, and space in the same filesystem's home Trash. Existing restore permissions, other volumes, directories and links retain their desktop behaviour.

Files 0.1.75 integrates ten original catalogue requirement slices (some deliberately bounded or partial): Templates-based creation, optional post-create inline naming, native symbolic/hard links, sparse file creation, recent-file history, origin metadata inspection, archive header previews, and secure mode-000 permission recovery. The implementation was integrated via PR #22 with 22/22 hosted tests and native installer qualification. Full catalogue parity and physical Mint acceptance remain separate requirements; see [the scoped ten-feature audit](docs/FEATURE-AUDIT-NEXT-TEN-2026-10-27.md).

Files 0.1.72 fixes native package restoration after resetting InfiltratorOS's
`/Programs` and `/System` directories. The OS reset may remove package
files without unregistering the installed Files version in Debian. The native
installer now explicitly reinstalls its freshly built `+native1` package so
the real executable and build metadata return even if APT would otherwise
report "already the newest version". A hosted regression simulates the exact
stale-dpkg/empty-directory case. Nemo remains the default file manager.

Files 0.1.68 corrects native installer version ordering on Linux Mint: the same source release's generic APT package and locally trained two-pass PGO package have distinct Debian versions (`VERSION` and `VERSION+native1`). The hosted gate exercises the generic-to-native upgrade rather than treating a local compilation as proof of installation.



Files 0.1.67 reconciles the **24 implementation commits after the immutable v0.1.66 release** and records the actual source-backed scope in [the 0.1.67 feature audit](docs/FEATURE-AUDIT-0.1.67.md). Recent work includes regular-file bookmarks, visible broken-reference states, type/size/date/pattern selection, confirmed broken-link labels, bounded remote thumbnail controls, single-click and navigation preferences, crash-safe browsing checkpoints, tag TSV import and Recent privacy exclusions. Those features are bounded and do not complete the original catalogue. The new version must pass exact-head Verify **and** GitHub/APT publication before being called distributed.

Files 0.1.66 delivers four further distinct original catalogue capabilities: date-created column sorting when provided by GIO, visible link/hidden/special identity cues, and a Show/Hide filename extensions preference. Rendered filenames are never mutation authority; full names remain available as tooltips and underlying GFileInfo names drive file actions. The release's audit at `docs/FEATURE-AUDIT-0.1.66.md` reconciles 15 distinct bounded-complete original requirements across 0.1.65–0.1.66, with four other partially implemented originals still open.


Files 0.1.65 advances fifteen **separate original catalogue requirements**, not fifteen buttons. It introduces derived file tags and bulk tagging, tag search/export, persistent scoped saved searches and fail-closed private search exclusions, bounded duplicate lookup, UID and modified-range filtering, selected-folder search, external checksum verification, exact byte comparison, symlink health and provider metadata. Four original requirements remain **partial** rather than falsely declared complete; the per-line evidence and limitations are maintained in [the 0.1.65 audit](docs/FEATURE-AUDIT-0.1.65.md). No additional mutation engine, private filesystem parser or privileged service has been introduced.


Files 0.1.64 adds a bounded, read-only Quick Look surface for selected regular files. Space or the context action opens background-decoded images, UTF-8 text (up to 256 KiB), or a hex fallback for unsupported formats; Previous/Next navigate the current visible file order, with zoom, copy-text, copy-path and cancellation. Unknown-size files and files over 8 MiB are refused. No preview owns filesystem mutations, and desktop Day/Night visual acceptance remains outstanding.


Files 0.1.63 extends its read-only retrieval capability with a separate, cancellable Search in subfolders… surface. It searches through GIO with exact/partial/glob matching, case options, file/folder and size/date filters, text matching for recognized UTF-8 files <=1 MiB, and reveal-in-parent results. It bounds enumeration to 100,000 entries, 500 results and 64 levels, reports incomplete coverage explicitly and preserves Ctrl+F as an instantaneous current-folder filter.


The 0.1.62 bounded inspection tranche adds terminals for native current/selected folders; asynchronous SHA-256 calculation and two-file digest comparison; a copyable inspection report with supported GIO metadata, local image dimensions, extended-attribute names and POSIX access ACL presence; and cancellable recursive folder logical/allocated size and item counts with explicit bounds. These are read-only facilities, not metadata editing, an EXIF editor or byte-for-byte verification. All file mutations retain their existing durable owners.


The 0.1.60 selection tranche adds pattern-based selection (visible filename `*`/`?` matching), selecting matching file types, opening multiple selected folders in tabs and copying all selected native paths or URIs as text. Tab opening preflights available capacity, and textual clipboard export rejects a partial or oversized result rather than silently truncating it. These five additive interactions do not claim the still-planned split pane, recursive/content search, archive workflow or permission editor.


File modification timestamps use one shared temporal policy snapshot for both date and time. All 23 explicit clocks use Common's validated executable resource interface, including Roman temporal time, both Edo seasonal models, historical Nürnberg and location-aware Nürnberg. Clock resources own locale-sensitive wording, numerals and visible-tick scheduling. Normal host Gregorian dates work without modules. Thirty optional calendar providers use Common's executable resource ABI for enhanced UI-language presentation. Missing, invalid or incompatible resources remain visibly unavailable. Common 1.19.66 supplies discovery, validation, loading and policy integration; Files owns no duplicate calendar or clock-face implementation. The independently installed resource package survives consumer removal. Existing live policy monitoring refreshes visible labels; sorting continues to use raw filesystem timestamps.

The executable is `files`, presented to the user as **Files**.

It currently provides:

- Home, Desktop, Documents, Downloads, Computer and Trash entry points;
- live mounted local/removable places discovered through GIO, with shadowed implementation mounts excluded and each place opening at GIO's user-facing default location;
- mounted-place availability tracking that distinguishes the most-specific supplying mount for nested mounts, reports a neutral unavailable state when that source disappears and only auto-restores the current view when GIO provides matching root-and-UUID evidence;
- Back, Forward and Up navigation; refresh the current folder with F5 or Ctrl+R while preserving selected files and navigation history;
- breadcrumb navigation with `Ctrl+L` to switch into the editable path/URI field;
- multiple location tabs with independent Back/Forward history, selection restoration and view-mode choice; `Ctrl+T` creates a tab and `Ctrl+W` closes it;
- independent windows (`Ctrl+N`), opening a selected folder in a new window, duplicating tabs (`Ctrl+Shift+D`), reopening closed tabs (`Ctrl+Shift+T`), and reordering tabs within a window (`Ctrl+Shift+PageUp/PageDown`);
- dragging tabs between open windows or moving the active tab into a new window, preserving history, selection and view mode while refusing stale drags;
- normal-startup restoration of the last normally closed window's tabs, bounded histories, selection, view modes and window geometry; saved browsing state never resumes file operations;
- asynchronous opening of command-line paths/URIs, revealing file arguments in their parent folder, and resolving typed relative paths against the current folder;
- parent navigation that reselects the folder the user just left, plus `Alt+Left/Right/Up/Home` and `Ctrl+1/2/3` navigation/view shortcuts;
- remembered global view mode plus durable per-folder Detail/Visual/Compact choices (up to 128 folders), and persisted Show Hidden Files (`Ctrl+H`), Folders First and sidebar visibility (`Ctrl+B`) settings;
- resizable/reorderable detail columns, predictable name sorting, natural numeric filenames, and GTK rubber-band selection;
- read-only Properties values for allocated space, POSIX mode and numeric owner/group IDs where the provider exposes them;
- Copy Path as Text (`Ctrl+Shift+C`) and Copy URI as Text actions, with clipboard ownership checks to prevent stale Cut/Copy operations;
- a simplified title bar focused on location/navigation, icon-only view switching in the status strip, restrained tabs and sidebar, clear selection/empty-folder states;
- a Common-only visual treatment of Night/Day browse surfaces, cyan active-location and focus cues, denser row and sidebar spacing, legible secondary metadata and MB Corpo brand typography;
- an explicitly measured compact Details-row layout and fully palette-styled Day/Night view-mode buttons, with header and tab rail treated as one navigation surface;
- persistent user bookmarks pinned to the sidebar, with editable labels, drag ordering, new-tab/new-window opening and Move up/Move down/Remove controls; successful edits propagate to other open windows and do not rename targets;
- asynchronous, monitored directory enumeration through GTK/GIO;
- a virtualised GTK 4 list presentation rather than one widget per directory entry;
- shared-model **Detail/List**, **Visual/Icons** and **Compact** browse presentations with common selection and activation semantics;
- an analytical Detail/List presentation with aligned **Name**, **Type**, **Size** and **Date Modified** fields sourced from the same directory metadata model;
- a true Compact dense-scan composition using a small icon beside each filename so multiple readable columns can flow across the window;
- native file/folder icons, Common-formatted file sizes and item count/status;
- directory activation and launching files through the platform's registered default application;
- a toolkit-neutral `Location` model and navigation history beneath the GTK presentation;
- the canonical Infiltrator Day/Night/System design contract from pinned Common;
- consistent per-window Day/Night colour styling for the header, breadcrumb, sidebar, tabs, GTK ColumnView rows and status text, with a restrained Common-owned cyan accent;
- filesystem root (`/`) as the initial location, with Home, Music and Pictures available in Places when configured, including redirected folders.
- a persistent **Follow system / Day / Night** appearance control, with live GTK system-theme tracking when Follow system is selected;
- a real GTK multi-selection model for selecting more than one directory item while preserving the existing single-item action contract when exactly one item is selected;
- deterministic **New Folder**, available from the File menu or `Ctrl+Shift+N` for native locations.
- deterministic **Rename**, including inline filename editing in List, Icons and Compact views via `F2`, preserving the filename extension when initially selecting text and reusing the journalled rename engine;
- File, Edit, View, Go, Tools and Help above the tabs, with the same command rows and selection rules as right-click. Edit includes Cut, Copy and Paste.
- a read-only Properties surface for selected-item metadata;
- system clipboard file-reference Copy/Cut/Paste (`Ctrl+C`/`Ctrl+X`/`Ctrl+V`) using the same batch transfer engine and collision decisions;
- journalled drag-and-drop of local file selections onto native folders/sidebar destinations, with copy as the default and explicit Shift+drag to negotiate an in-process move through the same batch engine; external/ambiguous drops never request Files-owned source deletion;
- Thumbnails and Quick Look use the same Image v1 plugins as Image Viewer. Files discovers them in `/System/Resources/DataTypes/Images` when it first needs them. Four thumbnail workers drain the queue across view modes. Local thumbnail input is limited to 32 MiB, remote thumbnails and Quick Look to 8 MiB. Files keeps the file icon if no installed plugin can decode a picture.
- deterministic single-item **Copy to…** and **Move to…**, using a native folder picker for the destination;
- isolated multi-item **Copy selected to…** and **Move selected to…** actions rather than expanding the proven single-item controller into a second state machine;
- full-batch collision preflight before mutation when no batch conflict policy has yet been chosen, so a detected destination conflict does not allow earlier non-conflicting items to be silently transferred first;
- compatible batch-conflict choices for **Skip Conflicts**, **Keep Both** and **Replace Conflicts**, with one selected policy applied consistently to conflicts in that batch;
- per-item durable START/END journal records inside batch operations, so interrupted work remains attributable to individual source/destination mutations;
- shared byte/item progress and safe-boundary cancellation for single/multi-item Copy/Move, clipboard Paste and local drag/drop, including preparation and conflict replacement;
- explicit single-item destination-conflict choices for **Skip**, **Keep Both** and **Replace** rather than implicit overwrite behaviour;
- deterministic Keep Both naming such as `name (copy).ext`, `name (copy 2).ext` and subsequent unique names while preserving file extensions;
- destination names are claimed at the mutation boundary with no-replace semantics, so a competing writer is reported as a conflict rather than overwritten after preflight;
- browsing remains available on providers that cannot supply atomic no-replace; safe Rename, Move, private publication and replacement instead return a typed unsupported-capability result before changing the source or visible destination, while provider-specific atomic equivalents remain future work;
- failed or cancelled transfers remove only filesystem objects whose recorded identity still belongs to that operation, leaving competing-writer data intact;
- regular files, links and directory trees are assembled in descriptor-rooted private staging and only published after copy and metadata work succeeds; cancellation and setup failures leave no visible partial destination;
- cleanup, rollback and quarantine failures return structured exact retained-path evidence and include those paths in the calm user-facing result;
- replacement staging records the previous destination identity and first quarantines that exact object; an object swapped into the visible name is restored with no-replace semantics rather than stranded under an internal name;
- explicit **Replace** handling that stages the existing destination rather than deleting it first;
- replacement staging that verifies the replacement, restores the previous destination on a safe failure path and retains staged data rather than guessing after an uncertain move;
- same-filesystem moves through filesystem rename semantics, with copy-then-remove fallback for cross-volume moves;
- recursive directory transfer is assembled under descriptor-rooted protected staging and atomically published once complete, with symbolic links preserved as links;
- ordinary copy and cross-volume move transfer paths that preserve regular-file and directory permissions, modification timestamps, extended attributes and POSIX ACLs when the destination permits them;
- metadata preservation applied to directories after their children are written so directory modification times are not immediately destroyed by the copy itself;
- explicit verification failure when supported metadata cannot be preserved or the copy cannot be made durable, retaining the original source and reporting exact recovery paths;
- byte and item progress for single-item Copy/Move transfers, surfaced in the header without blocking the GTK main loop;
- explicit transfer cancellation, checked during chunked file copy and directory traversal, with partial copy destinations removed where cleanup is safe;
- copied files and metadata are flushed before publication, private directory entries are flushed before rename, and the public destination parent is flushed before cross-volume source removal;
- cross-volume moves verify the complete copied output set, atomically quarantine the unchanged source, compare regular-file contents as well as the source shape with the published copy and only then remove it; remaining source data is restored after a deletion failure when the original name is still free;
- cancellation remains effective during copy and traversal; a fully copied, metadata-preserved and identity-verified destination is the cross-volume move commit point and is reported as completed rather than as a late cancellation with duplicate data;
- deterministic **Move to Trash** for one or multiple selected native items, available from the Trash action and the `Delete` key; batch Trash and confirmed permanent deletion journal each item and permit cancellation between items;
- permanent deletion through identity-bound quarantine, retaining exact evidence on a failed or partial recursive removal;
- **Restore** from the Trash namespace to the original local path when the platform exposes the original location;
- explicit restore-collision handling with staged replacement rather than deleting the existing destination first;
- explicit **Delete Permanently…**, guarded by a confirmation dialog and available separately from recoverable Trash removal; `Shift+Delete` invokes the permanent path directly;
- a toolkit-neutral ordinary operation engine with explicit preflight, destination planning, execution, post-verification and typed result states;
- a dedicated transfer operation layer for conflict policy, progress accounting, cancellation and qualified metadata preservation rather than enlarging the ordinary operation engine;
- a separate batch-transfer engine that owns multi-source planning and policy while reusing the qualified single-item transfer/recovery layers;
- a separate recovery/destructive operation layer for replacement rollback, Trash, restoration and permanent deletion so destructive policy does not inflate the ordinary operation engine;
- an fsync-backed durable operation journal at the user's XDG state location, with a persisted START record before mutation and END record after the operation result; oversized logs (over 128 MiB) fail closed pending inspection/archival, rather than making an unbounded memory allocation;
- fail-closed journalling for New Folder, Rename, Copy, Move, Keep Both, Replace, Trash, Restore, Permanent Delete and each item in a batch: if the START record cannot be persisted, that mutation is not started;
- one shared complete-record validator for startup recovery and mutation admission, refusing new mutations on a malformed journal while preserving incomplete-tail repair;
- startup inspection of journal START records with no matching END from a previous Files session;
- conservative interrupted-operation closure as **verification failure**, never inferred success, while retaining the exact operation kind/source/destination for inspection;
- an explicit warning/inspection surface when interrupted operations are found, including notification if the recovery END itself cannot be persisted;
- journal completion failures surfaced as verification problems instead of silently inventing a durable completed state;
- distinct handling for invalid requests, destination conflicts, permission failures, read-only locations, unsupported safe-operation capabilities, cancellation, execution failures and verification failures;
- asynchronous execution of mutation work so filesystem operations do not block the GTK main loop;
- monitored refresh and automatic selection of newly created, renamed, copied or moved single items when their result appears in the current view;
- one window-owned directory-monitor lease shared by mutation controllers, with late completion isolated from disposed controls and active work holding the application until its durable result is consumed;
- successful lifetime admission required before worker dispatch, including clipboard conflict continuations after Copy or Cut;
- separate creation, single-item operation, batch operation, clipboard, drag/drop transport, destructive/recovery, journal-inspection and theme controllers; window-owned navigation, bookmark, rename-presentation and thumbnail bindings remain separate from the durable file mutation engines;
- the full `InfiltratrCommon::Common` build dependency on InfiltratorOS/POSIX, making Common's POSIX/state/I/O contracts available to the non-UI layers as they are introduced; and
- a hosted build/test gate on every main-branch update, including headless GTK window lifetime, interaction-surface and workspace/tab/bookmark/inline-rename checks, sorted selection, mount-row identity/focus and fresh-profile policy monitoring, mounted-place identity qualification, batch preflight/policy/progress/cancellation, interrupted-journal recovery and permission/timestamp preservation qualification.

Metadata preservation is deliberately bounded: regular-file and directory permissions, modification timestamps, enumerated native extended attributes and POSIX ACLs are qualified for ordinary copy/cross-volume transfers. Unsupported, unreadable, oversized or unpreservable attributes stop the transfer explicitly. Symbolic links with extended attributes are refused rather than followed or silently stripped. Ownership, sparse-file preservation and other symlink metadata remain future capability work. Multi-selection batch Copy/Move and native multi-item Trash/confirmed permanent Delete are present, with cancellation between selected items; non-native batch removal remains outside this tranche.

The remaining parity work includes full split view, richer bookmark metadata beyond labels and ordering, video and document thumbnails, recursive/content search, archives, permission editing and richer file/object/capability handling; mounted/removable discovery is already part of the browsing foundation rather than a reason to add ad-hoc controls.

Semantic/context indexing and InfiltratorFS-specific capability providers are also deliberately absent from this early executable. Ordinary file-manager correctness comes first.

## Build

On a Debian-family development system with GTK 4 development files installed. Install `xvfb`, `xauth` and `dbus-x11` to run the headless GTK regression test as CI does:

```bash
git clone --recurse-submodules https://github.com/Infiltrator-Projects/Files.git
cd Files
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/files
```

The build rejects a missing or incompatible Common dependency and verifies its exact Git commit against the recorded gitlink. CMake declares the minimum API version; the gitlink owns the selected revision.

## Design documents

- [Validation](docs/VALIDATION.md) — current test, packaging and release contracts.
- [Philosophy](docs/PHILOSOPHY.md) — canonical engineering standard.


- [`docs/FEATURES.md`](docs/FEATURES.md) — complete intended feature catalogue and release sequencing.
- [`docs/PRODUCT-QUALITY.md`](docs/PRODUCT-QUALITY.md) — golden user journeys and the acceptance discipline for proving that a tranche improves the product.
- [`docs/COMMON-INTEGRATION.md`](docs/COMMON-INTEGRATION.md) — Common ownership and integration ledger.
- [`docs/DESIGN.md`](docs/DESIGN.md) — product philosophy, InfiltratorFS relationship, quality bar and non-goals.
- [`docs/RESEARCH-2026.md`](docs/RESEARCH-2026.md) — research review covering file retrieval, semantic systems, context, workflow, recoverability and interface design.
- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — capability-based architecture, deterministic operation boundary and qualification model.

## Research conclusion

The evidence reviewed so far does **not** support replacing folders with an AI interface.

It supports a stronger hybrid:

```text
navigation ─┐
exact search ├─→ authoritative file/object model → deterministic operations
semantic    ─┘                         ↓
                                  OS/filesystem
```

Context, semantic retrieval, activity views and related-item discovery can improve re-finding, but they remain derived overlays. The filesystem stays the source of truth.

## Implementation sequence

The implementation proceeds by proving boundaries rather than accumulating visible features:

1. read-only navigation shell and toolkit-neutral location model, with Common used for every applicable product-neutral contract;
2. deterministic mutation/operation engine with explicit failure and verification state;
3. richer file/object/capability model and volume/remote-location handling;
4. mature parity features such as tabs, split view, bookmarks, properties, permissions, thumbnails/previews, archives and batch rename;
5. exact/content search and rebuildable indexing;
6. qualified InfiltratorFS capability provider for persistent identity, native history, reflinks, integrity and stronger recovery;
7. contextual/semantic retrieval as a rebuildable non-authoritative layer; and
8. continued accessibility, performance, visual and interaction refinement against the Common/Infiltrator design contract.

Each tranche must remain useful and testable without making later architectural layers authoritative by accident.

Current browsing foundation discovers mounted/removable places through GIO, keeps them deterministically ordered, blocks nested-mount fall-through when a supplying mount disappears, and restores an unavailable current view automatically only when the returning mount's root and provider UUID prove the same source.

The normal host Gregorian calendar and standard system time remain usable without
optional modules. This application contains no custom calendar or clock fallback
implementations.

## Independent calendar and clock packages

Temporal implementation source, private helpers, model tests and translations live exclusively in the 54 independent `Calendar-*` and `Clock-*` repositories. This application suggests those optional packages and consumes the public Common ABI. Common contains no provider implementation copies or combined resource package build.
