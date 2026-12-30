# Files for InfiltratorOS

This branch is an experimental C++20 file manager for Linux amd64. It keeps the original project's history and product catalogue. The [qualification report](QUALIFICATION.md) records the comparison with the released line and the [implementation review](REWRITE.md) explains the design. The [Core guide](CORE.md) covers the original 27 missing functions and the [follow-up review](tests/core-review.tsv) records the evidence and remaining limits for 142 requirements.

The static Linux executable has no ELF interpreter, shared library imports, third-party libraries or Debian package dependencies. The build compiles the pinned first-party [Common sources](https://github.com/Infiltrator-Projects/Libraries/tree/40229eeab44333eb49039826aca43e6e70e5259b) into Files. The graphical window speaks Wayland and X11 directly. It also works under XWayland. Text mode and command-line operations work without a display server. Opening a document or terminal explicitly starts an installed application. Files performs file operations, previews and archive processing itself. Optional host services provide device authorisation, remote mounts, notifications and graphical accessibility through direct D-Bus requests. Those functions need their respective services.

Installed first-party clocks and calendars are optional. Files checks the Common system preference and the protected resource directories before using a selected package. It can format dates and times without any packages installed. Use `--timestamp SECONDS` to inspect the result for a Unix time.

## Build a trial

Use Git, GNU make, GCC and G++ with C++20 support, Linux UAPI headers, binutils, Bash and the standard build tools. Packaging uses dpkg-deb. The test suite uses additional tools, listed in the [verification workflow](.github/workflows/verify.yml).

```sh
git clone --branch rewrite/cpp20 --recurse-submodules https://github.com/Infiltrator-Projects/Files.git
cd Files
make -j3 check
build/portable/files "$HOME"
```

Run from the build directory to leave an installed copy alone. Both packages install to `/Programs/files` and sort below 0.1.85 in Debian version order. `make deb` builds, unpacks, audits and exercises the portable package. `make native-deb` profiles a separate test program and produces a CPU-specific build. `make sanitise` runs the hosted test program with address and undefined behaviour checks. The hosted runtime is absent from the shipped executable.

## Use Files

Open folders, files or local `file:///` URIs as arguments. Files reveals a file in its parent. With no arguments it restores its last saved workspace. On first use it can import local and supported remote tabs, histories, selection names, window size, maximisation, bookmarks, folder views and appearance settings from the previous version. An offline remote tab waits for Enter to reconnect. It leaves the previous configuration untouched. With no usable session it opens Computer. `--terminal` starts the keyboard interface. `--accessible PATH` emits plain focus and operation updates. `--accessibility-tree PATH` prints named controls and rows. `--snapshot PATH` prints a text rendering. `--help` lists the command-line operations.

These shortcuts refer to the graphical window. F12 lists actions. Terminal support varies with the keys your terminal sends.

| Task | Controls |
| --- | --- |
| Open a folder, reveal a hit or use a file association | Enter |
| Back, forward, parent, location, refresh | Alt+Left, Alt+Right, Backspace, Ctrl+L, F5 |
| New tab, close, reopen, duplicate | Ctrl+T, Ctrl+W, Ctrl+Shift+T, Ctrl+Shift+D |
| Switch or reorder tabs | Ctrl+Tab or Ctrl+PageUp or PageDown, add Shift to the page keys to reorder |
| New window here, selected folder in new window, move tab between windows | Ctrl+N or Alt+W, Ctrl+Shift+W, Alt+Shift+W |
| Split or join, move focus between panes and controls | F9, Tab and Shift+Tab |
| Details, icons, compact, gallery | Ctrl+1, Ctrl+2, Ctrl+3, Ctrl+9 |
| Sort by name, size, modified time, type or creation time | Ctrl+4 through Ctrl+8 |
| Folders first, extensions, hidden entries, sidebar | Ctrl+G, Ctrl+I, Ctrl+H, Ctrl+B |
| Click policy, save default view, thumbnail policy, columns, folder opening policy | Alt+1 through Alt+5 |
| Thumbnail size, group by kind or size | Alt+6, Alt+7 |
| Preview pane, quick look, properties, theme, System Settings | Alt+P, F3, Alt+Enter, F10, Shift+F10 |
| Bookmark folder, pin item, edit label, clear Recent | Ctrl+D, Alt+B, Alt+D, Alt+R |
| Mark, extend, mark all, select by pattern, invert | Insert, Shift+arrows, Ctrl+A, Alt+S, Alt+I |
| New folder, empty file, sparse file, template | F7, Ctrl+Alt+N, Ctrl+S, Alt+N |
| Inline rename, batch rename preview, tags | F2, Alt+M, Alt+T |
| Export or import the tag catalogue | Alt+Shift+T or Alt+Shift+I |
| Copy, cut, paste, duplicate, move to folder | Ctrl+C, Ctrl+X, Ctrl+V, Alt+C, F6 |
| Copy paths or URIs as text | Ctrl+Shift+C or Ctrl+Alt+C |
| Transfers, pause or resume, cancel active work | Ctrl+Shift+P, Space, Esc |
| Trash, restore, undo last single Trash, empty Trash | F8, Ctrl+U, Ctrl+Shift+U, Alt+Delete |
| Permanent deletion, edit ordinary permissions, set numeric UID and GID | Shift+Delete, Ctrl+M, Alt+O |
| Edit access ACL, edit default directory ACL | Alt+Y, Alt+Shift+Y |
| Create ZIP, create TAR, extract archive | Ctrl+Z, Ctrl+Shift+Z, Ctrl+E |
| Add to existing ZIP, copy a named member from an archive | Alt+Z, Alt+A |
| Toggle index root, search all indexed roots | Alt+U, Alt+X |
| Compare two marked files, calculate hash or tree size, verify hash | F11, Alt+H, Alt+V |
| Open with, terminal here, terminal in selected folder | Ctrl+O, Alt+E, Alt+Shift+E |
| Choose a device, then mount, unmount, eject or power off | Alt+J, then M, U, E or P |
| Format Volume | Alt+Shift+J or Alt+J then F |
| Help, exit window | F1, Ctrl+Q |

The sidebar holds up to 128 bookmarks. Scroll to reach later entries. Right-click a bookmark to open it in a new tab or window, rename its label, move it up or down, or remove it. Drag a bookmark to reorder it. Drag a tab onto another Files window in the same session to move it there.

Alt+5 cycles between the current pane, a new tab and a new window. Alt+Shift+W sends the tab to the next available window in this Files session. With two or more tabs it can also create a new window. The transfer keeps pane histories and view state. File operations stay in their originating window.

Within one Files session, Ctrl requests a copy, Shift requests a move and Ctrl+Shift requests a symbolic link. Between independent processes Files offers an X11 file list for copying only. The receiving Files window prompts before copying into the active folder. Escape cancels the transfer.

The clipboard accepts 256 KB of text or file references. Larger selections remain usable within the originating window. Tag export accepts a new file path or Ctrl+C. Import accepts a file path or Ctrl+V. Type REPLACE to confirm replacement of the entire catalogue.

Open With uses Ctrl+Enter to save a default after a successful launch. When Files recognises a program, Enter or V previews it. The R action is offered only when the ownership, location, permissions and origin checks permit execution.

Format Volume lists available first-party Common v2 modules from `/System/Filesystems`. Select a mounted volume at its root or enter the path of an unmounted partition. Check the device, size and variant. The final confirmation asks you to type ERASE followed by the partition name. Formatting destroys the contents of the selected partition. See [device operations](CORE.md#file-and-device-operations) for validation, authorisation and verification details.

Ctrl+L or `--connect URI` accepts supported SMB, SFTP and secure WebDAV locations without embedded credentials. If a provider requests authentication, the sign-in action or `--sign-in URI` opens the desktop interface. The desktop manages authentication. Use `--providers` to inspect the versioned thumbnail registry. The [operating guide](CORE.md) covers provider registration, device actions, password prompts for traditional encrypted ZIP input, desktop fonts and locale settings.

The optional terminal action reads `TERMINAL` as an absolute executable path without arguments, defaulting to `/usr/bin/x-terminal-emulator`. The child changes to the verified directory before executing the application. No shell interprets the folder name.

## Search and organisation

Use Ctrl+F for the current folder, F4 to search below it and Alt+F to search the focused folder or up to 32 marked folders. Alt+Q stores a search and Alt+G recalls one. The command line accepts `--find ROOT QUERY`, `--find-in QUERY ROOT...`, `--save-search NAME ROOT QUERY`, `--search NAME` and `--drop-search NAME`.

Use `--index-add PATH` to include a folder and `--index-remove PATH` to stop indexing it. `--indexed QUERY` refreshes all configured roots before searching. `--index-refresh` reports the directories scanned and reused. `--index-clear` discards derived names and keeps the configured roots. `--index-rebuild` also rescans. Choose separate, non-overlapping roots.

| Query | Meaning |
| --- | --- |
| `report`, `=report`, `*.txt` | Substring, exact name, filename pattern |
| `dir:work`, `file:notes`, `tag:tax` | Filter by kind or tag |
| `type:text/plain`, `in:Work`, `collection:tax` | Filter by type, location or tag-based collection |
| `text:needle`, `case:Report` | Search bounded UTF-8 or supported document text, or match case in a name |
| `>4096`, `<4096`, `uid:1000` | Size in bytes or owner ID |
| `since:1704067200`, `before:1704067200` | Modification time in Unix seconds |
| `dup:` or `dup:report` | Find duplicate files, optionally restricting names |

Ordinary matching folds ASCII case. Recursive search stays on the starting device and skips symlink traversal. Duplicate results require a byte comparison. Incomplete searches are flagged. `--compare LEFT RIGHT` streams larger files. Its exit status is 0 for equal, 2 for different and 1 on error.

Ctrl+P toggles a folder exclusion for search and Recent. The policy lives in `$XDG_CONFIG_HOME/infiltrator/files/search-private.ini`. Invalid settings disable discovery. Exclusions leave explicit bookmarks and operation evidence intact. Tags are path-based. `--tags-export` writes the tag table and `--tags-import TSV` reads it.

## Transfers and recovery

A batch checks sources and destination conflicts before publishing. Copy and move stop on a collision by default. Keep both, skip and replace are explicit choices. Replacing a folder replaces its entire contents. `--file copy --merge SOURCE_FOLDER PARENT` adds missing entries to the same-named folder after checking for conflicting leaves. Completed publications remain visible if a later item fails.

Strict copies check data and supported metadata. If a destination cannot preserve them, `--file copy --contents SOURCE DIRECTORY` explicitly requests a private, data-only copy. It omits source mode, timestamps, owner, ACLs, extended attributes and hard-link relationships. It refuses links and destinations that cannot provide private non-executable files. This option cannot remove the source.

The status line separates known byte totals, work so far and flushing to disk. On failure Files shows the action, error number, completion count and available recovery paths. R retries remaining work only when a retry is safe. A published result or retained private object may require inspection. Ctrl+Shift+P shows the active and queued jobs.

`--pending` inspects unfinished operations. Exit 2 means records remain and exit 1 indicates an inspection error. Files never automatically retries an interrupted mutation. The journal provides evidence for recovery. A power failure can still leave a partial operation.

State resides in `$XDG_STATE_HOME/files` or `~/.local/state/files`. The workspace uses `workspace-v2` and the journal uses `operations.log`. For isolated trials, set private HOME, XDG_CONFIG_HOME, XDG_STATE_HOME and XDG_DATA_HOME directories.

## Project records

The [feature catalogue](docs/FEATURES.md) and [product quality contract](docs/PRODUCT-QUALITY.md) define the intended product. The [requirement review](tests/requirements.tsv) records the scope of this branch. The [earlier design records](docs/README.md) and [changelog](CHANGELOG.md) describe the original line.
