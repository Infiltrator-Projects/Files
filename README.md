# Files for InfiltratorOS

This branch is a new C++20 implementation of the local file manager. It is an experimental build for Linux amd64. The [design review](REWRITE.md) records the baseline, what changed and what still needs work.

The executable talks directly to Linux. It uses the first-party [Common](https://github.com/Infiltrator-Projects/Libraries/tree/40229eeab44333eb49039826aca43e6e70e5259b) palette and UTF-8 routines. It has no runtime library imports, bundled third-party libraries, package dependencies or helper processes that run other programs. A window requires an existing local X11 or XWayland session. The terminal and command-line interfaces work without a display server.

## Build

Use a Linux amd64 machine with GNU make, GCC and G++ with C++20 support, Linux UAPI headers, Git, binutils, Bash and the usual build utilities. Debian packaging also uses dpkg-deb. Permission recovery uses Linux 6.5 or newer.

```sh
git clone --branch rewrite/cpp20 --recurse-submodules https://github.com/Infiltrator-Projects/Files.git
cd Files
make -j3 check
build/portable/files "$HOME"
```

`make deb` builds, unpacks, audits and tests the portable trial package. `make native-deb` trains a separate profiling harness, then builds and checks a CPU-specific package. The harness links the host runtime for testing and training only. The installed program has its own entry point. The optional `make sanitise` target runs a separate hosted address and undefined behaviour check. Both trial versions sort below release 0.1.85. Both install to `/Programs/files`. Run from the build directory to keep an existing installation untouched.

## Browse

Open folders or local `file:///` URIs as arguments. With no arguments Files restores its own last workspace, or opens Computer on first use. Use `--terminal` for keyboard operation, `--snapshot PATH` for a text rendering, and `--help` for command-line operations.

| Task | Controls |
| --- | --- |
| Open a folder, reveal a hit or preview a file | Enter |
| Parent, back, forward, location | Backspace, Alt+Left, Alt+Right, Ctrl+L |
| New tab, close tab, split, switch pane | Ctrl+T, Ctrl+W, F9, Tab |
| Details, icons, compact, hidden items | Ctrl+1, Ctrl+2, Ctrl+3, Ctrl+H |
| Filter the current folder, search below it | Ctrl+F, F4 |
| Mark this folder as private or remove its exclusion | Ctrl+P |
| Compare two marked files | F11 |
| Select, extend, select all | Insert, Shift+arrows, Ctrl+A |
| Copy, cut, paste within Files | Ctrl+C, Ctrl+X, Ctrl+V |
| New folder, new file, rename | F7, Ctrl+N, F2 |
| Trash, restore, permanent deletion | F8, Ctrl+U, Shift+Delete |
| Actions, help, exit | F12, F1, Ctrl+Q |

`--list PATH --all` includes hidden entries. Search accepts a substring, `=name`, `*.txt`, `dir:work`, `file:notes`, `text:needle`, `>4096` or `<4096`. Matching folds ASCII case. A partial search reports that it was incomplete. The search stays on the starting device and skips symlink traversal.

Search also accepts `uid:1000`, `since:` and `before:` with Unix seconds. Use `dup:` to find duplicates or `dup:report` to limit candidates by name. Files groups regular files by size before reading them. A matching fingerprint must pass a full byte comparison. F11 compares two marked regular files up to 8 MiB each. The command `--compare LEFT RIGHT` streams larger files and exits with 0 for equal, 2 for different or 1 on error.

The search and Recent exclusion file is `$XDG_CONFIG_HOME/infiltrator/files/search-private.ini`, normally under `~/.config`. Files reads the previous local URI format. Invalid settings or unsupported entries disable search and Recent. Ordinary browsing and explicit bookmarks remain available. Exclusions are a discovery preference. They do not encrypt data or remove operational evidence from the journal.

## File operations

A batch checks the selected sources and destination collisions before publishing changes. Copy and move default to stopping on conflicts. The available choices are keep both, skip or replace. Replacement applies to the whole destination, including a folder's contents. The command line requires `--permanent` for deletion. Normal removal uses the user's Trash.

Each admitted item gets an operation record before work begins. Already completed items stay completed if a later item fails. The journal is an inspection aid. It cannot guarantee rollback during power loss. Inspect unfinished operations with `--pending`. Exit 2 indicates outstanding records and 1 indicates an inspection failure. Files never automatically repeats an interrupted mutation.

State lives under `$XDG_STATE_HOME/files` or `~/.local/state/files`. The workspace has a separate `workspace-v2` format. The operation journal uses `operations.log`. For isolated trials, set private `HOME`, `XDG_STATE_HOME` and `XDG_DATA_HOME` directories. Use copies of files when testing modifications.

## Project records

[Features](docs/FEATURES.md) and [product quality](docs/PRODUCT-QUALITY.md) describe the intended product. [Earlier design and release records](docs/README.md) and [the changelog](CHANGELOG.md) document the original line. Refer to [the branch review](REWRITE.md) for current coverage.
