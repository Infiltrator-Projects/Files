# SPDX-License-Identifier: GPL-3.0-or-later
"""Regression checks for Files' side of Common v2. These are review aids."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
# Test fixtures and documentation may name implementations. The executable,
# its desktop entry and packaging must be independent of the driver inventory.
DRIVER = re.compile(
    r"(?<![a-z0-9])(?:ext[1-4]|ext4dev|ext2fs|fat(?:12|16|32|x)?|exfat|vfat|msdos(?:fs)?|"
    r"ntfs(?:3|-3g)?|refs|hpfs|hfs(?:plus)?|apfs|ufs[12]?|zfs|xfs|jfs|f2fs|btrfs|"
    r"reiser(?:fs|4)|bcachefs|nilfs2?|ubifs|jffs2|yaffs2?|iso9660|isofs|udf|"
    r"squashfs|cramfs|romfs|erofs|minix[123]?|ofs|affs|ffs|sfs|pfs3?|amigados|"
    r"infiltratorfs|infiltratrfs|fuse(?:blk|ctl)?|cifs|smb[123]|smbfs|nfs[234]?|"
    r"sshfs|davfs2?|rclone|gvfsd-fuse|jmtpfs|mtpfs|gphotofs|aft-mtp-mount|"
    r"tmpfs|ramfs|overlayfs|aufs|autofs|ceph|glusterfs|vboxsf)(?![a-z0-9])", re.I)
TOOLS = re.compile(r'\b(?:mkfs|fsck|wipefs|blkid|lsblk|fdisk|parted)\b|[/"]mount\.[a-z0-9]+')
DISPATCH = re.compile(
    r'\b(?:type_label|f_type|format_id|(?:format_|probe_)?variant)\b\s*(?:\.view\(\))?\s*'
    r'(?:==|!=)\s*(?:"|\d)|\bswitch\s*\([^)]*\b(?:variant|format_id|type_label|f_type)\b')
RAW = re.compile(r"\b(?:read_at|write_at|ifs_fs_host_(?:read|write)_bytes_v2)\b")
ADAPTER = "src/format_io.hpp"


def violations(path, source):
    # EROFS here is the POSIX read-only error. MODULE.so is a CLI placeholder.
    text = source.replace("case EROFS:", "").replace("FORMAT_ID MODULE.so VARIANT", "")
    for pattern, reason in ((DRIVER, "driver name"), (TOOLS, "external disk helper"),
                            (DISPATCH, "literal dispatch"),
                            (r"\b[\w-]+\.so\b", "fixed module name")):
        match = re.search(pattern, text)
        if match:
            yield f"{reason} {match.group()!r}"
    if path.startswith("src/"):
        # The kernel type and its numeric identifier may only be displayed.
        for line in text.splitlines():
            if re.search(r"\bf_type\b", line) and ".number(fs.f_type," not in line:
                yield "kernel filesystem identifier used outside display"
            if re.search(r"(?:->|\.)type_label\b", line) and not re.search(
                    r"\.type_label\.assign\(|\.add\(\w+(?:\.|->)type_label\)", line):
                yield "mount driver label used outside display"
    if path != ADAPTER:
        if RAW.search(text):
            yield "raw provider I/O outside the partition adapter"
    else:
        if re.search(r"\b(?:format_id|IfsFsModuleApiV2|FormatRequest)\b", text):
            yield "module identity leaked into the partition adapter"
        # Defining the callbacks and passing them to the provider is sufficient.
        body = re.sub(r"static int (?:read_at|write_at)\s*\(", "", text)
        if re.search(r"\b(?:read_at|write_at|ifs_fs_host_(?:read|write)_bytes_v2)\s*\(", body):
            yield "host invoked a provider I/O callback directly"
        if text.count("__NR_pwrite64") != 1 or text.count("os::pread(") != 1:
            yield "review changed partition I/O sites"
    if path.startswith("src/format") and path != ADAPTER:
        if re.search(r"\b(?:pwrite|pread|__NR_pwrite64|__NR_pread64|BLKDISCARD|BLKZEROOUT)\b", text):
            yield "direct partition access in formatter selection"
    if re.search(r"\b(?:IFS_FS_COMMON_EXPORT_V2|ifs_fs_group_v2)\b", text):
        if path not in ("src/temporal_resources.cpp", "src/format.cpp"):
            yield "new Common v2 entry point needs review"


def main():
    files = [ROOT / "Makefile"]
    for folder in ("src", "data", "tools"):
        files.extend(p for p in sorted((ROOT / folder).rglob("*")) if p.is_file())
    problems = []
    for file in files:
        path = file.relative_to(ROOT).as_posix()
        problems.extend(f"{path}  {msg}" for msg in violations(path, file.read_text()))
    if problems:
        raise SystemExit("\n".join(problems))
    print(f"Passed filesystem boundary review checks across {len(files)} shipping source and build files")


if __name__ == "__main__":
    main()
