// SPDX-License-Identifier: GPL-3.0-or-later
#include "privacy.hpp"
namespace files {
using namespace os;
namespace {
Path config() {
    Path root = config_home();
    return join(join(root, "infiltrator"), "files");
}
constexpr auto filename = "search-private.ini";
bool unchanged(const Info &x, const Info &y) {
    return stable(x, y) && x.st_ctime == y.st_ctime && x.st_ctime_nsec == y.st_ctime_nsec;
}
} // namespace
Privacy::Privacy() { valid = load(); }
bool Privacy::load() {
    auto path = join(config(), filename);
    if (path.empty()) return false;
    auto fd = os::open(path);
    if (fd.n == -ENOENT) return true;
    if (!fd || !inspect(fd.n, previous) || !regular(previous) || !owned(previous) ||
        previous.st_nlink != 1 || previous.st_size <= 0 || previous.st_size > 1048576)
        return false;
    exists = true;
    Map bytes(size_t(previous.st_size));
    Info after{};
    if (!bytes.p || !pread(fd.n, bytes.p, bytes.size, 0) || !inspect(fd.n, after) ||
        !unchanged(after, previous))
        return false;
    View lines(reinterpret_cast<char *>(bytes.p), bytes.size);
    if (!valid_utf8(lines) || lines.find('\0') != View::npos) return false;
    bool header = false, version = false, total = false;
    U64 number = 0;
    unsigned seen = 0;
    while (!lines.empty()) {
        auto row = field(lines, '\n');
        if (row.ends_with('\r')) row.remove_suffix(1);
        if (row.empty() || row.starts_with('#')) continue;
        if (!header) {
            if (row != "[Privacy]") return false;
            header = true;
            continue;
        }
        auto key = field(row, '=');
        if (key == "version" && !version && row == "1")
            version = true;
        else if (key == "count" && !total && parse(row, number) && number <= limit)
            total = true;
        else if (key.starts_with("uri-")) {
            U64 i = 0;
            if (!parse(part(key, 4), i) || i >= limit || !excluded[i].empty() ||
                !row.starts_with("file://") || row.find_first_of("\\?#") != View::npos)
                return false;
            excluded[i] = argument("/", row);
            if (excluded[i].empty() || !excluded[i].view().starts_with('/')) return false;
            ++seen;
        } else
            return false;
    }
    if (!header || !version || !total || number != seen) return false;
    for (unsigned i = 0; i < seen; ++i) {
        if (excluded[i].empty()) return false;
        for (unsigned j = 0; j < i; ++j)
            if (excluded[j].view() == excluded[i].view()) return false;
    }
    count = seen;
    return true;
}
bool Privacy::permits(View path) const {
    if (!valid || !path.starts_with('/')) return false;
    for (unsigned i = 0; i < count; i++)
        if (beneath(path, excluded[i])) return false;
    return true;
}
bool Privacy::permits_directory(int fd, View path) const {
    if (!permits(path)) return false;
    if (!count) return true;
    Line linkname("/proc/self/fd/");
    linkname.number(fd);
    char buffer[4096];
    auto n = sys(__NR_readlinkat, AT_FDCWD, linkname.c(), buffer, sizeof buffer);
    // A different spelling through an ancestor symlink can hide a private
    // subtree beneath the root. Only search the canonical location.
    return n > 0 && n < long(sizeof buffer) && View(buffer, size_t(n)) == path;
}
bool Privacy::permits_recent(View path) const {
    if (!count) return permits(path);
    auto fd = os::open(path, O_PATH);
    return fd && permits_directory(fd.n, path);
}
bool Privacy::toggle(View path) const {
    if (!valid || !path.starts_with('/') || resolve("/", path).view() != path) return false;
    unsigned omit = count;
    for (unsigned i = 0; i < count; ++i)
        if (path == excluded[i].view()) omit = i;
    bool adding = omit == count;
    if (adding && (count == limit || !permits(path))) return false;
    auto dir = config();
    if (!private_dir(dir)) return false;
    auto root = directory(dir);
    if (!root || sys(__NR_flock, root.n, 6)) return false;
    Line temp(".privacy-");
    temp.number(random(), 16);
    auto output = openat(root.n, temp.c(), O_CREAT | O_EXCL | O_WRONLY);
    if (!output) return false;
    auto save = [&] {
        Line title("[Privacy]\nversion=1\ncount=");
        title.number(adding ? count + 1 : count - 1).ch('\n');
        if (!print(title, output.n)) return false;
        unsigned number = 0;
        auto row = [&](View text) {
            Text<16384> entry("uri-");
            entry.number(number++).add("=file://");
            for (char c : text) {
                if ((lower(c) >= 'a' && lower(c) <= 'z') || digit(c) ||
                    View("/-._~").find(c) != View::npos)
                    entry.ch(c);
                else
                    entry.ch('%').number(Byte(c), 16, 2);
            }
            entry.ch('\n');
            return entry.good && print(entry, output.n);
        };
        for (unsigned i = 0; i < count; ++i)
            if (i != omit && !row(excluded[i])) return false;
        if (adding && !row(path)) return false;
        if (!output.sync()) return false;
        Info old{};
        auto rc = info(root.n, filename, old);
        if (exists ? (rc || !unchanged(previous, old)) : rc != -ENOENT) return false;
        return !sys(__NR_renameat2, root.n, temp.c(), root.n, filename, exists ? 0 : 1) &&
               root.sync();
    };
    bool ok = save();
    if (!ok) {
        Line anchored("/proc/self/fd/");
        anchored.number(root.n).ch('/').add(temp);
        (void)infiltratr_unlink_durable(anchored.c(), true);
    }
    return ok;
}
} // namespace files
