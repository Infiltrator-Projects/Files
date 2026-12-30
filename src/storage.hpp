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
    Append,
    AccessAcl,
    DefaultAcl,
    Tar
};
inline constexpr View verbs[] = {
    "folder",      "new-file", "sparse",       "rename",   "hard-link", "symlink",
    "permissions", "copy",     "move",         "trash",    "restore",   "delete",
    "zip",         "extract",  "batch-rename", "template", "ownership", "archive-copy",
    "archive-add", "acl",      "default-acl",  "tar"};
inline bool acl_op(Op op) { return op == Op::AccessAcl || op == Op::DefaultAcl; }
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
    Path target, retained, additional, source;
    U64 removed{};
    bool published{};
    void retain(const Path &p) {
        if (retained.empty())
            retained = p;
        else
            additional = p;
    }
    bool uncertain{}, metadata_failure{}, portable_failure{};
    long cleanup_error{};
};
struct Channel {
    Destinations observed;
    alignas(8) U64 bytes, total_bytes, removed;
    unsigned known, block_size, read_ahead, sampled_modes, offset, overall;
    alignas(4) unsigned completed, stop, ready, paused, flushing, planned, scheduled;
    Outcome result;
    Text<32768> details;
    void advance(U64 n) {
        auto count = __atomic_load_n(&bytes, __ATOMIC_RELAXED);
        __atomic_store_n(&bytes, infiltratr_u64_add_saturating(count, n), __ATOMIC_RELAXED);
    }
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
struct TrashSelection {
    struct Item {
        Name name;
        os::Info id;
    };
    os::Map storage;
    unsigned count{};
    Item *items() const { return reinterpret_cast<Item *>(storage.p); }
    long collect();
    Outcome empty(Channel &progress) const;
    void reset() {
        storage.release();
        count = 0;
    }
};
long preview_rename(const Request &request, Text<32768> &out);
Outcome perform(const Request &request, Channel &progress, View password = {});
long acl_text(int fd, const os::Info &id, bool defaults, Path &out);
long edit_acl(int fd, const os::Info &s, bool defaults, View text, Outcome &result);
View describe(long status);
Text<32768> failure_report(Op op, const Outcome &result, unsigned planned);
Line progress_report(const Channel &c);
struct Pending {
    Line id, kind;
    Name stage_name() const;
    void recovery(Text<65536> &report) const;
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
    bool finish(const Pending &op, long code, bool changed, const Outcome *result = nullptr);
};
Path trash_folder();
bool original_path(View trashed, Path &original);
long tar_write(int input, const char *name, int stage, Channel &channel);
long zip_write(int input, const char *name, int stage, Channel &channel, int original = -1);
long read_document(int fd, View member, os::Map &document);
long zip_read(int input, const char *name, int stage, Channel &channel, View member, View password);
long archive_list(const Source &source, Channel &channel, Text<32768> &dest);
inline size_t archive_suffix(View name, bool include_aliases = true) {
    for (auto extension :
         {View(".zip"), View(".tar"), View(".tar.gz"), View(".tgz"), View(".tar.xz"), View(".7z"),
          View(".tar.zst"), View(".tar.bz2"), View(".tbz")})
        if (name.ends_with(extension)) return extension.size();
    if (include_aliases)
        for (auto extension : {View(".txz"), View(".tar.zstd"), View(".tzst"), View(".tbz2"),
                               View(".tar.lz4"), View(".tlz4")})
            if (name.ends_with(extension)) return extension.size();
    return 0;
}
} // namespace files
