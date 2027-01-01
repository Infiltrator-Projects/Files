// SPDX-License-Identifier: GPL-3.0-or-later
#include "local_trash.hpp"
#include "trash_move.h"

#include <array>
#include <cerrno>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace infiltrator::files {
namespace {
namespace fs = std::filesystem;

struct Descriptor {
    int fd{-1};
    Descriptor() = default;
    explicit Descriptor(int value) : fd(value) {}
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;
    ~Descriptor() { if (fd >= 0) ::close(fd); }
};

bool matches(int directory, const char *name, const struct stat &entry)
{
    struct stat current{};
    return ::fstatat(directory, name, &current, AT_SYMLINK_NOFOLLOW) == 0 &&
           current.st_dev == entry.st_dev && current.st_ino == entry.st_ino;
}

int open_private(int parent, const char *name)
{
    if (::mkdirat(parent, name, 0700) && errno != EEXIST) return -1;
    const int fd = ::openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st{};
    if (::fstat(fd, &st) == 0 && st.st_uid == ::getuid() && !(st.st_mode & 0077)) return fd;
    ::close(fd);
    return -1;
}

std::string trash_record(const std::string &path)
{
    const auto now = std::time(nullptr);
    std::tm local{};
    char when[32]{};
    if (!::localtime_r(&now, &local) ||
        !std::strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", &local)) return {};
    constexpr char hex[] = "0123456789ABCDEF";
    std::string record = "[Trash Info]\nPath=";
    for (char ch : path) {
        const auto c = static_cast<unsigned char>(ch);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_' || c == '.' || c == '~')
            record += ch;
        else {
            record += '%';
            record += hex[c >> 4];
            record += hex[c & 15U];
        }
    }
    return record + "\nDeletionDate=" + when + "\n";
}

bool save_record(int fd, std::string_view data)
{
    while (!data.empty()) {
        const auto n = ::write(fd, data.data(), data.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        data.remove_prefix(static_cast<std::size_t>(n));
    }
    return ::fsync(fd) == 0;
}

// Keep the four input descriptors distinct even if the caller has e.g. fd 3 open.
// No shell, inherited environment, password handling or interactive fallback.
int move_entry(const std::array<int, 4> &inputs, const std::string &source,
               const std::string &slot)
{
    std::array<Descriptor, 4> copies;
    posix_spawn_file_actions_t actions;
    int error = ::posix_spawn_file_actions_init(&actions);
    if (error) return error;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        copies[i].fd = ::fcntl(inputs[i], F_DUPFD_CLOEXEC, FILES_TRASH_RECORD + 1);
        if (copies[i].fd < 0) { error = errno; break; }
        error = ::posix_spawn_file_actions_adddup2(&actions, copies[i].fd,
                                                    FILES_TRASH_PARENT + static_cast<int>(i));
        if (error) break;
    }
    char executable[] = FILES_TRASH_MOVE;
    char *arguments[] = {executable, const_cast<char *>(source.c_str()),
                         const_cast<char *>(slot.c_str()), nullptr};
    char *environment[] = {nullptr};
    pid_t pid{};
    if (!error) error = ::posix_spawn(&pid, executable, &actions, nullptr, arguments, environment);
    ::posix_spawn_file_actions_destroy(&actions);
    if (error) return error;
    int status{};
    while (::waitpid(pid, &status, 0) < 0) if (errno != EINTR) return EIO;
    return WIFEXITED(status) ? WEXITSTATUS(status) : EIO;
}
} // namespace

OperationResult retry_local_trash(const fs::path &source, int selected, std::string failure)
{
    const auto denied = [&] {
        return OperationResult{OperationStatus::PermissionFailure, OperationPhase::Execute,
                               {}, failure, false, {}};
    };
    struct stat held{};
    if (selected < 0 || !source.is_absolute() || source.lexically_normal() != source ||
        ::fstat(selected, &held) || !S_ISREG(held.st_mode)) return denied();
    const std::string name = source.filename().native();
    const Descriptor parent(::open(source.parent_path().c_str(), O_RDONLY | O_DIRECTORY |
                                    O_CLOEXEC | O_NOFOLLOW));
    if (parent.fd < 0 || !matches(parent.fd, name.c_str(), held)) return denied();
    // Reopen only the held regular file with the caller's ordinary rights.
    const Descriptor item(::open(("/proc/self/fd/" + std::to_string(selected)).c_str(),
                                 O_RDONLY | O_NONBLOCK | O_CLOEXEC));
    if (item.fd < 0) return denied();

    const char *data = std::getenv("XDG_DATA_HOME");
    const char *home = std::getenv("HOME");
    fs::path base;
    if (data && *data == '/') base = data;
    else if (home && *home == '/') base = fs::path(home) / ".local/share";
    else return denied();
    std::error_code ec;
    fs::create_directories(base, ec);
    if (ec) return denied();
    const Descriptor root(open_private(AT_FDCWD, (base / "Trash").c_str()));
    if (root.fd < 0) return denied();
    const Descriptor files(open_private(root.fd, "files"));
    const Descriptor info(open_private(root.fd, "info"));
    struct stat target{};
    if (files.fd < 0 || info.fd < 0 || ::fstat(files.fd, &target) ||
        target.st_dev != held.st_dev) return denied();
    const std::string record = trash_record(source.native());
    if (record.empty()) return denied();
    for (unsigned index = 0; index < 1024; ++index) {
        const auto suffix = index ? "." + std::to_string(index) : std::string{};
        const std::string slot = name.substr(0, NAME_MAX - 10U - suffix.size()) + suffix;
        const auto key = slot + ".trashinfo";
        const Descriptor reserved(::openat(info.fd, key.c_str(), O_CREAT | O_EXCL | O_CLOEXEC |
                                           O_WRONLY | O_NOFOLLOW, 0600));
        if (reserved.fd < 0) {
            if (errno == EEXIST) continue;
            return denied();
        }
        struct stat metadata{};
        if (::fstat(reserved.fd, &metadata)) return denied();
        const auto discard = [&] {
            if (matches(info.fd, key.c_str(), metadata)) ::unlinkat(info.fd, key.c_str(), 0);
        };
        if (!save_record(reserved.fd, record) || ::fsync(info.fd)) {
            discard();
            return denied();
        }
        const int rc = move_entry({parent.fd, item.fd, files.fd, reserved.fd}, name, slot);
        const bool arrived = matches(files.fd, slot.c_str(), held);
        struct stat old{};
        const bool gone = ::fstatat(parent.fd, name.c_str(), &old, AT_SYMLINK_NOFOLLOW) < 0 &&
                          errno == ENOENT;
        if (rc == ESTALE && !arrived) {
            discard();
            return {OperationStatus::VerificationFailure, OperationPhase::Verify, {},
                    "The selected item changed before it could be moved to Trash.", false, {}};
        }
        if (rc && matches(parent.fd, name.c_str(), held)) {
            discard();
            if (rc == EEXIST) continue;
            return denied();
        }
        if (!arrived || !gone || !matches(info.fd, key.c_str(), metadata) ||
            ::fsync(files.fd) || ::fsync(parent.fd)) {
            return {OperationStatus::VerificationFailure, OperationPhase::Verify, {},
                    "Could not verify the move of “" + name + "”. Check Trash and the original folder.",
                    true, {base / "Trash/info" / key}};
        }
        return {OperationStatus::Success, OperationPhase::Complete, {},
                "Moved “" + name + "” to Trash.", true, {}};
    }
    return denied();
}
} // namespace infiltrator::files
