// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "system.hpp"
namespace files {
enum class Op {
    Folder,
    Empty,
    Sparse,
    Rename,
    HardLink,
    SymLink,
    Mode,
    Copy,
    Move,
    Trash,
    Restore,
    Delete,
    Zip,
    Extract,
    Batch,
    Template,
    Owner,
    Member,
    Append
};
inline constexpr View verbs[] = {
    "folder",       "new-file", "sparse",    "rename",       "hard-link",  "symlink", "permissions",
    "copy",         "move",     "trash",     "restore",      "delete",     "zip",     "extract",
    "batch-rename", "template", "ownership", "archive-copy", "archive-add"};
inline bool owner_pair(View text, U64 &pair) {
    U64 uid, gid;
    if (!parse(field(text, ':'), uid) || !parse(text, gid) || uid >= 0xffffffffULL ||
        gid >= 0xffffffffULL)
        return false;
    pair = (uid << 32) | gid;
    return true;
}
inline bool creating(Op op) { return op == Op::Empty || op == Op::Folder || op == Op::Sparse; }
enum class Conflict { Ask, Keep, Skip, Replace, Merge };
constexpr unsigned batch_limit = 512;
struct Source {
    Path path;
    os::Info id{};
    bool capture(View name) {
        path.assign(name);
        return leaf(base(path)) && path.view().starts_with('/') && !os::stat(path, id);
    }
};
int compare(const Source &left, const Source &right, bool interactive);
// The UI must not extend an earlier replacement decision to a different
// object or to a new collision that appeared while a dialog was open.
struct Destinations {
    os::Info directory{}, entries[batch_limit]{};
    bool present[batch_limit]{};
    unsigned conflicts{};
};
struct Request {
    Destinations confirmed;
    os::Info directory{};
    bool bound{}, contents_only{};
    Op op{};
    Conflict conflict{};
    Path destination, member;
    U64 parameter{};
    unsigned count{};
    Source items[batch_limit];
};
struct Outcome {
    long error{};
    unsigned completed{}, skipped{}, next{};
    Path target, retained;
    bool uncertain{}, metadata_failure{};
};
struct Channel {
    Destinations observed;
    alignas(8) U64 bytes;
    alignas(4) unsigned completed, stop, ready, paused, flushing, planned, scheduled;
    Outcome result;
    Text<32768> details;
    void advance(U64 n) { __atomic_fetch_add(&bytes, n, __ATOMIC_RELAXED); }
    bool cancelled() const {
        while (__atomic_load_n(&paused, __ATOMIC_ACQUIRE) &&
               !__atomic_load_n(&stop, __ATOMIC_ACQUIRE)) {
            if (os::sys(__NR_getppid) == 1) break;
            os::wait(nullptr, 0, 40);
        }
        return __atomic_load_n(&stop, __ATOMIC_ACQUIRE);
    }
};
Name rename_as(View format, const Source &item, unsigned ordinal);
long trash_contents(Request &request);
long preview_rename(const Request &request, Text<32768> &out);
Outcome perform(const Request &request, Channel &progress, View password = {});
View describe(long status);
struct Pending {
    Line id, kind;
    Path source, destination;
};
class Journal {
    os::Fd log, dir;
    long end{};
    bool append(View line);
    bool scan(Pending *operations, unsigned &count);

  public:
    bool open();
    bool inspect(Pending *operations, unsigned &count);
    bool start(Pending &op);
    bool finish(const Pending &op, long code, bool changed);
};
Path trash_folder();
bool original_path(View trashed, Path &original);
long zip_write(int input, const char *name, int stage, Channel &channel, int original = -1);
long zip_read(int input, const char *name, int stage, Channel &channel, View member, View password);
long archive_list(const Source &source, Channel &channel, Text<32768> &dest);
inline size_t archive_suffix(View name) {
    for (auto extension : {View(".zip"), View(".tar"), View(".tar.gz"), View(".tgz")})
        if (name.ends_with(extension)) return extension.size();
    return 0;
}
} // namespace files
