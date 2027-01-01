// SPDX-License-Identifier: GPL-3.0-or-later
#include "batch_removal_engine.hpp"
#include "recovery_operation_engine.hpp"
#include "trash_move.h"

#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <spawn.h>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace infiltrator::files;
namespace {
fs::path worker, folder;
unsigned calls = 0;
enum class Mode { Move, Unavailable, Substitution };
Mode mode = Mode::Move;
bool emulate_access = true;
void require(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}
void protect()
{
    require(::chmod(folder.c_str(), 0555) == 0, "Could not prepare protected directory");
}
std::string read(const fs::path &file)
{
    std::ifstream stream(file);
    return {std::istreambuf_iterator<char>(stream), {}};
}
}

// Redirect just the fixed installed worker to the build under test. In the
// portable fixture the folder owner grants write access at the hand-off.
// The isolated Linux test can run an authorised worker without changing mode.
extern "C" int __real_posix_spawn(pid_t *, const char *, const posix_spawn_file_actions_t *,
                                 const posix_spawnattr_t *, char *const[], char *const[]);
extern "C" int __wrap_posix_spawn(pid_t *pid, const char *path,
    const posix_spawn_file_actions_t *actions, const posix_spawnattr_t *attributes,
    char *const argv[], char *const env[])
{
    if (std::string_view(path) != FILES_TRASH_MOVE ||
        !argv[1] || !argv[2] || argv[3] || env[0]) return EINVAL;
    ++calls;
    if (mode == Mode::Unavailable) return ENOENT;
    if (emulate_access || mode == Mode::Substitution) {
        if (::chmod(folder.c_str(), 0755)) return errno;
    }
    if (mode == Mode::Substitution) {
        fs::rename(folder / argv[1], folder / "saved");
        std::ofstream(folder / argv[1]) << "replacement";
    }
    return __real_posix_spawn(pid, worker.c_str(), actions, attributes, argv, env);
}

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) return 2;
    if (::geteuid() == 0) return 77; // root never reaches the denial being exercised
    worker = fs::absolute(argv[1]);
    emulate_access = argc == 2;
    auto pattern = (fs::temp_directory_path() / "files-local-trash-XXXXXX").string();
    if (!::mkdtemp(pattern.data())) return 1;
    const fs::path root = pattern;
    folder = root / "protected";
    const auto data = root / "data", files = data / "Trash/files", info = data / "Trash/info";
    ::setenv("HOME", root.c_str(), 1);
    ::setenv("XDG_DATA_HOME", data.c_str(), 1);
    ::setenv("XDG_STATE_HOME", (root / "state").c_str(), 1);
    int result = 0;
    try {
        fs::create_directories(data);
        fs::create_directories(folder);
        RecoveryOperationEngine engine;
        const auto item = folder / "calendar_1.0.131+nativepgo1_amd64.deb";
        const auto next = folder / "second #%.deb";
        std::ofstream(item) << "old";
        require(engine.trash_item(item).ok() && calls == 0, "Ordinary Trash invoked helper");
        std::ofstream(item) << "new";
        std::ofstream(next) << "two";
        protect();
        mode = Mode::Unavailable;
        const auto refused = engine.trash_item(item);
        require(refused.status == OperationStatus::PermissionFailure && !refused.changed &&
                calls == 1 && read(item) == "new", "Failed hand-off changed the original");
        const auto slot = item.filename().string() + ".1";
        require(!fs::exists(info / (slot + ".trashinfo")), "Failed hand-off left stale metadata");
        mode = Mode::Move;
        const auto moved = engine.trash_item(item);
        require(moved.ok() && moved.changed && calls == 2 && !fs::exists(item) &&
                read(files / item.filename()) == "old" && read(files / slot) == "new",
                "Protected Trash failed or replaced the earlier item");
        const auto meta = read(info / (slot + ".trashinfo"));
        require(meta.starts_with("[Trash Info]\nPath=") &&
                meta.find("/protected/calendar_1.0.131%2Bnativepgo1_amd64.deb\nDeletionDate=")
                    != std::string::npos, "Missing recoverable original path");
        protect();
        mode = Mode::Substitution;
        const auto swapped = engine.trash_item(next);
        require(!swapped.ok() && read(next) == "replacement" && read(folder / "saved") == "two" &&
                !fs::exists(files / next.filename()), "Substitution moved the wrong item");
        mode = Mode::Move;
        protect();
        const auto batch = BatchRemovalEngine{}.execute({next, folder / "saved"}, BatchRemovalKind::Trash);
        require(batch.ok() && !fs::exists(next) && !fs::exists(folder / "saved") &&
                read(files / next.filename()) == "replacement" && read(files / "saved") == "two",
                "Batch Trash did not preserve each item");
        require(read(info / "second #%.deb.trashinfo").find("second%20%23%25.deb") != std::string::npos,
                "Trash metadata lost special characters");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    ::chmod(folder.c_str(), 0700);
    fs::remove_all(root);
    return result;
}
