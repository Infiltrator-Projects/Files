# Files filesystem boundary review

The starting points were [rewrite/cpp20 at 50d73c8](https://github.com/Infiltrator-Projects/Files/tree/50d73c89ad57bca03efac00fd69d50828c886694) and [main at d0bf36c](https://github.com/Infiltrator-Projects/Files/tree/d0bf36c5c6987786c2b6ec398f1a109f9a311bed). Common was pinned at [40229ee](https://github.com/Infiltrator-Projects/Libraries/tree/40229eeab44333eb49039826aca43e6e70e5259b). The original design documents describe the baseline. This review covers the rewrite.

## Findings

| Area | Evidence and disposition |
| --- | --- |
| On-disk data | [2777293](https://github.com/Infiltrator-Projects/Files/commit/2777293d67ea056edbcaa8a78b3b76053ab8e6e6) identified FAT boot records and changed bytes after the selected module returned. That code was removed in 50d73c8. A review of the other reads, writes, numeric signatures and block operations found no second on-disk workaround. |
| Mounted volumes | The parser selected network and portable behaviour with 16 driver strings, additional source names and repeated tests for one desktop driver. [Volume discovery](../src/volumes.cpp) now treats the kernel type as display text. Mount sources, ownership options, the system's removable flag and the session broker's mount root supply the relevant information. |
| Format options | Editing a default variant could fabricate label support and clear the provider's required check. [Selection](../src/format.cpp) now keeps the provider flags and leaves its reported probe mapping intact. A broken advertised default fails validation. Providers without a profile retain manual input through the base API. The [dialog](../src/format_dialog.cpp) displays the advertised scan flag value. |
| Original release | The [main controller](https://github.com/Infiltrator-Projects/Files/blob/d0bf36c5c6987786c2b6ec398f1a109f9a311bed/src/ui/volume_format_controller.cpp) special-cases exFAT capitalisation and converts the vfat type plus FAT12, FAT16 or FAT32 version into a preselection. These rules are absent from the rewrite. |

## Who decides what happens

Files resolves the selected device, checks partition identity, geometry and disk sequence, obtains exclusive access and checks the module's identity and capabilities. The provider supplies the choices and performs the format through Common v2. The [partition adapter](../src/format_io.hpp) supplies bounded I/O and durability. It receives no module ID, filename or old filesystem type. Its byte callbacks are private. Only the provider chooses the offsets and bytes to write.

After the call, Files removes the write and flush callbacks and asks that provider to probe the result. An advertised alternate result needs confirmation through the provider's media inspector. The same applies when a manual input has no declared probe mapping and the probe returns a different value. Required checks run on a read-only provider mount. A failure after a write is reported as failure. Files makes no attempt to repair the media.

Ordinary file operations use the mounted Linux interface. The review traced the POSIX runtime write wrapper, staged file copies and clone requests, ACL and origin attributes, label aliases, device geometry, generic desktop device actions and the resource loader. The numeric filesystem type in Properties is displayed verbatim. None of those paths selects a disk layout.

SMB, SFTP, secure WebDAV, MTP and camera endpoints are desktop protocols. Files still supports those endpoints. A bare `host:/path` identifies a remote mount but does not uniquely specify a protocol. Files keeps it browsable and omits an inferred reconnect URI. Explicit URIs and supported unambiguous endpoints retain their mappings. Non-block user mounts with owner and group IDs use the portable transfer policy, which can also apply to a user mount without a phone attached.

## Evidence and limits

- [Source checks](../tests/filesystem_boundary.py) examine the application, desktop entry, build and packaging files. Replaying them against the removed workaround and the old mount parser flagged both. These checks catch familiar patterns and require review of new I/O sites. They cannot prove the absence of every possible disguised implementation.
- [Mount tests](../tests/driver.cpp) substitute unfamiliar and misleading type names, exercise remote mappings and verify phone and camera arrival, removal and stale results.
- [Partition tests](../tests/format.sh) load real modules and a [test-only module](../tests/format_provider.cpp) whose filename, ID, variant and probe result differ. The latter requests one unaligned four-byte write. All 4,194,304 bytes are compared against expected content after successful and failed calls. The test also checks rejected inputs, mandatory checks, an inconsistent probe, partial failure and success without writes.
- [Package verification](../tools/package.sh) checks the installed executable and dependencies. The package excludes the test providers, tools and fixture data.
- [EXT2 1.0.36](https://github.com/Infiltrator-Projects/Filesystem-EXT2/commit/a65b4e9e94b6ce26b28156442c3bf3d13610f78f) resolves [automatic detection on reused media](https://github.com/Infiltrator-Projects/Filesystem-EXT2/issues/7) inside the provider. The integration test compares the boot area to a separate call through an [in-memory test host](../tests/provider_reference.cpp) and requires unfiltered detection on both blank and reused targets.
