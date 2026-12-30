// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.hpp"
namespace files {
using namespace os;
namespace {
using Record = Text<49152>;
void escape(Record &line, View value) {
    for (char c : value) switch (c) {
        case '\n':
            line.add("\\n");
            break;
        case '\t':
            line.add("\\t");
            break;
        case '\r':
            line.add("\\r");
            break;
        case '\\':
            line.add("\\\\");
            break;
        default:
            line.ch(c);
        }
}
template <size_t N> bool unescape(Text<N> &out, View value) {
    out.reset();
    bool quote = false;
    for (char c : value) {
        if (quote) {
            if (c == 'n')
                c = '\n';
            else if (c == 't')
                c = '\t';
            else if (c == 'r')
                c = '\r';
            else if (c != '\\')
                return false;
            quote = false;
        } else if (c == '\\') {
            quote = true;
            continue;
        } else if (c == '\r')
            return false;
        out.ch(c);
    }
    return out.good && !quote;
}
bool record(View line, Pending *entries, unsigned &count) {
    View fields[8];
    unsigned n = 0;
    for (;;) {
        if (n >= 8) return false;
        bool last = line.find('\t') == line.npos;
        fields[n++] = field(line);
        if (last) break;
    }
    U64 epoch{};
    bool start = n == 6 && fields[2] == "START";
    if (!start && (n != 8 || fields[2] != "END" || fields[4].empty() ||
                   (fields[5] != "changed" && fields[5] != "unchanged")))
        return false;
    if (!parse(fields[0], epoch) || fields[1].empty() || fields[3].empty()) return false;
    Pending op{};
    if (!unescape(op.id, fields[1]) || !unescape(op.kind, fields[3])) return false;
    if (start) {
        if (!unescape(op.source, fields[4]) || !unescape(op.destination, fields[5])) return false;
    } else {
        Record scratch;
        if (!unescape(scratch, fields[6]) || !unescape(scratch, fields[7])) return false;
    }
    for (unsigned i = 0; i < count; i++)
        if (entries[i].id.view() == op.id.view()) {
            if (start || entries[i].kind.view() != op.kind.view()) return false;
            entries[i] = entries[--count];
            return true;
        }
    if (!start || count == 64) return false;
    entries[count++] = op;
    return true;
}
} // namespace
namespace {
// Protect only journal transactions. Disjoint device sets may transfer
// concurrently and append their completion records in either order.
struct LogGuard {
    int fd = -1;
    explicit LogGuard(int handle) {
        auto until = now() + 4000;
        do {
            auto rc = sys(__NR_flock, handle, 6);
            if (!rc) {
                fd = handle;
                return;
            }
            if (rc != -EINTR && rc != -EAGAIN) return;
            wait(nullptr, 0, 8);
        } while (now() < until);
    }
    ~LogGuard() {
        if (fd >= 0) sys(__NR_flock, fd, 8);
    }
};
} // namespace
bool Journal::open() {
    auto p = state();
    if (!private_dir(p)) return false;
    dir = directory(p);
    if (!dir) return false;
    log = openat(dir.n, "operations.log", O_RDWR | O_APPEND | O_CREAT);
    Info s{};
    return log && os::inspect(log.n, s) && regular(s) && s.st_nlink == 1 && owned(s) &&
           !(s.st_mode & 0077);
}
bool Journal::scan(Pending *entries, unsigned &count) {
    count = 0;
    end = 0;
    Info s{};
    if (!log || !os::inspect(log.n, s) || s.st_size < 0 || s.st_size > 128L * 1024 * 1024)
        return false;
    char block[32768];
    Record line;
    for (long at = 0; at < s.st_size;) {
        size_t n = size_t(min(long(sizeof block), s.st_size - at));
        if (!pread(log.n, block, n, U64(at))) return false;
        for (size_t j = 0; j < n; ++j) {
            if (block[j] == '\n') {
                if (!record(line, entries, count)) return false;
                end = at + long(j) + 1;
                line.reset();
            } else if (!line.ch(block[j]).good)
                return false;
        }
        at += long(n);
    }
    return true;
}
bool Journal::inspect(Pending *operations, unsigned &count) {
    LogGuard lock(log.n);
    return lock.fd >= 0 && scan(operations, count);
}
bool Journal::append(View line) {
    if (line.empty() || end + long(line.size()) > 128L * 1024 * 1024) return false;
    if (!write(log.n, line.data(), line.size()) || !log.sync() || !dir.sync()) return false;
    end += long(line.size());
    return true;
}
Name Pending::stage_name() const {
    auto suffix = id.view().rfind("-s");
    if (suffix == View::npos) return {};
    U64 n{};
    if (!parse(part(id, suffix + 2), n, 16) || !n) return {};
    Name stage(".files-");
    stage.number(n, 16);
    return stage;
}
void Pending::recovery(Text<65536> &report) const {
    // These are planned locations, not authorisation to remove any object.
    // No filesystem probe is required, even if a mount has disappeared.
    auto stage = stage_name();
    if (stage.empty() || kind.view() == "permissions" || kind.view() == "ownership" ||
        kind.view() == "acl" || kind.view() == "default-acl")
        return;
    auto dest = parent(destination);
    report.add("\tcheck=");
    encode(report, join(dest, stage));
    if (parent(source) != dest &&
        (kind.view() == "move" || kind.view() == "restore" || kind.view() == "trash")) {
        report.add("\tcheck=");
        encode(report, join(parent(source), stage));
    }
}
bool Journal::start(Pending &op) {
    LogGuard lock(log.n);
    if (lock.fd < 0) return false;
    Info current{};
    if (!os::inspect(log.n, current)) return false;
    if (!end || current.st_size != end) {
        Map memory(64 * sizeof(Pending));
        if (!memory.p) return false;
        unsigned count = 0;
        if (!scan(reinterpret_cast<Pending *>(memory.p), count) || count >= 64) return false;
        if (current.st_size != end && sys(__NR_ftruncate, log.n, end)) return false;
    }
    auto nonce = random();
    if (!nonce) return false;
    op.id.reset();
    op.id.number(now(0), 16)
        .ch('-')
        .number(sys(__NR_getpid), 16)
        .ch('-')
        .number(end)
        .add("-s")
        .number(nonce, 16);
    Record line;
    line.number(now(0)).ch('\t').add(op.id).add("\tSTART\t").add(op.kind).ch('\t');
    escape(line, op.source);
    line.ch('\t');
    escape(line, op.destination);
    line.ch('\n');
    return line.good && end + long(line.used) + 49152 <= 128L * 1024 * 1024 && append(line);
}
bool Journal::finish(const Pending &op, long code, bool changed, const Outcome *result) {
    LogGuard lock(log.n);
    Info current{};
    if (lock.fd < 0 || !os::inspect(log.n, current)) return false;
    if (current.st_size != end) {
        Map memory(64 * sizeof(Pending));
        auto pending = reinterpret_cast<Pending *>(memory.p);
        unsigned count = 0;
        if (!pending || !scan(pending, count)) return false;
        bool present = false;
        for (unsigned i = 0; i < count; i++)
            if (pending[i].id.view() == op.id.view() && pending[i].kind.view() == op.kind.view())
                present = true;
        if (!present || (current.st_size != end && sys(__NR_ftruncate, log.n, end))) return false;
    }
    Record line;
    line.number(now(0))
        .ch('\t')
        .add(op.id)
        .add("\tEND\t")
        .add(op.kind)
        .add(code ? "\tverification-failure" : "\tsuccess")
        .add(changed ? "\tchanged\t" : "\tunchanged\t");
    escape(line, op.destination);
    line.ch('\t');
    if (code) {
        line.add("errno=").number(U64(-code)).ch(' ');
        if (result) {
            if (result->published) line.add("published ");
            if (result->uncertain) line.add("inspect ");
            for (auto path : {result->retained.view(), result->additional.view()})
                if (!path.empty()) {
                    line.add("retained=");
                    escape(line, path);
                    line.ch(' ');
                }
        }
    }
    escape(line, describe(code));
    line.ch('\n');
    return append(line);
}
} // namespace files
