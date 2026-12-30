// SPDX-License-Identifier: GPL-3.0-or-later
#include "language.hpp"
#include "inspection.hpp"
#include "launch.hpp"
#include <asm/statfs.h>
namespace files {
using namespace os;
namespace {
// FIPS 180-4 SHA-256. Standard big-endian message schedule and round constants.
class Sha256 {
    U32 h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    static constexpr U32 round[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
        0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
        0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
        0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
        0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2};
    static U32 rot(U32 x, unsigned n) { return (x >> n) | (x << (32 - n)); }
    void block(const Byte *input) {
        U32 w[64];
        for (int i = 0; i < 16; i++, input += 4)
            w[i] = (U32(input[0]) << 24) | (U32(input[1]) << 16) | (U32(input[2]) << 8) | input[3];
        for (int i = 16; i < 64; i++) {
            auto x = w[i - 15], y = w[i - 2];
            w[i] = w[i - 16] + (rot(x, 7) ^ rot(x, 18) ^ (x >> 3)) + w[i - 7] +
                   (rot(y, 17) ^ rot(y, 19) ^ (y >> 10));
        }
        U32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], z = h[7];
        for (unsigned i = 0; i < 64; i++) {
            U32 t = z + (rot(e, 6) ^ rot(e, 11) ^ rot(e, 25)) + ((e & f) ^ ((~e) & g)) + round[i] +
                    w[i];
            U32 u = (rot(a, 2) ^ rot(a, 13) ^ rot(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            z = g;
            g = f;
            f = e;
            e = d + t;
            d = c;
            c = b;
            b = a;
            a = t + u;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += z;
    }

  public:
    long sum(int fd, U64 length, Channel &progress, Line &digest) {
        if (length > (~U64(0) >> 3)) return -E2BIG;
        Byte bytes[65536 + 128];
        U64 pos = 0;
        for (;;) {
            if (progress.cancelled()) return -ECANCELED;
            size_t n = size_t(min<U64>(65536, length - pos));
            if (n && !pread(fd, bytes, n, pos)) return -EIO;
            pos += n;
            progress.advance(n);
            if (pos == length) {
                size_t padded = (n + 72) & ~size_t(63);
                bytes[n] = 0x80;
                __builtin_memset(bytes + n + 1, 0, padded - n - 1);
                for (unsigned i = 0; i < 8; ++i)
                    bytes[padded - 1 - i] = Byte((length * 8) >> (8 * i));
                n = padded;
            }
            for (size_t i = 0; i < n; i += 64) block(bytes + i);
            if (pos == length) break;
        }
        for (auto number : h) digest.number(number, 16, 8);
        return 0;
    }
};
struct Totals {
    struct Identity {
        U64 inode;
        bool set;
    };
    static constexpr unsigned capacity = 131072;
    Map visited{capacity * sizeof(Identity)};
    U64 count{}, files{}, dirs{}, logical{}, allocated{}, links{}, mounts{};
    long scan(int fd, U64 dev, Channel &progress, unsigned depth = 0) {
        if (depth > 96 || !visited.p) return -E2BIG;
        Directory dir(openat(fd, ".", O_RDONLY | O_DIRECTORY));
        View name;
        while (dir.next(name)) {
            if (progress.cancelled()) return -ECANCELED;
            if (++count > 100000) return -E2BIG;
            Info s{};
            if (info(dir.fd.n, name.data(), s)) return -ESTALE;
            if (s.st_dev != dev) {
                ++mounts;
                continue;
            }
            if (folder(s)) {
                auto d = openat(dir.fd.n, name.data(), O_DIRECTORY | O_RDONLY);
                Info current{};
                if (!d || !inspect(d.n, current) || !same(current, s)) return -ESTALE;
                ++dirs;
                if (auto rc = scan(d.n, dev, progress, depth + 1)) return rc;
            }
            if (link(s)) ++links;
            if (regular(s)) ++files;
            if (s.st_nlink > 1 && regular(s)) {
                auto table = reinterpret_cast<Identity *>(visited.p);
                auto slot = (s.st_ino * 11400714819323198485ULL) >> 47;
                while (table[slot].set && table[slot].inode != s.st_ino)
                    slot = (slot + 1) % capacity;
                if (table[slot].set) continue;
                table[slot] = {s.st_ino, true};
            }
            U64 bytes = regular(s) ? U64(s.st_size) : 0;
            if (bytes > ~U64(0) - logical || U64(s.st_blocks) > (~U64(0) - allocated) / 512)
                return -EOVERFLOW;
            logical += bytes;
            allocated += U64(s.st_blocks) * 512;
            progress.advance(bytes);
        }
        return dir.error;
    }
};
} // namespace
long examine(const Source &source, Channel &progress, View expected, Report &out) {
    if (!regular(source.id) && !folder(source.id)) return -EINVAL;
    auto fd = os::open(source.path);
    Info current{};
    if (!fd) return fd.n;
    auto fresh = [&]() {
        return inspect(fd.n, current) && stable(source.id, current) &&
               source.id.st_ctime == current.st_ctime &&
               source.id.st_ctime_nsec == current.st_ctime_nsec;
    };
    if (!fresh()) return -ESTALE;
    if (folder(source.id)) {
        if (!expected.empty()) return -EINVAL;
        Totals t;
        if (auto rc = t.scan(fd.n, source.id.st_dev, progress)) return rc;
        out.add(tr("Items          "))
            .number(t.count)
            .add(tr("\nRegular files  "))
            .number(t.files)
            .add(tr("\nSubfolders     "))
            .number(t.dirs)
            .add(tr("\nSymlinks       "))
            .number(t.links)
            .add(tr("\nFile bytes     "))
            .number(t.logical)
            .add(tr("\nAllocated      "))
            .number(t.allocated)
            .add(tr("\nMounts omitted "))
            .number(t.mounts)
            .add(tr("\nHard-linked files counted once. Shared extents may overlap."));
    } else {
        if (!expected.empty() && expected.size() != 64) return -EINVAL;
        Line digest;
        Sha256 sha;
        if (auto rc = sha.sum(fd.n, source.id.st_size, progress, digest)) return rc;
        if (!expected.empty()) {
            for (size_t i = 0; i < 64; i++) {
                if (hex(expected[i]) < 0) return -EINVAL;
                if (lower(expected[i]) != digest.data[i]) return -EBADMSG;
            }
        }
        out.add(digest);
    }
    if (!fresh() || os::stat(source.path, current) || !stable(source.id, current)) return -ESTALE;
    return 0;
}
Dimensions dimensions(const Byte *p, size_t n) {
    auto be16 = [&](size_t i) -> U32 { return (U32(p[i]) << 8) | p[i + 1]; };
    auto le16 = [&](size_t i) -> U32 { return (U32(p[i + 1]) << 8) | p[i]; };
    if (n >= 24 && !__builtin_memcmp(p, "\x89PNG\r\n\x1a\n", 8) &&
        !__builtin_memcmp(p + 12, "IHDR", 4))
        return {(be16(16) << 16) | be16(18), (be16(20) << 16) | be16(22)};
    if (n >= 10 && !__builtin_memcmp(p, "GIF8", 4)) return {le16(6), le16(8)};
    if (n >= 26 && le16(0) == 0x4d42) {
        U32 h = le16(22) | (le16(24) << 16);
        return {le16(18) | (le16(20) << 16), h >> 31 ? 0u - h : h};
    }
    if (n >= 4 && be16(0) == 0xffd8) {
        for (size_t i = 2; i + 4 <= n;) {
            if (p[i++] != 255) break;
            while (i + 3 <= n && p[i] == 255) ++i;
            if (i + 3 > n) break;
            unsigned m = p[i++], len = be16(i);
            if (len < 2 || len > n - i || m == 0xda || m == 0xd9) break;
            if (len >= 8 && m >= 0xc0 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc)
                return {be16(i + 5), be16(i + 3)};
            i += len;
        }
    }
    return {};
}
void describe_attributes(View path, const Info &id, Report &out) {
    out.add("\nURI            ")
        .add(file_uri(path))
        .add(tr("\nAccessed       "))
        .add(timestamp(id.st_atime))
        .add(" UTC")
        .add(tr("\nHard links     "))
        .number(id.st_nlink);
    if (!regular(id) && !folder(id)) return;
    auto f = os::open(path, O_RDONLY | O_NOATIME);
    bool can_sample = bool(f);
    if (!f && (f.n == -EPERM || f.n == -EINVAL)) f = os::open(path);
    Info actual{};
    if (!f || !inspect(f.n, actual) || !stable(actual, id)) {
        out.add(tr("\nAttributes unavailable"));
        return;
    }
    struct statfs fs{};
    if (!sys(__NR_fstatfs, f.n, &fs)) {
        out.add(tr("\nFilesystem     0x"))
            .number(fs.f_type, 16)
            .add((fs.f_flags & 1) ? tr("   Read only") : tr("   Read/write"))
            .add(tr("\nVolume bytes   "))
            .number(infiltratr_u64_multiply_saturating(fs.f_blocks, fs.f_bsize))
            .add(tr("\nAvailable      "))
            .number(infiltratr_u64_multiply_saturating(fs.f_bavail, fs.f_bsize));
    }
    if (regular(id)) {
        out.add(tr("\nMIME (name)    ")).add(mime_type(path));
        FilePolicy policy;
        if (!identify(f.n, Source{Path(path), id}, policy, can_sample)) {
            out.add(tr("\nContent type   "))
                .add(can_sample ? policy.type : View(tr("Not sampled")));
            if (policy.mismatch) out.add(tr("\nType differs from filename"));
            if (policy.origin) out.add(tr("\nOrigin         External or quarantined"));
            out.add(tr("\nOpening        "))
                .add(policy.can_run ? tr("View or explicitly run")
                     : policy.program || policy.origin || policy.unknown ? tr("View only")
                     : policy.automatic() ? tr("Associated application")
                                          : tr("Choose application"));
        }
        Byte header[32768];
        auto n = can_sample ? read(f.n, header, sizeof header) : 0;
        if (n > 0) {
            auto shape = dimensions(header, size_t(n));
            if (shape.width && shape.height)
                out.add(tr("\nImage pixels   "))
                    .number(shape.width)
                    .add(" x ")
                    .number(shape.height);
        }
    }
    for (bool defaults : {false, true}) {
        if (defaults && !folder(id)) continue;
        Path rules;
        auto status = acl_text(f.n, actual, defaults, rules);
        out.add(defaults ? tr("\nDefault ACL    ") : tr("\nACL rules      "))
            .add(status ? tr(describe(status)) : rules.view());
    }
    char keys[8192];
    auto n = sys(__NR_flistxattr, f.n, keys, sizeof keys);
    if (n < 0)
        out.add(tr("\nExtended attributes unavailable"));
    else {
        bool acl = false;
        for (long i = 0; i < n;) {
            View key(keys + i);
            i += long(key.size() + 1);
            if (key == "system.posix_acl_access") acl = true;
            out.add(tr("\nAttribute      ")).add(printable_path(key));
            if (key == "user.xdg.origin.url" || key == "user.xdg.referrer.url") {
                char origin[1024];
                auto size = sys(__NR_fgetxattr, f.n, key.data(), origin, sizeof origin);
                if (size > 0) {
                    View url(origin, size_t(size));
                    auto split = url.find("://");
                    if (split != View::npos &&
                        (url.starts_with("https://") || url.starts_with("http://"))) {
                        auto host = part(url, split + 3);
                        host = part(host, 0, host.find_first_of("/?#"));
                        if (!host.empty() && host.find('@') == host.npos)
                            out.add(tr("\nSource host    ")).add(printable_path(host));
                    }
                }
            }
        }
        out.add(acl ? tr("\nAccess ACL     Extended") : tr("\nAccess ACL     No extended entries"));
    }
}
} // namespace files
