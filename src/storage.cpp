// SPDX-License-Identifier: GPL-3.0-or-later
#include "language.hpp"
#include "storage.hpp"
#include "schedule.hpp"
#include "volumes.hpp"
#include <new>
namespace files {
using namespace os;
View describe(long status) {
    switch (-status) {
    case 0:
        return "Completed";
    case EUCLEAN:
        return "Cannot read private exclusions. Search and Recent are disabled";
    case EEXIST:
        return "A destination already exists";
    case ENOENT:
        return "Item no longer exists";
    case ECANCELED:
        return "Cancelled";
    case EPERM:
    case EACCES:
        return "Permission denied";
    case ENOSPC:
        return "There is no space left";
    case ENOTDIR:
        return "Choose a folder";
    case EINVAL:
        return "Invalid name or destination";
    case EKEYEXPIRED:
    case EKEYREVOKED:
    case EKEYREJECTED:
    case ENOKEY:
        return "Authentication failed. Sign in through the desktop credential service.";
    case ECONNREFUSED:
    case ENETUNREACH:
    case EHOSTUNREACH:
    case ENETDOWN:
    case ENOTCONN:
    case ECONNRESET:
    case ETIMEDOUT:
        return "Network location disconnected or timed out";
    case ENOLINK:
        return "Portable device disconnected";
    case ENODEV:
    case ENXIO:
    case ENOMEDIUM:
        return "The device or its media is unavailable";
    case EROFS:
        return "Read-only location";
    case ELOOP:
        return "Cannot follow this symbolic link";
    case EBUSY:
        return "The journal is busy or requires inspection";
    case EXDEV:
        return "Cannot cross a mount here";
    case ENAMETOOLONG:
        return "Name or path exceeds the destination limit";
    case EILSEQ:
        return "The destination cannot represent this name. Choose another spelling";

    case E2BIG:
        return "The operation exceeds its safety limit";
    case EOPNOTSUPP:
    case ENOSYS:
        return "Unsupported operation";
    case EBADMSG:
        return "Invalid or damaged input";
    case ESTALE:
        return "An item changed during the operation";
    case EIO:
        return "Storage I/O or verification failed. Check the device or network and inspect both "
               "locations";
    default:
        return "The operation could not be completed";
    }
}
namespace {
long move(int a, const char *x, int b, const char *y) {
    auto rc = sys(__NR_renameat2, a, x, b, y, 1);
    // Never emulate no-replace with a check followed by plain rename.
    return rc == -ENOSYS ? -EOPNOTSUPP : rc;
}
long discard(int dir, const char *name, U64 volume, unsigned depth = 0, Channel *job = nullptr) {
    if (job && job->cancelled()) return -ECANCELED;
    Info id{};
    long rc = info(dir, name, id);
    if (rc) return rc;
    if (depth > 96 || volume != id.st_dev) return -EXDEV;
    if (folder(id)) {
        Directory list(openat(dir, name, O_DIRECTORY | O_RDONLY));
        Info actual{};
        if (!list.fd || !inspect(list.fd.n, actual) || !same(id, actual)) return -ESTALE;
        View child;
        while (list.next(child))
            if ((rc = discard(list.fd.n, child.data(), volume, depth + 1, job))) return rc;
        if (list.error) return list.error;
    }
    Info final{};
    if (info(dir, name, final) || !same(id, final)) return -ESTALE;
    if (job && job->cancelled()) return -ECANCELED;
    auto removed = sys(__NR_unlinkat, dir, name, folder(id) ? AT_REMOVEDIR : 0);
    if (!removed && job) __atomic_fetch_add(&job->removed, 1, __ATOMIC_RELEASE);
    return removed;
}
// Release only an empty directory whose descriptor still identifies the
// original private workspace. Never recursively clean through its public name.
struct Stage {
    int parent_fd = -1;
    Outcome *outcome{};
    Path location;
    Name name;
    Fd fd;
    Info id{};
    long begin(int root, const Name &stage, View parent_path, Outcome &result) {
        if (stage.empty()) return -EIO;
        auto path = join(parent_path, stage);
        if (path.empty() || join(path, "source").empty()) return -ENAMETOOLONG;
        name = stage;
        outcome = &result;
        location = path;
        parent_fd = root;
        auto rc = sys(__NR_mkdirat, root, name.c(), 0700);
        if (rc) return rc;
        fd = openat(root, name.c(), O_RDONLY | O_DIRECTORY);
        if (!fd || !inspect(fd.n, id) || !owned(id) || (id.st_mode & 077)) {
            fd.reset();
            result.retain(path);
            return -EACCES;
        }
        return 0;
    }
    ~Stage() {
        if (!fd) return;
        Info s{};
        auto rc = info(parent_fd, name.c(), s);
        if (!rc && !same(s, id)) rc = -ESTALE;
        if (!rc) {
            rc = sys(__NR_unlinkat, parent_fd, name.c(), AT_REMOVEDIR);
            if (rc) {
                // A retained child already identifies this workspace. Report an
                // otherwise empty workspace too if removing the directory failed.
                for (auto path : {outcome->retained.view(), outcome->additional.view()})
                    if (!path.empty() && beneath(path, location)) return;
                outcome->retain(location);
            } else {
                do {
                    rc = sys(__NR_fsync, parent_fd);
                } while (rc == -EINTR);
            }
        }
        if (rc) {
            outcome->uncertain = true;
            outcome->cleanup_error = rc;
        }
    }
};
// The amd64 baseline includes SSE2. Compare complete cache lines without
// speculative reads past the end. The last partial line uses the byte-ordered
// primitive, and verification still checks every byte read back from storage.
bool equal_data(const Byte *first, const Byte *second, size_t n) {
    using Block [[gnu::vector_size(16)]] = char;
    while (n >= 64) {
        Block diff{};
        for (unsigned j = 0; j < 64; j += 16) {
            Block x, y;
            __builtin_memcpy(&x, first + j, sizeof x);
            __builtin_memcpy(&y, second + j, sizeof y);
            diff |= x ^ y;
        }
        if (__builtin_ia32_pmovmskb128(diff == Block{}) != 65535) return false;
        first += 64;
        second += 64;
        n -= 64;
    }
    return !n || !__builtin_memcmp(first, second, n);
}
struct Buffers {
    bool contents_only{}, metadata_failure{};
    // Sample verified throughput over neighbouring block sizes on this
    // actual transfer. Re-sample periodically as device load changes.
    static constexpr unsigned minimum = 16384, maximum = 262144;
    Byte a[maximum], b[maximum];
    char names[65536];
    struct LinkRecord {
        Info source{};
        Fd output;
    };
    LinkRecord links[256];
    unsigned saved{};
    void reset_links() {
        while (saved) links[--saved].output.reset();
    }
    // Skip source holes. A clone or a published duplicate is checked
    // independently before treating either region as empty.
    long payload(int from, int to, U64 size, bool verify, Channel &progress) {
        constexpr long clone_ioctl = 0x40049409; // FICLONE on Linux amd64
        bool cloned = !verify && size && sys(__NR_ioctl, to, clone_ioctl, from) == 0;
        if (!verify && !cloned) {
            long rc = sys(__NR_ftruncate, to, size);
            if (rc) return rc;
        }
        bool extents = true;
        U64 until = 0;
        unsigned window = minimum, preferred = minimum, samples = 0;
        unsigned ahead = 0, preferred_ahead = 0;
        bool can_prefetch = true;
        // Overlap kernel writeback of already verified ranges with the next
        // reads. This is a hint only. The final data and metadata fsync and
        // the directory barriers are still required before reporting success.
        constexpr U64 first_batch = 1024 * 1024;
        const U64 batch = size < 32 * first_batch ? 2 * first_batch : 4 * first_batch;
        bool writeback = !cloned && !verify && size >= 16 * first_batch;
        U64 submitted = 0, threshold = first_batch;
        U64 elapsed = 0, best = 0;
        auto ticks = []() {
            Time t{};
            sys(__NR_clock_gettime, 1, &t);
            return U64(t.sec) * 1000000000 + U64(t.nano);
        };
        for (U64 at = 0; at < size;) {
            if (progress.cancelled()) return -ECANCELED;
            if (extents && at == until) {
                auto data = sys(__NR_lseek, from, at, 3);
                if (data == -ENXIO) data = long(size);
                if (data == -EINVAL || data == -EOPNOTSUPP || data == -ENOSYS)
                    extents = false;
                else if (data < 0 || U64(data) < at || U64(data) > size)
                    return -EIO;
                else {
                    if (U64(data) > at) {
                        if (verify || cloned) {
                            auto other = sys(__NR_lseek, to, at, 3);
                            if (other != -ENXIO && (other < 0 || other < data)) extents = false;
                        }
                        if (extents) {
                            if (!verify) progress.advance(U64(data) - at);
                            at = U64(data);
                            // The hint is for newly verified data, never the sparse gap.
                            submitted = at;
                            if (at == size) break;
                        }
                    }
                    if (extents) {
                        auto hole = sys(__NR_lseek, from, at, 4);
                        if (hole <= long(at))
                            extents = false;
                        else
                            until = min(size, U64(hole));
                    }
                }
            }
            auto n = min<U64>(window, (extents ? until : size) - at);
            // Only measure the blocks that feed the window estimator. A
            // background writeback request must not bias a particular size.
            const bool sampling = n == window && samples < 28;
            const auto begin = sampling ? ticks() : 0;
            if (!n) return -EIO;
            // Compare serial reads with one and two blocks of overlapped
            // source I/O. Never request speculative bytes past a known extent.
            auto left = (extents ? until : size) - at - n;
            if (ahead && left && can_prefetch &&
                sys(__NR_readahead, from, at + n, min<U64>(left, ahead * window)) < 0) {
                can_prefetch = false;
                ahead = preferred_ahead = 0;
            }
            if (auto error = infiltratr_pread_full(from, a, n, at)) return -error;
            if (!verify && !cloned) {
                bool zeros = !extents;
                if (zeros)
                    for (U64 i = 0; i < n; ++i)
                        if (a[i]) {
                            zeros = false;
                            break;
                        }
                if (!zeros) {
                    for (U64 off = 0; off < n;) {
                        auto sent = sys(__NR_pwrite64, to, a + off, n - off, at + off);
                        if (sent == -EINTR) continue;
                        if (sent <= 0) return sent ? sent : -EIO;
                        off += U64(sent);
                    }
                }
            }
            if (!pread(to, b, n, at) || !equal_data(a, b, n)) return -EIO;
            at += n;
            if (sampling) elapsed += max<U64>(1, ticks() - begin);
            // Feed the device after the first verified MB, then amortise
            // requests over larger batches while the copy stays in flight.
            if (writeback && at < size && at - submitted >= threshold) {
                constexpr int write_range = 2;
                auto rc = sys(__NR_sync_file_range, to, submitted, at - submitted, write_range);
                if (rc == -EIO || rc == -ENOSPC || rc == -EDQUOT) return rc;
                if (rc < 0) writeback = false;
                submitted = at;
                threshold = batch;
            }
            if (n == window) {
                ++samples;
                // Sample the five bounded block sizes first. Use the best
                // measured size to compare overlap, then keep the best pair.
                if (samples <= 28 && samples % 4 == 0) {
                    auto rate = (U64(window) * 4000000000ULL) / max<U64>(elapsed, 1);
                    if (rate > best) {
                        best = rate;
                        preferred = window;
                        preferred_ahead = ahead;
                    }
                    __atomic_fetch_or(&progress.sampled_modes, 1u << ahead, __ATOMIC_RELAXED);
                    elapsed = 0;
                    window = samples < 20 ? window * 2 : preferred;
                    if (can_prefetch && samples >= 20)
                        ahead = samples == 20 ? 1 : samples == 24 ? 2 : preferred_ahead;
                }
                if (samples == 256) {
                    samples = ahead = preferred_ahead = 0;
                    best = elapsed = 0;
                    window = minimum;
                }
                __atomic_store_n(&progress.read_ahead, ahead, __ATOMIC_RELAXED);
                __atomic_store_n(&progress.block_size, window, __ATOMIC_RELAXED);
            }
            if (!verify) progress.advance(n);
        }
        return 0;
    }
    long metadata(int input, int output, const Info &s) {
        auto length = sys(__NR_flistxattr, input, names, sizeof names);
        if (length < 0 && length != -EOPNOTSUPP) return length;
        if (s.st_mode & 07000) return -EOPNOTSUPP;
        Info created{};
        if (!inspect(output, created)) return -EIO;
        if (created.st_uid != s.st_uid || created.st_gid != s.st_gid) {
            auto rc = sys(__NR_fchown, output, s.st_uid, s.st_gid);
            if (rc) return rc;
        }
        // Inherited ACLs could give the destination wider access than intended.
        const char *inherited[] = {"system.posix_acl_access", "system.posix_acl_default"};
        for (auto key : inherited) {
            if (!folder(s) && View(key) == "system.posix_acl_default") continue;
            if (sys(__NR_fgetxattr, output, key, 0, 0) >= 0 && sys(__NR_fremovexattr, output, key))
                return -EACCES;
        }
        if (sys(__NR_fchmod, output, s.st_mode & 0777)) return -EACCES;
        for (long i = 0; i < length;) {
            const char *key = names + i;
            View k(key);
            i += long(k.size() + 1);
            if (k == "security.capability") return -EOPNOTSUPP;
            long bytes = sys(__NR_fgetxattr, input, key, a, 65536);
            if (bytes < 0) return bytes;
            long rc = sys(__NR_fsetxattr, output, key, a, bytes, 0);
            if (rc) return rc;
            if (sys(__NR_fgetxattr, output, key, b, sizeof b) != bytes ||
                __builtin_memcmp(a, b, size_t(bytes)))
                return -EIO;
        }
        Time times[2] = {{long(s.st_atime), long(s.st_atime_nsec)},
                         {long(s.st_mtime), long(s.st_mtime_nsec)}};
        if (sys(__NR_utimensat, output, 0, times, 0)) return -EIO;
        Info check{};
        if (!inspect(output, check) || check.st_uid != s.st_uid || check.st_gid != s.st_gid ||
            (check.st_mode & 0777) != (s.st_mode & 0777) || check.st_mtime != s.st_mtime ||
            check.st_mtime_nsec != s.st_mtime_nsec)
            return -EIO;
        return 0;
    }
    long tree(int a_dir, const char *src, int b_dir, const char *dest, U64 dev, Channel &progress,
              bool verify = false, unsigned depth = 0) {
        if (progress.cancelled()) return -ECANCELED;
        Info s{}, ident{};
        long rc = info(a_dir, src, s);
        if (rc) return rc;
        if (dev != s.st_dev || depth > 96) return -EXDEV;
        if (link(s)) {
            if (contents_only) return -EOPNOTSUPP;
            auto n = sys(__NR_readlinkat, a_dir, src, a, sizeof(a) - 1);
            if (n < 0 || n >= long(sizeof(a) - 1)) return -EIO;
            a[n] = 0;
            if (!verify && (rc = sys(__NR_symlinkat, a, b_dir, dest))) return rc;
            if (!verify) {
                Time times[2] = {{long(s.st_atime), long(s.st_atime_nsec)},
                                 {long(s.st_mtime), long(s.st_mtime_nsec)}};
                if ((rc = sys(__NR_utimensat, b_dir, dest, times, AT_SYMLINK_NOFOLLOW))) return rc;
                if (info(b_dir, dest, ident)) return -EIO;
                if (ident.st_uid != s.st_uid || ident.st_gid != s.st_gid) {
                    if ((rc = sys(__NR_fchownat, b_dir, dest, s.st_uid, s.st_gid,
                                  AT_SYMLINK_NOFOLLOW)))
                        return rc;
                }
            }
            if (info(a_dir, src, ident) || !stable(s, ident)) return -ESTALE;
            if (sys(__NR_readlinkat, b_dir, dest, b, sizeof b) != n ||
                __builtin_memcmp(a, b, size_t(n)))
                return -EIO;
            return 0;
        }
        if (!folder(s) && !regular(s)) return -EOPNOTSUPP;
        auto from = openat(a_dir, src);
        if (!from) return from.n;
        if (!inspect(from.n, ident) || !stable(ident, s)) return -ESTALE;
        if (!verify && folder(s) && (rc = sys(__NR_mkdirat, b_dir, dest, 0700))) return rc;
        if (!contents_only && !verify && regular(s) && s.st_nlink > 1) {
            for (unsigned i = 0; i < saved; ++i)
                if (same(s, links[i].source)) {
                    const auto &before = links[i].source;
                    if (!stable(s, before) || s.st_ctime != before.st_ctime ||
                        s.st_ctime_nsec != before.st_ctime_nsec)
                        return -ESTALE;
                    Line ref("/proc/self/fd/");
                    ref.number(links[i].output.n);
                    rc = sys(__NR_linkat, AT_FDCWD, ref.c(), b_dir, dest, AT_SYMLINK_FOLLOW);
                    if (!rc) progress.advance(s.st_size);
                    return rc;
                }
            if (saved == 256) return -E2BIG;
        }
        auto to = openat(b_dir, dest,
                         folder(s) ? O_RDONLY | O_DIRECTORY
                         : verify  ? O_RDONLY
                                   : O_CREAT | O_EXCL | O_RDWR);
        if (!to) return to.n;
        if (folder(s)) {
            Directory list(openat(from.n, ".", O_RDONLY | O_DIRECTORY));
            View child;
            while (list.next(child)) {
                if ((rc = tree(from.n, child.data(), to.n, child.data(), dev, progress, verify,
                               depth + 1)))
                    return rc;
            }
            if (list.error) return list.error;
            if (verify) {
                Directory other(openat(to.n, ".", O_RDONLY | O_DIRECTORY));
                while (other.next(child))
                    if (info(from.n, child.data(), ident)) return -ESTALE;
                if (other.error) return other.error;
            }
        } else {
            if ((rc = payload(from.n, to.n, U64(s.st_size), verify, progress))) return rc;
            if (!inspect(to.n, ident) || ident.st_size != s.st_size) return -EIO;
        }
        if (!verify) {
            if (contents_only) {
                // A deliberately limited export can omit source attributes, but
                // must never accidentally expose private data or execute bits.
                if (!inspect(to.n, ident) || !owned(ident) || (ident.st_mode & 07077) ||
                    (regular(s) && (ident.st_mode & 0111)))
                    return -EACCES;
            } else if ((rc = metadata(from.n, to.n, s))) {
                metadata_failure = true;
                return rc;
            }
            __atomic_store_n(&progress.flushing, 1, __ATOMIC_RELEASE);
            bool durable = to.sync();
            __atomic_store_n(&progress.flushing, 0, __ATOMIC_RELEASE);
            if (!durable) return -EIO;
            if (!contents_only && regular(s) && s.st_nlink > 1) {
                links[saved].source = s;
                links[saved++].output = static_cast<Fd &&>(to);
            }
        }
        if (!inspect(from.n, ident) || !stable(s, ident) || s.st_ctime != ident.st_ctime ||
            s.st_ctime_nsec != ident.st_ctime_nsec)
            return -ESTALE;
        return 0;
    }
};
struct Plan {
    Path output;
    Info previous{}, directory_id{};
    bool exists = false, skip = false, spelling = false;
};
bool same_dir(int fd, const Info &id) {
    Info got{};
    return inspect(fd, got) && same(id, got);
}
long check_parent(int fd, const Info &source) {
    // A lexical prefix test cannot detect an aliased destination.
    Fd dir = openat(fd, ".", O_PATH | O_DIRECTORY);
    Info here{}, up{};
    for (unsigned i = 0; i < 1024; i++) {
        if (!inspect(dir.n, here)) return -EIO;
        if (same(here, source)) return -EINVAL;
        dir = openat(dir.n, "..", O_PATH | O_DIRECTORY);
        if (!dir || !inspect(dir.n, up)) return -EACCES;
        if (same(here, up)) return 0;
    }
    return -ELOOP;
}
bool duplicate(Plan *list, unsigned n, View dest) {
    for (unsigned i = 0; i < n; ++i)
        if (!list[i].skip && list[i].output.view() == dest) return true;
    return false;
}
// For create requests the "source" is the parent directory. Starting the
// journal or creating another sibling can change its length and mtime.
// Bind identity, type, mode and ownership and publish with no replacement.
bool matches_request(Op op, const Info &expected, const Info &actual) {
    if (op == Op::Owner || acl_op(op))
        return stable(expected, actual) && expected.st_uid == actual.st_uid &&
               expected.st_gid == actual.st_gid && expected.st_ctime == actual.st_ctime &&
               expected.st_ctime_nsec == actual.st_ctime_nsec;
    if (!creating(op)) return stable(expected, actual);
    return folder(actual) && same(expected, actual) && expected.st_mode == actual.st_mode &&
           expected.st_uid == actual.st_uid && expected.st_gid == actual.st_gid;
}
long plan_all(const Request &r, Plan *plans, Channel &progress, Outcome *evidence = nullptr) {
    if (!r.count || r.count > batch_limit) return -EINVAL;
    for (unsigned i = 0; i < r.count; i++) {
        if (progress.cancelled()) return -ECANCELED;
        auto &s = r.items[i];
        if (evidence) {
            evidence->source = s.path;
            evidence->target = r.destination;
        }
        auto &p = plans[i];
        p = {};
        Info observed{};
        if (!s.path.good || (s.path.view() != "/" && !leaf(base(s.path))) ||
            os::stat(s.path, observed) || !matches_request(r.op, s.id, observed))
            return -ESTALE;
        for (unsigned j = 0; j < i; j++)
            if (beneath(s.path, r.items[j].path) || beneath(r.items[j].path, s.path))
                return -EINVAL;
        View name = base(s.path);
        switch (r.op) {
        case Op::Copy:
        case Op::Move:
            p.output = join(r.destination, name);
            break;
        case Op::Trash: {
            if (beneath(s.path, parent(trash_folder()))) return -EINVAL;
            auto dir = trash_folder();
            if (!private_dir(dir) || !private_dir(join(parent(dir), "info"))) return -EACCES;
            Name n;
            size_t cut = min<size_t>(210, name.size());
            while (cut && cut < name.size() && (Byte(name[cut]) & 192) == 128) --cut;
            n.number(random(), 16).ch('-').add(part(name, 0, cut));
            p.output = join(dir, n);
            break;
        }
        case Op::Batch: {
            auto target = rename_as(r.destination, s, i + 1);
            if (!leaf(target)) return -EINVAL;
            p.output = join(parent(s.path), target);
            if (s.path.view() == p.output.view()) p.skip = true;
            break;
        }
        case Op::Template:
            if (!regular(s.id)) return -EINVAL;
            p.output = r.destination;
            break;
        case Op::Restore:
            if (!original_path(s.path, p.output)) return -EBADMSG;
            break;
        case Op::Delete:
        case Op::AccessAcl:
        case Op::DefaultAcl:
        case Op::Owner:
        case Op::Mode:
            p.output = s.path;
            break;
        case Op::Tar:
        case Op::Zip: {
            Name n(name);
            n.add(r.op == Op::Zip ? ".zip" : ".tar");
            p.output = join(r.destination, n);
            break;
        }
        case Op::Member:
            if (r.member.empty() || r.count != 1) return -EINVAL;
            p.output = join(r.destination, base(r.member));
            break;
        case Op::Extract: {
            // Keep the original folder naming contract. Beside the archive itself,
            // strip the extra recognised suffixes to avoid targeting the input.
            bool beside = r.destination.view() == parent(s.path);
            size_t suffix = archive_suffix(name, beside);
            auto stem = suffix == name.size() ? name : part(name, 0, name.size() - suffix);
            p.output = join(r.destination, stem);
            break;
        }
        default:
            p.output = r.destination;
            break;
        }
        if (p.skip) continue;
        if (evidence) evidence->target = p.output;
        if (p.output.empty() || p.output.data[0] != '/' || !leaf(base(p.output))) return -EINVAL;
        auto dir = directory(parent(p.output));
        if (!dir) return dir.n;
        if (!inspect(dir.n, p.directory_id)) return -EIO;
        if (r.op != Op::Owner && r.op != Op::Mode && !acl_op(r.op)) {
            auto access = sys(__NR_faccessat2, dir.n, ".", 3, AT_EACCESS);
            if (access && access != -ENOSYS) return access;
        }
        if (creating(r.op) && !matches_request(r.op, s.id, p.directory_id)) return -ESTALE;
        if ((r.op == Op::Copy || r.op == Op::Move || r.op == Op::SymLink) && r.bound &&
            !same(r.directory, p.directory_id))
            return -ESTALE;
        if (r.op == Op::Owner || r.op == Op::Mode || acl_op(r.op) || r.op == Op::Delete) continue;
        if (folder(s.id) &&
            (r.op == Op::Copy || r.op == Op::Move || r.op == Op::Rename || r.op == Op::Trash ||
             r.op == Op::Zip || r.op == Op::Tar || r.op == Op::Append || r.op == Op::Restore)) {
            if (auto e = check_parent(dir.n, s.id)) return e;
        }
        long rc = os::stat(p.output, p.previous);
        if (rc && rc != -ENOENT) return rc;
        if (r.op == Op::Append) {
            if (rc) return rc;
            if (r.count != 1 || !regular(p.previous) || p.previous.st_nlink != 1 ||
                !owned(p.previous) || !p.output.view().ends_with(".zip") || same(p.previous, s.id))
                return -EINVAL;
            if (r.bound &&
                (!stable(r.directory, p.previous) || r.directory.st_ctime != p.previous.st_ctime ||
                 r.directory.st_ctime_nsec != p.previous.st_ctime_nsec))
                return -ESTALE;
            p.exists = true;
            continue;
        }
        if (r.conflict == Conflict::Replace && r.confirmed.conflicts) {
            const auto &old = r.confirmed.entries[i];
            if (!same(r.confirmed.directory, p.directory_id) || r.confirmed.present[i] != (!rc) ||
                (!rc && (!stable(old, p.previous) || old.st_ctime != p.previous.st_ctime ||
                         old.st_ctime_nsec != p.previous.st_ctime_nsec)))
                return -ESTALE;
        }
        // A case-folding filesystem can resolve both spellings to a single
        // directory entry. A second directory entry (hard link) is a collision.
        if (!rc && (r.op == Op::Rename || r.op == Op::Batch) && same(s.id, p.previous) &&
            s.path.view() != p.output.view() && parent(s.path) == parent(p.output)) {
            Directory entries(openat(dir.n, ".", O_RDONLY | O_DIRECTORY));
            bool old = false, other = false;
            View listed;
            while (entries.next(listed)) {
                if (progress.cancelled()) return -ECANCELED;
                old |= listed == name;
                other |= listed == base(p.output);
            }
            if (entries.error) return entries.error;
            if (old && !other && !duplicate(plans, i, p.output)) {
                p.spelling = true;
                continue;
            }
        }
        bool repeated = duplicate(plans, i, p.output);
        if (!rc || repeated) {
            if (r.conflict == Conflict::Ask) {
                if (r.op != Op::Copy && r.op != Op::Move && r.op != Op::Restore) return -EEXIST;
                auto &seen = progress.observed;
                if (r.op != Op::Restore && seen.conflicts && !same(seen.directory, p.directory_id))
                    return -ESTALE;
                seen.directory = p.directory_id;
                seen.present[i] = !rc;
                seen.entries[i] = p.previous;
                ++seen.conflicts;
                continue;
            }
            if (r.conflict == Conflict::Skip) {
                p.skip = true;
                continue;
            }
            if (r.conflict == Conflict::Replace) {
                if (repeated || !(r.op == Op::Copy || r.op == Op::Move)) return -EEXIST;
                for (unsigned j = 0; j < r.count; j++) {
                    if (same(p.previous, r.items[j].id) || beneath(r.items[j].path, p.output))
                        return -EINVAL;
                    if (folder(p.previous)) {
                        auto source_parent = directory(parent(r.items[j].path));
                        if (!source_parent || check_parent(source_parent.n, p.previous))
                            return -EINVAL;
                    }
                }
                p.exists = true;
            } else {
                Name original(base(p.output));
                View v = original;
                auto dot = v.rfind('.');
                if (dot == v.npos || !dot || folder(s.id)) dot = v.size();
                Path parent_dir(parent(p.output));
                for (unsigned index = 1; index <= 10000; index++) {
                    Name candidate(part(v, 0, dot));
                    candidate.add(" (copy");
                    if (index > 1) candidate.ch(' ').number(index);
                    candidate.ch(')').add(part(v, dot));
                    p.output = join(parent_dir, candidate);
                    if (!p.output.good) return -ENAMETOOLONG;
                    rc = os::stat(p.output, observed);
                    if (rc == -ENOENT && !duplicate(plans, i, p.output)) break;
                    if (rc && rc != -ENOENT) return rc;
                    if (index == 10000) return -EEXIST;
                }
            }
        }
    }
    return progress.observed.conflicts ? -EEXIST : 0;
}
// An existing destination directory keeps its identity and metadata.
// Only absent subtrees become publications. Colliding leaves are rejected
// before the first publication, including links to directories.
long merge_tree(const Source &source, View destination, const Info &to, Request &items, Plan *plans,
                Channel &job, unsigned depth) {
    if (depth >= 64) return -ELOOP;
    Directory inputs(directory(source.path));
    auto outputs = directory(destination);
    if (!inputs.fd || !outputs) return -EACCES;
    if (!same_dir(inputs.fd.n, source.id) || !same_dir(outputs.n, to)) return -ESTALE;
    View child;
    while (inputs.next(child)) {
        if (job.cancelled()) return -ECANCELED;
        Name name(child);
        Source next;
        next.path = join(source.path, name);
        auto target = join(destination, name);
        if (next.path.empty() || target.empty()) return -ENAMETOOLONG;
        Info other{};
        if (info(inputs.fd.n, name.c(), next.id)) return -ESTALE;
        if (next.id.st_dev != source.id.st_dev) return -EXDEV;
        long rc = info(outputs.n, name.c(), other);
        if (!rc) {
            if (!(folder(next.id) && folder(other))) return -EEXIST;
            if (to.st_dev != other.st_dev) return -EXDEV;
            rc = merge_tree(next, target, other, items, plans, job, depth + 1);
            if (rc) return rc;
        } else {
            if (rc != -ENOENT) return rc;
            if (items.count >= batch_limit) return -E2BIG;
            auto &p = plans[items.count];
            p = {};
            p.directory_id = to;
            p.output = target;
            items.items[items.count++] = next;
        }
    }
    Info end{};
    if (inputs.error) return inputs.error;
    return inspect(inputs.fd.n, end) && stable(end, source.id) && inspect(outputs.n, end) &&
                   stable(end, to)
               ? 0
               : -ESTALE;
}
long plan_merge(const Request &r, Request &items, Plan *plans, Channel &job) {
    if (r.op != Op::Copy || r.count != 1 || !folder(r.items[0].id)) return -EINVAL;
    auto &s = r.items[0];
    Info before{}, to{};
    auto destination = join(r.destination, base(s.path));
    auto from = directory(s.path), out = directory(destination);
    if (!from || !out || !inspect(from.n, before) || !stable(before, s.id) || !inspect(out.n, to))
        return -ESTALE;
    if (r.bound && !same_dir(directory(r.destination).n, r.directory)) return -ESTALE;
    if (r.confirmed.conflicts && (!r.confirmed.present[0] || !stable(to, r.confirmed.entries[0]) ||
                                  !same_dir(directory(r.destination).n, r.confirmed.directory)))
        return -ESTALE;
    if (check_parent(out.n, before) || check_parent(from.n, to)) return -EINVAL;
    items.op = Op::Copy;
    return merge_tree(s, destination, to, items, plans, job, 0);
}
Path trash_info(View path) {
    Name n(base(path));
    n.add(".trashinfo");
    return join(join(parent(parent(path)), "info"), n);
}
long forget(View path, Outcome &result, const Info *expected = nullptr) {
    auto sidecar = trash_info(path);
    if (sidecar.empty()) return -ENAMETOOLONG;
    auto dir = directory(parent(sidecar));
    if (!dir && dir.n == -ENOENT) return 0;
    Name leafname(base(sidecar));
    Info id{};
    auto rc = dir ? info(dir.n, leafname.c(), id) : long(dir.n);
    if (rc == -ENOENT) return 0;
    if (!rc && (!regular(id) || (expected && !same(id, *expected)))) rc = -ESTALE;
    if (!rc) rc = sys(__NR_unlinkat, dir.n, leafname.c(), 0);
    if (rc && rc != -ENOENT) {
        result.retain(sidecar);
        return rc;
    }
    if (!dir.sync()) {
        result.uncertain = true;
        return -EIO;
    }
    return 0;
}
struct Receipt {
    View trash;
    Outcome &result;
    Info id{};
    ~Receipt() {
        if (id.st_ino && !result.published) forget(trash, result, &id);
    }
    bool remember(View old) {
        auto info_path = trash_info(trash);
        auto out = os::open(info_path, O_CREAT | O_EXCL | O_WRONLY);
        if (!out) return false;
        if (!inspect(out.n, id)) {
            result.retain(info_path);
            return false;
        }
        Text<16384> contents;
        contents.add("[Trash Info]\nPath=");
        for (char c : old) {
            if ((lower(c) >= 'a' && lower(c) <= 'z') || digit(c) ||
                View("/-._~").find(c) != View::npos)
                contents.ch(c);
            else
                contents.ch('%').number(Byte(c), 16, 2);
        }
        U64 seconds = now(0) / 1000;
        auto date = timestamp(seconds);
        if (date.used != 16) return false;
        date.data[10] = 'T';
        contents.add("\nDeletionDate=").add(date).ch(':').number(seconds % 60, 10, 2).ch('\n');
        auto dir = directory(parent(info_path));
        return out && contents.good && write(out.n, contents.c(), contents.used) && out.sync() &&
               dir.sync();
    }
};
long perform_one(const Source &s, const Plan &p, const Request &r, Channel &progress,
                 Outcome &result, Buffers &buffer, View password, const Name &stage) {
    bool create = creating(r.op);
    auto in = directory(create ? s.path.view() : parent(s.path));
    auto out = directory(parent(p.output));
    Name old(create || s.path.view() == "/" ? View(".") : base(s.path)), next(base(p.output));
    Info current{};
    if (!in || !out || !same_dir(out.n, p.directory_id) || info(in.n, old.c(), current) ||
        !matches_request(r.op, s.id, current))
        return -ESTALE;
    if (progress.cancelled()) return -ECANCELED;
    long rc = 0;
    if (acl_op(r.op)) {
        if (r.count != 1 || (!regular(s.id) && !folder(s.id))) return -EINVAL;
        auto held = openat(in.n, old.c());
        if (!held) return held.n;
        if (auto e = edit_acl(held.n, s.id, r.op == Op::DefaultAcl, r.member, result)) return e;
        if (info(in.n, old.c(), current) || !same(current, s.id)) {
            result.uncertain = true;
            return -ESTALE;
        }
        return 0;
    }
    if (r.op == Op::Owner) {
        unsigned uid = unsigned(r.parameter >> 32), gid = unsigned(r.parameter);
        if (uid == 0xffffffffu || gid == 0xffffffffu || r.count != 1 ||
            (!regular(s.id) && !folder(s.id)) || (s.id.st_mode & 07000))
            return -EINVAL;
        // No implicit escalation. Bind the request to an open node, let the
        // kernel enforce caller authority and verify both IDs before success.
        if (sys(__NR_geteuid) != sys(__NR_getuid) || sys(__NR_getegid) != sys(__NR_getgid))
            return -EPERM;
        auto held = openat(in.n, old.c(), O_PATH);
        if (!held || !inspect(held.n, current) || !matches_request(r.op, s.id, current))
            return -ESTALE;
        auto sync_file = openat(in.n, old.c());
        if (sync_file && !same_dir(sync_file.n, s.id)) return -ESTALE;
        if (current.st_uid != uid || current.st_gid != gid) {
            rc = sys(__NR_fchownat, held.n, "", uid, gid, AT_EMPTY_PATH | AT_SYMLINK_NOFOLLOW);
            if (rc) return rc;
            if (sync_file ? !sync_file.sync() : !in.sync()) return -EIO;
        }
        if (info(in.n, old.c(), current) || !same(current, s.id)) return -ESTALE;
        return current.st_uid == uid && current.st_gid == gid ? 0 : -EIO;
    }
    if (r.op == Op::Mode) {
        auto h = openat(in.n, old.c(), O_PATH);
        if (r.parameter > 0777 || !(regular(s.id) || folder(s.id)) || (s.id.st_mode & 07000))
            return -EINVAL;
        if (!same_dir(h.n, s.id)) return -ESTALE;
        Line held("/proc/self/fd/");
        held.number(h.n);
        long acl = sys(__NR_getxattr, held.c(), "system.posix_acl_access", 0, 0);
        if (acl >= 0) return -EOPNOTSUPP;
        if (acl != -ENODATA && acl != -EOPNOTSUPP) return acl;
        auto actual = openat(in.n, old.c());
        if (actual && !same_dir(actual.n, s.id)) return -ESTALE;
        rc = sys(__NR_fchmodat2, h.n, "", r.parameter, AT_EMPTY_PATH);
        if (rc) return rc;
        if (actual && !actual.sync()) return -EIO;
        if (!actual && !in.sync()) return -EIO;
        return inspect(h.n, current) && (current.st_mode & 0777) == r.parameter ? 0 : -EIO;
    }
    if (r.op == Op::Delete) {
        Stage q;
        if ((rc = q.begin(in.n, stage, parent(s.path), result))) return rc;
        if ((rc = move(in.n, old.c(), q.fd.n, "old"))) return rc;
        result.retained = join(join(parent(s.path), q.name), "old");
        if (info(q.fd.n, "old", current) || !same(current, s.id)) {
            if (!move(q.fd.n, "old", in.n, old.c())) result.retained.reset();
            return -ESTALE;
        }
        if (!q.fd.sync() || !in.sync()) return -EIO;
        auto baseline = __atomic_load_n(&progress.removed, __ATOMIC_RELAXED);
        rc = discard(q.fd.n, "old", s.id.st_dev, 0, &progress);
        result.removed = __atomic_load_n(&progress.removed, __ATOMIC_ACQUIRE);
        if (rc) {
            // An untouched selection can be restored. Never return a partially
            // deleted tree under the original name as if it were complete.
            if (result.removed == baseline && !move(q.fd.n, "old", in.n, old.c())) {
                result.retained.reset();
                if (!in.sync() || !q.fd.sync()) result.uncertain = true;
            }
            return rc;
        }
        result.retained.reset();
        if (parent(s.path) == trash_folder().view())
            if (auto e = forget(s.path, result)) return e;
        return q.fd.sync() ? 0 : -EIO;
    }
    Stage q;
    if ((rc = q.begin(out.n, stage, parent(p.output), result))) return rc;
    if (p.spelling) {
        if ((rc = move(in.n, old.c(), q.fd.n, "old"))) return rc;
        result.retained = join(join(parent(s.path), q.name), "old");
        if (info(q.fd.n, "old", current) || !stable(current, s.id) || !q.fd.sync() || !in.sync())
            rc = -ESTALE;
        if (!rc && progress.cancelled()) rc = -ECANCELED;
        if (!rc) rc = move(q.fd.n, "old", out.n, next.c());
        if (rc) {
            if (!move(q.fd.n, "old", in.n, old.c())) result.retained.reset();
            if (!in.sync() || !q.fd.sync()) result.uncertain = true;
            return rc;
        }
        result.retained.reset();
        result.published = true;
        if (!out.sync() || !q.fd.sync() || info(out.n, next.c(), current) || !same(current, s.id)) {
            result.uncertain = true;
            return -EIO;
        }
        return 0;
    }
    bool relocating =
        r.op == Op::Move || r.op == Op::Rename || r.op == Op::Trash || r.op == Op::Restore;
    relocating |= r.op == Op::Batch;
    bool direct = relocating && s.id.st_dev == p.directory_id.st_dev;
    auto prepare = [&]() -> long {
        if (direct) return 0;
        switch (r.op) {
        case Op::Folder:
            return sys(__NR_mkdirat, q.fd.n, "new", 0755);
        case Op::Sparse:
        case Op::Empty: {
            if (r.parameter > (1ULL << 40)) return -E2BIG;
            auto f = openat(q.fd.n, "new", O_CREAT | O_EXCL | O_WRONLY);
            if (!f) return f.n;
            if (sys(__NR_ftruncate, f.n, r.parameter) || !f.sync()) return -EIO;
            return 0;
        }
        case Op::HardLink: {
            if (!regular(s.id)) return -EINVAL;
            auto held = openat(in.n, old.c(), O_PATH);
            if (!same_dir(held.n, s.id)) return -ESTALE;
            Line path("/proc/self/fd/");
            path.number(held.n);
            return sys(__NR_linkat, AT_FDCWD, path.c(), q.fd.n, "new", AT_SYMLINK_FOLLOW);
        }
        case Op::SymLink:
            return sys(__NR_symlinkat, parent(s.path) == parent(p.output) ? old.c() : s.path.c(),
                       q.fd.n, "new");
        case Op::Tar:
            return tar_write(in.n, old.c(), q.fd.n, progress);
        case Op::Zip:
            return zip_write(in.n, old.c(), q.fd.n, progress);
        case Op::Append: {
            auto original = openat(out.n, next.c(), O_RDWR);
            Info old_id{};
            if (!original) return original.n;
            if (!inspect(original.n, old_id) || !stable(old_id, p.previous)) return -ESTALE;
            if (auto e = zip_write(in.n, old.c(), q.fd.n, progress, original.n)) return e;
            auto created = openat(q.fd.n, "new", O_RDWR);
            Info new_id{};
            if (!created || !inspect(created.n, new_id)) return -EIO;
            old_id.st_mtime = new_id.st_mtime;
            old_id.st_mtime_nsec = new_id.st_mtime_nsec;
            if (auto e = buffer.metadata(original.n, created.n, old_id)) return e;
            return created.sync() ? 0 : -EIO;
        }
        case Op::Member:
        case Op::Extract:
            return zip_read(in.n, old.c(), q.fd.n, progress,
                            r.op == Op::Member ? r.member.view() : View{}, password);
        default:
            return buffer.tree(in.n, old.c(), q.fd.n, "new", s.id.st_dev, progress);
        }
    };
    rc = prepare();
    auto cleanup = [&] {
        if (!direct) {
            long err = discard(q.fd.n, "new", p.directory_id.st_dev);
            if (err && err != -ENOENT) result.retain(join(join(parent(p.output), q.name), "new"));
        }
    };
    Info ready = s.id;
    if (!rc && !direct) rc = info(q.fd.n, "new", ready);
    if (!rc && progress.cancelled()) rc = -ECANCELED;
    if (!rc && (!q.fd.sync() || info(in.n, old.c(), current) || !same(current, s.id) ||
                (create && !matches_request(r.op, s.id, current)) ||
                ((r.op == Op::Zip || r.op == Op::Tar || r.op == Op::Member || r.op == Op::Append ||
                  r.op == Op::Extract) &&
                 !stable(current, s.id)) ||
                !same_dir(directory(parent(p.output)).n, p.directory_id)))
        rc = -ESTALE;
    if (rc) {
        cleanup();
        return rc;
    }
    Receipt receipt{p.output, result};
    if (r.op == Op::Trash && !receipt.remember(s.path)) {
        cleanup();
        return -EIO;
    }
    if (p.exists) {
        if (info(out.n, next.c(), current) || !stable(p.previous, current) ||
            current.st_ctime != p.previous.st_ctime ||
            current.st_ctime_nsec != p.previous.st_ctime_nsec) {
            cleanup();
            return -ESTALE;
        }
        if ((rc = move(out.n, next.c(), q.fd.n, "old"))) {
            cleanup();
            return rc;
        }
        result.retained = join(join(parent(p.output), q.name), "old");
        if (info(q.fd.n, "old", current) || !stable(current, p.previous) || !q.fd.sync() ||
            !out.sync())
            rc = -ESTALE;
    }
    if (!rc)
        rc = direct ? move(in.n, old.c(), out.n, next.c()) : move(q.fd.n, "new", out.n, next.c());
    if (rc) {
        if (p.exists && !move(q.fd.n, "old", out.n, next.c())) result.retained.reset();
        cleanup();
        return rc;
    }
    result.published = true;
    result.uncertain = true;
    if (!out.sync() || !q.fd.sync() || (direct && !in.sync()) || info(out.n, next.c(), current) ||
        !same(current, ready))
        return -EIO;
    if (relocating && !direct) {
        Stage retired;
        if ((rc = retired.begin(in.n, stage, parent(s.path), result))) return rc;
        if ((rc = move(in.n, old.c(), retired.fd.n, "source"))) return rc;
        if (info(retired.fd.n, "source", current) || !stable(current, s.id) || !retired.fd.sync() ||
            !in.sync())
            rc = -ESTALE;
        if (!rc)
            rc = buffer.tree(retired.fd.n, "source", out.n, next.c(), s.id.st_dev, progress, true);
        if (!rc && (info(out.n, next.c(), current) || !same(current, ready) ||
                    !same_dir(directory(parent(p.output)).n, p.directory_id)))
            rc = -ESTALE;
        if (rc) {
            if (move(retired.fd.n, "source", in.n, old.c()))
                result.retain(join(join(parent(s.path), retired.name), "source"));
            return rc;
        }
        if ((rc = discard(retired.fd.n, "source", s.id.st_dev))) {
            result.retain(join(join(parent(s.path), retired.name), "source"));
            return rc;
        }
        if (!retired.fd.sync()) return -EIO;
    }
    if (p.exists) {
        if ((rc = discard(q.fd.n, "old", p.directory_id.st_dev))) return rc;
        result.retained.reset();
    }
    if (r.op == Op::Restore)
        if (auto e = forget(s.path, result)) return e;
    result.uncertain = false;
    return 0;
}
} // namespace
Path trash_folder() {
    Path dir = data_home();
    return join(join(dir, "Trash"), "files");
}
bool original_path(View item, Path &out) {
    if (parent(item) != trash_folder().view()) return false;
    auto f = os::open(trash_info(item));
    Info s{};
    if (!f || !inspect(f.n, s) || !regular(s) || !owned(s)) return false;
    char buf[16384];
    long n = read(f.n, buf, sizeof buf);
    if (n <= 0) return false;
    View remain(buf, size_t(n));
    if (field(remain, '\n') != "[Trash Info]") return false;
    View path = field(remain, '\n');
    if (!path.starts_with("Path=") || !decode(out, part(path, 5)) || !out.view().starts_with('/'))
        return false;
    return out.view() == resolve("/", out).view() && !beneath(out, parent(trash_folder()));
}
long preview_rename(const Request &request, Text<32768> &out) {
    if (request.op != Op::Batch) return -EINVAL;
    Map storage(sizeof(Plan) * batch_limit);
    if (!storage.p) return -ENOMEM;
    auto plans = reinterpret_cast<Plan *>(storage.p);
    Channel channel{};
    if (auto rc = plan_all(request, plans, channel)) return rc;
    out.reset();
    for (unsigned i = 0; i < request.count; ++i) {
        encode(out, base(request.items[i].path));
        out.add(plans[i].skip ? tr("   unchanged   ") : "   ->   ");
        encode(out, base(plans[i].output));
        out.ch('\n');
        if (!out.good) return -E2BIG;
    }
    return 0;
}
Outcome perform(const Request &input, Channel &progress, View password) {
    Outcome result;
    if (input.count) result.source = input.items[0].path;
    result.target = input.destination;
    if (input.contents_only && (input.op != Op::Copy || input.conflict == Conflict::Replace ||
                                input.conflict == Conflict::Merge)) {
        result.error = -EINVAL;
        return result;
    }
    Journal journal;
    Map memory(sizeof(Plan) * batch_limit);
    if (!memory.p) {
        result.error = -ENOMEM;
        return result;
    }
    auto plans = reinterpret_cast<Plan *>(memory.p);
    Map expanded;
    const Request *selected = &input;
    if (input.conflict == Conflict::Merge) {
        if (!expanded.get(sizeof(Request))) {
            result.error = -ENOMEM;
            return result;
        }
        auto &items = *::new (expanded.p) Request{};
        result.error = plan_merge(input, items, plans, progress);
        selected = &items;
    } else
        result.error = plan_all(input, plans, progress, &result);
    const Request &request = *selected;
    __atomic_store_n(&progress.planned, progress.overall ? progress.overall : request.count,
                     __ATOMIC_RELEASE);
    if (result.error) return result;
    DeviceSchedule schedule;
    U64 total{};
    bool known = request.op == Op::Copy || request.op == Op::Template || request.op == Op::Move;
    for (unsigned i = 0; i < request.count; ++i) {
        if (plans[i].skip) continue;
        const auto &id = request.items[i].id;
        if (!regular(id) || id.st_size < 0)
            known = false;
        else if (known && (request.op != Op::Move || id.st_dev != plans[i].directory_id.st_dev)) {
            if (!infiltratr_u64_add_checked(total, id.st_size, &total)) known = false;
        }
        if ((request.items[i].id.st_ino && !schedule.add(request.items[i].id.st_dev)) ||
            (plans[i].directory_id.st_ino && !schedule.add(plans[i].directory_id.st_dev))) {
            result.error = -E2BIG;
            return result;
        }
    }
    if (known) {
        __atomic_store_n(&progress.total_bytes, total, __ATOMIC_RELEASE);
        __atomic_store_n(&progress.known, 1, __ATOMIC_RELEASE);
    }
    if ((result.error = schedule.claim(progress))) return result;
    if (!journal.open()) {
        result.error = -EBUSY;
        return result;
    }
    Buffers buffer;
    buffer.contents_only = request.contents_only;
    for (unsigned index = 0; index < request.count; index++) {
        result.next = index;
        result.published = false;
        result.source = request.items[index].path;
        result.target = plans[index].output;
        const auto &p = plans[index];
        if (p.skip) {
            ++result.skipped;
            __atomic_store_n(&progress.completed,
                             progress.offset + result.completed + result.skipped, __ATOMIC_RELEASE);
            continue;
        }
        if (progress.cancelled()) {
            result.error = -ECANCELED;
            break;
        }
        result.target = p.output;
        Pending intent;
        intent.kind.assign(request.contents_only ? View("copy-contents")
                                                 : verbs[unsigned(request.op)]);
        intent.source = request.items[index].path;
        intent.destination = p.output;
        if (!journal.start(intent)) {
            result.error = -EBUSY;
            break;
        }
        buffer.reset_links();
        result.error = perform_one(request.items[index], p, request, progress, result, buffer,
                                   password, intent.stage_name());
        if (!result.error && result.cleanup_error) result.error = result.cleanup_error;
        if (result.error == -ENODEV || result.error == -ENOTCONN || result.error == -ECONNRESET ||
            result.error == -ESHUTDOWN || result.error == -ENXIO || result.error == -EIO ||
            result.error == -ESTALE) {
            Map memory_for_volumes(sizeof(Volumes));
            if (memory_for_volumes.p) {
                auto &volumes = *::new (memory_for_volumes.p) Volumes{};
                if (volumes.scan() && (volumes.portable_path(result.source) ||
                                       volumes.portable_path(result.target))) {
                    result.portable_failure = true;
                    if (result.error != -EIO && result.error != -ESTALE) result.error = -ENOLINK;
                }
                volumes.~Volumes();
            }
        }
        result.metadata_failure = buffer.metadata_failure;
        if (!result.error) ++result.completed;
        __atomic_store_n(&progress.completed, progress.offset + result.completed + result.skipped,
                         __ATOMIC_RELEASE);
        if (!journal.finish(intent, result.error,
                            !result.error || result.uncertain || !result.retained.empty(),
                            &result)) {
            result.uncertain = true;
            result.error = -EIO;
        }
        if (result.error) break;
    }
    return result;
}
} // namespace files
