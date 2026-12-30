# Files Core requirements and verification

The original catalogue defines **341 Core requirements**. The [first review](https://github.com/Infiltrator-Projects/Files/blob/194f59ac8b4437c70166717bc5040706ea6e590a/tests/requirements.tsv) identified 27 missing functions. The table below tracks those same 27 by their 0.1.61 line numbers. The current review finds 23 demonstrated locally, one with limited coverage and three requiring platform qualification.

## Follow-up on the 127 partial and 15 platform requirements

The [starting ledger](https://github.com/Infiltrator-Projects/Files/blob/0f656a2e6f59a87b00b5a8f03c53e41ca0dbc727/tests/requirements.tsv) and the [follow-up evidence](tests/core-review.tsv) identify exactly which entries were reassessed. The follow-up gives every row its previous status, current assessment, source or test paths, and the scope of the evidence. It overlaps the table of 27 below. Adding the two sets would double count requirements.

| Previous assessment | Demonstrated locally | Limited | Platform | Total |
| --- | ---: | ---: | ---: | ---: |
| Limited | 121 | 6 | 0 | 127 |
| Platform | 10 | 0 | 5 | 15 |
| Total | 131 | 6 | 5 | 142 |

The 199 previously local rows retain their assessment. **330 of the 341 Core rows now have local evidence.** A local assessment applies to the documented implementation and its limits. It does not certify every interaction on every machine. In particular, a million-entry directory is tested with an explicitly truncated view and a PDF requires a supported embedded thumbnail.

### Outstanding qualification and implementation

| Lines | What remains |
| --- | --- |
| 466, 753 | Physical eject, power-off and unplug during reads and writes. Loop volumes and loss of a virtual backing device cover the application responses. |
| 490, 708, 710 | Live desktop sign-in, credential service storage and retrieval, and interactive policy grant expiry. The broker tests cover method arguments, denial, busy response and audit records. |
| 501, 504 | A real MTP phone browsing and import session, including disconnect during import. Mounted phone recognition and the common transfer path have separate evidence. |
| 646, 774 | Complete installed clock and calendar provider presentation. The current reader honours the Common V3 policy for supported modes and declares its fallback. |
| 679 | End-to-end human testing with a screen reader. Automated AT-SPI and line-oriented tests cover the interfaces. |
| 746 | The ordinary disk and network matrix passed. The InfiltratorFS portion is deferred by request. |

The [full catalogue](tests/requirements.tsv) preserves the original wording. [Qualification](QUALIFICATION.md) covers the comparison with main. The [workflow](.github/workflows/verify.yml) runs the independent build, workspace, archive, desktop and storage checks.

## Evidence by requirement

| Original line | Review | Behaviour and evidence |
| --- | --- | --- |
| 169 | Local | [Name comparison](src/language.cpp) applies natural numeric ordering and language-specific letter weights to the displayed names. [Tests](tests/core.py) check Swedish letters, digits and unmodified names under a German locale. Paths, journal identifiers and protocol values retain byte identity. |
| 333 | Local | [Scheduling](src/schedule.cpp) locks each participating filesystem in device-number order. A [separate process](tests/core.py) holds a real lock, verifies same-volume waiting and allows a different volume to proceed. The journal serialises record changes separately. |
| 358 | Local | [Search](src/catalogue.cpp) returns full paths from all configured roots and reuses file, content, tag, owner and size predicates. [Workspace tests](tests/driver.cpp) search and reveal a hit in its parent. |
| 464 | Local | [Mount](src/desktop.cpp) asks the system disk service for the block identity, then requests a mount. The [isolated broker](tests/desktop.py) returns a mount path containing a space. A [real UDisks2 test](tests/udisks.sh) verifies refusal under the runner's unprivileged account and mount under explicit authority on a disposable ext4 image. Physical removable media and the user's desktop policy remain untested. |
| 465 | Local | The fixture checks empty options. With a real UDisks2 mount, the harness holds the working directory open, verifies refusal and confirms the volume remains mounted. After release, Files unmounts the same image and the harness checks the mount table. |
| 466 | Platform | A separate drive object receives eject and power-off requests. Both are exercised through the isolated broker. Physical removal and controller behaviour remain untested. |
| 467 | Local | DeviceBusy produces guidance to finish transfers, close files and leave the drive. The service fixture checks the refusal and empty options. The loop device test reproduces the busy error on a real mount. Files never retries with force. |
| 491 | Local | [Error handling](src/bus.cpp) separates explicit authentication, connectivity, access denial and cancellation responses. The service fixture sends explicit authentication and connection errors as well as 14 encoded provider errors, including permission and proxy failures. Some providers return only a generic failure, which Files leaves unclassified. |
| 515 | Local | [Archive operations](src/zip.cpp) support a confirmed drop into a ZIP, keyboard additions and individual member copies. [Tests](tests/core.py) verify existing data, compression, permissions, comments, duplicate rejection and individual copies. [Workspace tests](tests/driver.cpp) exercise the drag and keyboard actions. |
| 516 | Local | [Password entry](src/secret.cpp) uses a private, locked, non-dumpable buffer. [An independent encrypted ZIP](tests/core.py) tests hidden input, failure, success, restoration of terminal echo and absence of either input in saved state. Support is limited to reading traditional ZIP encryption. |
| 545 | Local | [Ownership changes](src/storage.cpp) require an explicit UID and GID and use the caller's kernel permissions on a held object. [Checks](tests/core.py) reject invalid IDs, links and unauthorised ownership, and change and restore the group when the account belongs to another group. |
| 598 | Local | [Provider declarations](src/providers.cpp) offer a read-only decoder mapping. The [negative tests](tests/core.py) reject an attempted delete capability, executable codecs, duplicate names and suffix conflicts. |
| 599 | Local | The parser admits version 1 and the preview capability. Its on-disk header has a separate version. Unsupported declarations fail before registration. |
| 600 | Local | The provider fixture disables and re-enables a working thumbnail, removes its registration and damages the registry. Directory listing remains usable. |
| 640 | Local | [Common i18n](src/language.cpp) selects the message catalogue and resolves UI keys. [Tests](tests/core.py) check German labels and fallback for an unavailable language. A saved query named Home retains its identity, query and literal filename through three locale selections. |
| 643 | Local | [Home and XDG resolution](src/system.hpp) and [joining](src/base.hpp) call the pinned Common primitives. Files separately validates each leaf and resolves state home. The workspace, isolated homes and refusal tests exercise these paths. |
| 644 | Local | Common handles exact I/O, atomic private index publication and durable removal. [Record files](src/labels.cpp) retain descriptor-relative stale-write checks. [Interrupted operations](tests/interruption.py) and cache corruption tests cover recovery and refusal. |
| 654 | Local | [Rendering](src/typeface.cpp) selects regular, bold and brand font files from Common, with installed fallbacks. CI checks the canonical file lookup using substitute fonts and verifies glyph coverage. The actual proprietary faces were unavailable. |
| 678 | Local | [Accessible nodes](src/access.cpp) include named controls, dialog fields, selection, disabled state, focus and status. [Tests](tests/access.py) query the real AT-SPI registry from a separate process and inspect row focus and keyboard navigation. |
| 679 | Limited | The line-oriented terminal emits plain focus and status updates. The [AT-SPI bridge](src/access_bus.cpp) publishes focus, directory rows and operation changes. Automated terminal and desktop clients exercise these interfaces, including an independent libatspi client. A held volume lock makes a real creation wait. The terminal test checks for a waiting announcement before releasing the lock, then verifies focus on the new folder. End-to-end use with a particular screen reader or Braille display remains unverified. |
| 680 | Local | The renderer reads GDK and Qt scale settings and Xft DPI at startup. Tests check 96, 144 and 192 DPI, then navigate a real X11 session at 150% text scale. |
| 696 | Local | German UI strings use Common, with English fallback. [Terminal tests](tests/access.py) check translated focus, item position, help and folder creation. The property view translates field names separately from user data. [The catalogue check](tests/catalogue.py) verifies 376 direct keys and action labels. The German property and collision checks preserve the original path and error number. Untranslated diagnostics fall back to English. |
| 708 | Platform | [Network requests](src/network.cpp) supply only location data and a non-interactive mount source. The desktop provider controls its session and keyring. The [fixture](tests/desktop.py) checks the exact fields, mapped location and credential-bearing URI rejection. Live sign-in and keyring policy remain unverified. |
| 710 | Platform | Files passes one method and one target to the OS broker in a short-lived worker. It never requests a privileged browser or stores a grant. The fixture checks the individual calls. The live disk test observes the OS denying an unprivileged request. It runs a separate, explicitly authorised command against its own disposable image without changing the machine's policy. Interactive desktop approval and the policy agent's retention period remain unverified. |
| 711 | Local | [Provider validation](src/providers.cpp) checks the version, capability, bounded identifiers, decoder, suffix, duplicates and capacity. The ABI is declarative. No arbitrary object code enters Files. |
| 732 | Local | [Index refresh](src/index.cpp) reuses directory names when identity and timestamps agree and rechecks current metadata and access. [Tests](tests/core.py) cover zero scans on refresh, a single changed directory, exclusions, cache damage, rebuild and removal. A second fixture fills all 32 roots, refuses a 33rd, checks Unicode content and replaces one root. |
| 776 | Local | [Notification policy](src/desktop.cpp) suppresses short jobs, inspection, cancellation, conflicts and intermediate queued successes. [Boundary tests](tests/driver.cpp) and a [private notification service](tests/desktop.py) verify timing and the absence of paths in alerts. |

## Operating the new functions

### Indexed search

Alt+F searches up to 32 marked folders. The command-line equivalent is `--find-in QUERY ROOT...`. Alt+U adds or removes the current folder. Alt+X searches all selected locations. Escape cancels the prompt without changing directories. Enter on a hit reveals it in the original folder. Explicit roots cannot overlap. The scanner skips hidden names, symlink traversal, other devices, private exclusions and its own state directory.

Use `--index-add PATH`, `--index-remove PATH`, `--index-refresh`, `--index-clear`, `--index-rebuild` and `--indexed QUERY` for the same operations from a terminal. Clearing the index preserves the chosen roots. A search refreshes the index on demand. Directory identity, size limits and current permissions matter even on a cache hit. Index storage is private to the user in `index-roots-v1` and `index-names-v1`. The limits are 32 roots, 16 MiB of index data, 100,000 entries, 64 levels and 500 ordinary results. The cache contains names and directory stamps. File contents are read only when an explicit query requests them.

### File and device operations

Alt+Y edits a Linux access ACL. Alt+Shift+Y edits a directory default ACL. Inspect existing entries with `--properties PATH`. The command forms are `--file acl PATH RULES` and `--file default-acl PATH RULES`. An example rule set is `u::rw-,u:1001:r--,g::---,m::r--,o::---`. Numeric IDs identify named users and groups. The mask limits their effective permissions. Enter `none` as the default ACL to remove inheritance. The editor rejects invalid ordering and symlinks and reads back the resulting ACL.

Alt+O applies an explicit numeric UID and GID pair. The equivalent is `--file ownership PATH UID:GID`. A privileged change requires authority already provided by the OS. Special mode bits, symlinks and non-file objects are refused.

Alt+J opens the device list. M, U, E and P select mount, unmount, eject and power off. Complete the device path in the prompt and verify it before pressing Enter. The command-line forms are `--mount DEVICE`, `--unmount DEVICE`, `--eject DEVICE` and `--power-off DEVICE`. Each uses the UDisks2 system interface. Files checks for competing transfers on the device before requesting the action. It never forces a disconnect. Per-request outcomes are recorded in the private state directory in `device-requests.log`.

Ctrl+L and `--connect URI` handle supported SMB, SFTP and secure WebDAV locations. Already mounted locations can be resolved locally. Otherwise Files requests a desktop-managed mount and checks the returned location beneath the user's runtime mount directory. A missing provider can fall back to the desktop URI portal. A successful portal handoff confirms acceptance of the request. It cannot certify the eventual connection. Embedded credentials are rejected. The account's desktop environment owns authentication and credential storage.

Long file jobs can send a desktop completion or failure alert after ten seconds. Alerts are separated by at least thirty seconds per window. A missing notification service has no effect on the operation result.

### Archives

Ctrl+Z creates a ZIP. Ctrl+Shift+Z creates a USTAR archive, also available via `--file tar SOURCE DIRECTORY`. Drop one file or folder on an existing ZIP and confirm, or select it and press Alt+Z. Alt+A copies a named member of the selected archive into the other pane when split, otherwise into the current folder. The command-line forms are `--file archive-add SOURCE ARCHIVE.zip` and `--file archive-copy ARCHIVE MEMBER DIRECTORY`.

Existing ZIP entries are verified and retained, including their compression and archive comment. Additions use the stored format. A conflicting name, changed archive, hard-linked archive, failed CRC, unsupported entry or cancelled job prevents normal publication. An interrupted replacement can require journal inspection. Single-member copy also handles supported TAR and gzip TAR input. Encrypted additions, AES ZIP, ZIP64 and archive links remain unsupported. The password prompt appears for supported encrypted input and accepts no password option or environment variable.

### Providers, language and accessibility

`--providers` lists thumbnail registrations. For an extension whose bytes are PNG, use a declaration such as `--provider-add 1:preview:custom:myimage:png`. Version 1 accepts only declarative aliases for built-in preview decoders. The decoder IDs are `png`, `jpeg`, `bmp`, `mjpeg`, `odf`, `ooxml` and `pdf`. The child reads a bounded input and drops filesystem and network access before processing its bytes. Use `--provider-disable ID`, `--provider-enable ID` or `--provider-remove ID`. Built-ins may be disabled. F5 reloads the registry in an open window.

The message locale follows LC_ALL, LC_MESSAGES and LANG in order. Filename weights follow LC_ALL, LC_COLLATE and LANG. Supported Latin letter weights include Swedish, Danish, Norwegian and Spanish tailoring. Other locales use the deterministic numeric comparator. This implementation covers a subset of Unicode collation.

The graphical renderer keeps the visual order of glyphs separate from the byte sequence used by file operations and the logical characters exposed to assistive technology. Each filename has a left-to-right field boundary. The renderer handles embedded Hebrew and Arabic text, digits, paired punctuation and contextual forms for basic Arabic letters. It escapes direction controls. Terminal rendering remains the terminal's responsibility.

The [optional direction check](tests/direction.py) compared all 45,800 explicit left-to-right cases without embedded direction controls in Unicode 15.1 BidiCharacterTest.txt. Every permutation matched. The corpus is an independent test input and is absent from the build and installation. This test does not establish full Unicode shaping or coverage of all scripts. The [regular tests](tests/driver.cpp) exercise glyph order, Arabic joining and caret position without that corpus.

The window checks standard user and system font locations for Common's three named files. It uses a bounded outline renderer with a system monospace fallback and retains server text when no usable outline is installed. Desktop scaling is read at startup from GDK_SCALE and GDK_DPI_SCALE, then QT_SCALE_FACTOR or Xft.dpi. Outline scaling ranges from 75% to 300%.

`--accessible PATH` uses the ordinary keyboard commands with line-oriented focus and operation messages. `--accessibility-tree PATH` prints the current names, roles and states for inspection. On graphical desktops with AT-SPI, the bridge exposes up to 220 rows around the cursor per pane and moves that window with focus. Password fields expose their role and label only.

## Dependency boundary

The portable and native binaries use the in-tree build and pinned first-party Common. The ELF and package checks reject new imports or mandatory package dependencies. Optional desktop operations use Linux system interfaces and D-Bus messages directly. Their host services must be present for those operations. Test clients, test image tools, the original application's libraries and the isolated desktop used by CI do not ship with Files.
