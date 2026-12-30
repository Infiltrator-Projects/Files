// SPDX-License-Identifier: GPL-3.0-or-later
#include "desktop.hpp"
#include "bus.hpp"
namespace files {
using namespace desktop_bus;
namespace {
constexpr View agent = "org.gtk.vfs.Daemon", tracker = "org.gtk.vfs.MountTracker";
constexpr View tracker_path = "/org/gtk/vfs/mounttracker";
void bytes(Message &m, View v) {
    m.word(U32(v.size() + 1));
    m.raw(v.data(), v.size());
    m.byte(0);
}
View bytes(Reader &r) {
    unsigned count = r.take<U32>();
    if (!r.good || !count || count > r.size - r.pos || r.data[r.pos + count - 1]) {
        r.good = false;
        return {};
    }
    View value(reinterpret_cast<const char *>(r.data + r.pos), count - 1);
    r.pos += count;
    if (value.find('\0') != View::npos) r.good = false;
    return value;
}
long provider_error(long rc, View error) {
    // The desktop library may send its public GIO error domain as an
    // unmapped D-Bus error. Never infer authentication from a generic denial.
    if (!error.starts_with("org.gtk.GDBus.UnmappedGError.Quark._g_2dio_2derror_2dquark.Code"))
        return rc;
    U64 code;
    if (!parse(part(error, error.rfind("Code") + 4), code)) return rc;
    switch (code) {
    case 14:
    case 43:
        return -EACCES;
    case 15:
        return -EOPNOTSUPP;
    case 17:
        return -EALREADY;
    case 19:
        return -ECANCELED;
    case 24:
        return -ETIMEDOUT;
    case 28:
    case 37:
    case 38:
    case 39:
    case 40:
    case 44:
    case 45:
        return -ENETUNREACH;
    case 41:
    case 42:
        return -EKEYREJECTED;
    default:
        return rc;
    }
}
} // namespace
Path desktop_mount_root() {
    auto runtime = os::env("XDG_RUNTIME_DIR");
    return runtime.starts_with('/') ? join(runtime, "gvfs") : Path{};
}
long desktop_mount(Bus &bus, View uri, Path &result) {
    if (!valid_remote(uri)) return -EINVAL;
    bool smb = uri.starts_with("smb://"), dav = uri.starts_with("davs://");
    auto rest = part(uri, uri.find("://") + 3);
    auto authority = field(rest, '/');
    if (authority.starts_with('[')) return -EOPNOTSUPP;
    auto host = field(authority, ':');
    if (host.empty()) return -EINVAL;
    if (!authority.empty()) {
        U64 port{};
        if (!parse(authority, port) || port == 0 || port > 65535) return -EINVAL;
    }
    Name share;
    if (smb && (!decode(share, field(rest, '/')) || !leaf(share))) return -EOPNOTSUPP;
    Path relative;
    if (!decode(relative, rest)) return -EINVAL;
    Path requested("/");
    View segments = relative;
    while (!segments.empty()) {
        auto name = field(segments, '/');
        if (!leaf(name)) return -EINVAL;
        requested = join(requested, name);
        if (requested.empty()) return -ENAMETOOLONG;
    }
    Message spec;
    bytes(spec, dav ? requested.view() : View("/"));
    spec.align(4);
    auto length = spec.used;
    spec.word(0);
    spec.align(8);
    auto start = spec.used;
    auto entry = [&](View k, View v) {
        spec.align(8);
        spec.str(k);
        spec.sig("ay");
        bytes(spec, v);
    };
    entry("type", smb ? "smb-share" : dav ? "dav" : "sftp");
    entry(smb ? "server" : "host", host);
    if (smb) entry("share", share);
    if (dav) entry("ssl", "true");
    if (!authority.empty()) entry("port", authority);
    spec.set(length, U32(spec.used - start));
    // A non-interactive mount source has no password callback. The operating
    // system provider can use its own session or keyring, never a Files secret.
    size_t spec_size = spec.used;
    spec.align(8);
    spec.str("");
    spec.str("/");
    Reply reply;
    bus.deadline = os::now() + 120000;
    auto rc = bus.call(agent, tracker_path, tracker, "MountLocation", "(aya{sv})(so)", spec, reply);
    if (rc) rc = provider_error(rc, reply.error);
    if (rc && rc != -EALREADY) return rc;
    if (!rc && (!reply.signature.empty() || !reply.body.done())) return -EBADMSG;
    spec.used = spec_size;
    rc = bus.call(agent, tracker_path, tracker, "LookupMount", "(aya{sv})", spec, reply);
    if (rc) return provider_error(rc, reply.error);
    if (reply.signature != "(sossssssbay(aya{sv})ay)") return -EBADMSG;
    auto &r = reply.body;
    for (int i = 0; i < 8; ++i)
        r.str();
    r.take<U32>();
    auto mount = bytes(r);
    r.align(8);
    auto bound = bytes(r);
    auto size = r.take<U32>();
    r.align(8);
    if (!r.good || size > r.size - r.pos) return -EBADMSG;
    r.pos += size;
    bytes(r);
    if (!r.done()) return -EBADMSG;
    if (mount.empty()) return -EOPNOTSUPP;
    auto mounts = desktop_mount_root();
    if (mounts.empty() || parent(mount) != mounts.view() || !leaf(base(mount))) return -EBADMSG;
    if (bound.empty()) bound = "/";
    if (bound.size() > 1 && bound.ends_with('/')) bound.remove_suffix(1);
    if (!beneath(requested, bound)) return -EBADMSG;
    auto suffix = part(requested, bound.size());
    if (suffix.starts_with('/')) suffix.remove_prefix(1);
    result.assign(mount);
    if (!suffix.empty()) result.ch('/').add(suffix);
    if (result.empty() || !beneath(result, mount) || resolve("/", result).view() != result.view())
        return -EBADMSG;
    os::Info id{};
    if (auto error = os::stat(result, id)) return error;
    return os::folder(id) ? 0 : -ENOTDIR;
}
} // namespace files
