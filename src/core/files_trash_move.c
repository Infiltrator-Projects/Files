// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include "trash_move.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/capability.h>
#include <endian.h>
#include <sys/xattr.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Only this small program has the OS right to rename a protected entry.
 * It cannot execute commands, delete, overwrite, change modes or copy data.
 * All four descriptors must have been opened by the original caller. */
static int same_entry(int fd, int directory, const char *name)
{
    struct stat held, current;
    return fstat(fd, &held) == 0 &&
           fstatat(directory, name, &current, AT_SYMLINK_NOFOLLOW) == 0 &&
           held.st_dev == current.st_dev && held.st_ino == current.st_ino;
}

static int private_directory(int fd)
{
    struct stat st;
    return fstat(fd, &st) == 0 && S_ISDIR(st.st_mode) &&
           st.st_uid == getuid() && (st.st_mode & 0077) == 0;
}

static int component(const char *name)
{
    return *name && !strchr(name, '/') && strcmp(name, ".") && strcmp(name, "..");
}

/* Package configuration only. Apply the Linux file capability to this
 * installed image, never to a pathname supplied by the caller. */
static int configure_installed_worker(void)
{
    if (getuid() != 0 || geteuid() != 0) return EPERM;
    const int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_uid != 0 ||
        (st.st_mode & 07777) != 0750 || st.st_nlink != 1) return EPERM;
    const struct vfs_cap_data caps = {
        .magic_etc = htole32(VFS_CAP_REVISION_2 | VFS_CAP_FLAGS_EFFECTIVE),
        .data = {{ .permitted = htole32(1U << CAP_DAC_OVERRIDE) }}
    };
    if (fsetxattr(fd, "security.capability", &caps, sizeof caps, 0) != 0) {
        perror("Installing Files Trash support");
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--configure")) return configure_installed_worker();
    if (argc != 3 || !component(argv[1]) || !component(argv[2])) return EINVAL;
    struct stat parent, item, record;
    const int flags = fcntl(FILES_TRASH_ITEM, F_GETFL);
    if (flags < 0 || (flags & O_PATH) || (flags & O_ACCMODE) == O_WRONLY ||
        fstat(FILES_TRASH_ITEM, &item) || !S_ISREG(item.st_mode) ||
        (item.st_mode & (S_ISUID | S_ISGID)) ||
        fstat(FILES_TRASH_PARENT, &parent) || !S_ISDIR(parent.st_mode) ||
        (parent.st_mode & 0022) ||
        fstat(FILES_TRASH_RECORD, &record) || !S_ISREG(record.st_mode) ||
        record.st_uid != getuid() || record.st_nlink != 1 || record.st_size <= 0 ||
        !private_directory(FILES_TRASH_TARGET)) return EACCES;

    /* Only the private Trash/files directory adjacent to this exact user's
     * Trash/info reservation is eligible. Never follow a replacement link. */
    const int trash = openat(FILES_TRASH_TARGET, "..", O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (trash < 0 || !private_directory(trash) ||
        !same_entry(FILES_TRASH_TARGET, trash, "files")) return EACCES;
    const int base = openat(trash, "..", O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (base < 0 || !same_entry(trash, base, "Trash")) return EACCES;
    const int info = openat(trash, "info", O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    char key[NAME_MAX + 1];
    const int length = snprintf(key, sizeof key, "%s.trashinfo", argv[2]);
    if (length <= 0 || (size_t)length >= sizeof key || info < 0 ||
        !private_directory(info) || !same_entry(FILES_TRASH_RECORD, info, key)) return EINVAL;
    if (!same_entry(FILES_TRASH_ITEM, FILES_TRASH_PARENT, argv[1])) return ESTALE;
    if (renameat2(FILES_TRASH_PARENT, argv[1], FILES_TRASH_TARGET, argv[2],
                  RENAME_NOREPLACE) != 0) return errno;
    return 0;
}
