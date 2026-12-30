// SPDX-License-Identifier: GPL-3.0-or-later
#include "catalogue.hpp"
#include <linux/openat2.h>
namespace files {
using namespace os;
namespace {
constexpr U64 limit = 8u << 20;
constexpr unsigned slots = 8192;
struct Slot {
    U64 signature;
    unsigned row;
};
bool fresh(int fd, const Info &expected) {
    Info current{};
    return inspect(fd, current) && stable(current, expected) &&
           current.st_ctime == expected.st_ctime && current.st_ctime_nsec == expected.st_ctime_nsec;
}
struct Comparison {
    Byte a[65536], b[65536];
    // An equality result always requires a complete byte comparison.
    int equal(int left, const Info &x, int right, const Info &y) {
        if (!fresh(left, x) || !fresh(right, y)) return -ESTALE;
        bool identical = x.st_size == y.st_size;
        for (U64 at = 0; identical && at < U64(x.st_size);) {
            auto length = min<U64>(sizeof a, U64(x.st_size) - at);
            if (!pread(left, a, length, at) || !pread(right, b, length, at)) return -EIO;
            identical = !__builtin_memcmp(a, b, length);
            at += length;
        }
        return fresh(left, x) && fresh(right, y) ? int(identical) : -ESTALE;
    }
    // A cheap filter for equal-size groups, never sufficient to report a duplicate.
    bool fingerprint(int fd, const Info &id, U64 &key) {
        if (!fresh(fd, id)) return false;
        key = 14695981039346656037ULL;
        for (U64 at = 0; at < U64(id.st_size);) {
            auto length = min<U64>(sizeof a, U64(id.st_size) - at);
            if (!pread(fd, a, length, at)) return false;
            for (size_t i = 0; i < length; ++i)
                key = (key ^ a[i]) * 1099511628211ULL;
            at += length;
        }
        return fresh(fd, id);
    }
};
} // namespace
int compare(const Source &x, const Source &y, bool interactive) {
    if (!regular(x.id) || !regular(y.id)) return -EINVAL;
    if (interactive && (U64(x.id.st_size) > limit || U64(y.id.st_size) > limit)) return -E2BIG;
    auto a = os::open(x.path), b = os::open(y.path);
    if (!a || !b) return -EACCES;
    Comparison check;
    return check.equal(a.n, x.id, b.n, y.id);
}
void Catalogue::duplicates(int root) {
    if (count < 2) {
        count = 0;
        return;
    }
    Comparison check;
    unsigned ordered[4096];
    Slot table[slots]{};
    if (count > 4096) {
        count = 0;
        error = -E2BIG;
        return;
    }
    Options by_size;
    by_size.sort = Order::Size;
    sort(ordered, count, by_size);
    auto file = [&](unsigned index) {
        open_how how{};
        how.flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW;
        how.resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV;
        return Fd(sys(__NR_openat2, root, name(index).data(), &how, sizeof how));
    };
    U64 remaining = 1ULL << 30;
    for (unsigned i = 0; i < count; ++i) {
        auto index = ordered[i];
        auto &row = rows[index];
        U64 length = U64(row.id.st_size);
        if ((!i || U64(rows[ordered[i - 1]].id.st_size) != length) &&
            (i + 1 == count || U64(rows[ordered[i + 1]].id.st_size) != length))
            continue;
        if (length > limit || length > remaining) {
            ++skipped;
            continue;
        }
        remaining -= length;
        auto fd = file(index);
        U64 key = 0;
        if (!fd || !check.fingerprint(fd.n, row.id, key)) {
            ++skipped;
            continue;
        }
        unsigned pos = unsigned(key ^ length) % slots;
        while (table[pos].row) {
            unsigned previous = table[pos].row - 1;
            auto &candidate = rows[previous];
            if (table[pos].signature == key && U64(candidate.id.st_size) == length) {
                if (same(candidate.id, row.id)) break;
                if (2 * length > remaining) {
                    ++skipped;
                    break;
                }
                remaining -= 2 * length;
                auto earlier = file(previous);
                int result = check.equal(earlier.n, candidate.id, fd.n, row.id);
                if (result < 0) {
                    ++skipped;
                    break;
                }
                if (result) {
                    candidate.marked = row.marked = true;
                    break;
                }
            }
            pos = (pos + 1) % slots;
        }
        if (!table[pos].row) table[pos] = {key, index + 1};
    }
    unsigned matches = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!rows[i].marked) continue;
        if (matches == 500) {
            error = -E2BIG;
            break;
        }
        rows[i].marked = false;
        rows[matches++] = rows[i];
    }
    count = matches;
}
} // namespace files
