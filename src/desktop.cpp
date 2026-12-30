// SPDX-License-Identifier: GPL-3.0-or-later
#include "desktop.hpp"
#include "language.hpp"
#include "bus.hpp"
#include "schedule.hpp"
namespace files {
using namespace os;
using namespace desktop_bus;
long desktop_mount(Bus &, View, Path &);
namespace {
constexpr View udisks = "org.freedesktop.UDisks2", block = "org.freedesktop.UDisks2.Block";
constexpr View fs = "org.freedesktop.UDisks2.Filesystem", drive = "org.freedesktop.UDisks2.Drive";
// Record only the checked local device, the broker operation and its
// outcome. No addresses, secrets, mount options or authorisation tokens.
struct DeviceAudit {
    Fd root, file;
    U64 token{};
    bool begin() {
        auto dir = state();
        if (!private_dir(dir)) return false;
        root = directory(dir);
        if (!root) return false;
        file = openat(root.n, "device-requests.log", O_WRONLY | O_CREAT | O_APPEND);
        Info s{};
        token = random();
        return token && file && inspect(file.n, s) && owned(s) && regular(s) && s.st_nlink == 1 &&
               !(s.st_mode & 0077);
    }
    bool record(View verb, View target, U64 number, bool start, long rc = 0) {
        Line row;
        row.number(now(0))
            .ch('\t')
            .number(token, 16)
            .ch('\t')
            .number(sys(__NR_geteuid))
            .ch('\t')
            .add(verb)
            .ch('\t')
            .add(target)
            .ch('\t')
            .number(number)
            .ch('\t');
        if (start)
            row.add("request");
        else if (!rc)
            row.add("accepted");
        else
            row.add("error=").number(U64(-rc));
        row.ch('\n');
        return row.good && print(row, file.n) && file.sync() && root.sync();
    }
};
long change_device(View verb, View target, Path &answer) {
    if (!target.starts_with("/dev/") || !leaf(part(target, 5))) return -EINVAL;
    Path object("/org/freedesktop/UDisks2/block_devices/");
    for (auto c : part(target, 5)) {
        if (digit(c) || (lower(c) >= 'a' && lower(c) <= 'z'))
            object.ch(c);
        else if (c == '-' || c == '_' || c == '.')
            object.ch('_').number(Byte(c), 16, 2);
        else
            return -EINVAL;
    }
    Bus bus;
    if (auto rc = bus.connect(true)) return rc;
    Reply reply;
    auto get = [&](View name) -> long {
        Message args;
        args.str(block);
        args.str(name);
        auto rc =
            bus.call(udisks, object, "org.freedesktop.DBus.Properties", "Get", "ss", args, reply);
        if (rc) return rc;
        return reply.signature == "v" ? 0 : -EBADMSG;
    };
    if (auto rc = get("DeviceNumber")) return rc;
    if (reply.body.str(true) != "t") return -EBADMSG;
    auto number = reply.body.take<U64>();
    if (!number || !reply.body.done()) return -EBADMSG;
    Info node{};
    auto stat_code = os::stat(target, node);
    if (stat_code && stat_code != -ENOENT) return stat_code;
    if (!stat_code && (type(node) != 0060000 || node.st_rdev != number)) return -ESTALE;
    DeviceSchedule schedule;
    Channel channel{};
    if (!schedule.add(number)) return -E2BIG;
    if (auto rc = schedule.claim(channel, false)) return rc;
    bool physical = verb == "eject" || verb == "power-off";
    if (physical) {
        if (auto rc = get("Drive")) return rc;
        if (reply.body.str(true) != "o") return -EBADMSG;
        auto ref = reply.body.str();
        if (!reply.body.done() || !ref.starts_with("/org/freedesktop/UDisks2/drives/") ||
            !leaf(base(ref)))
            return -EOPNOTSUPP;
        object.assign(ref);
    }
    View method = verb == "mount"     ? "Mount"
                  : verb == "unmount" ? "Unmount"
                  : verb == "eject"   ? "Eject"
                                      : "PowerOff";
    DeviceAudit audit;
    if (!audit.begin() || !audit.record(verb, target, number, true)) return -EIO;
    Message options;
    options.dict();
    bus.deadline = now() + 120000;
    auto rc =
        bus.call(udisks, object, physical ? drive : fs, method, "a{sv}", options, reply, true);
    if (!audit.record(verb, target, number, false, rc)) return -EUCLEAN;
    if (rc) return rc;
    if (verb == "mount") {
        auto location = reply.body.str();
        if (reply.signature != "s" || !location.starts_with('/') || !reply.body.done() ||
            resolve("/", location).view() != location)
            return -EBADMSG;
        answer.assign(location);
    } else {
        if (!reply.signature.empty() || !reply.body.done()) return -EBADMSG;
        answer.assign(verb == "unmount" ? "Unmounted"
                      : verb == "eject" ? "Media ejected"
                                        : "Drive powered off");
    }
    return answer.good ? 0 : -ENAMETOOLONG;
}
// The desktop owns provider selection and all credential interaction. The
// client only sends a checked URI and consumes the portal's request result.
long remote(View uri, Path &answer, bool interactive) {
    if (!valid_remote(uri)) return -EINVAL;
    Bus bus;
    if (auto rc = bus.connect(false)) return rc;
    // Never retry an explicit refusal through a different service. The
    // separate sign-in action is a user-requested handoff to the desktop.
    if (!interactive) {
        auto status = desktop_mount(bus, uri, answer);
        if (status != -EOPNOTSUPP) return status;
    }
    Message args;
    args.str("");
    args.str(uri);
    args.dict();
    Reply reply;
    bus.deadline = now() + 120000;
    if (auto rc =
            bus.call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                     "org.freedesktop.portal.OpenURI", "OpenURI", "ssa{sv}", args, reply, true))
        return rc;
    Path handle(reply.body.str());
    Name sender(reply.sender);
    if (reply.signature != "o" || sender.empty() || !reply.body.done() ||
        !handle.view().starts_with("/org/freedesktop/portal/desktop/request/"))
        return -EBADMSG;
    for (unsigned n = 0; n < 64; ++n) {
        if (auto rc = bus.receive(reply)) return rc;
        if (reply.kind != 4 || reply.sender != sender.view() || reply.path != handle.view() ||
            reply.interface != "org.freedesktop.portal.Request" || reply.member != "Response")
            continue;
        if (reply.signature != "ua{sv}") return -EBADMSG;
        auto result = reply.body.take<U32>();
        auto size = reply.body.take<U32>();
        if (!reply.body.good || size != reply.body.size - reply.body.pos) return -EBADMSG;
        if (result) return result == 1 ? -ECANCELED : -EREMOTEIO;
        answer.assign("Request handed to the desktop network provider.");
        return 0;
    }
    return -ETIMEDOUT;
}
} // namespace
long system_colour(unsigned &scheme) {
    Bus bus;
    if (auto rc = bus.connect(false, 1000)) return rc;
    Message args;
    args.str("org.freedesktop.appearance");
    args.str("color-scheme");
    Reply reply;
    if (auto rc = bus.call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                           "org.freedesktop.portal.Settings", "Read", "ss", args, reply))
        return rc;
    if (reply.signature != "v") return -EBADMSG;
    auto type = reply.body.str(true);
    if (type == "v") type = reply.body.str(true);
    if (type != "u") return -EBADMSG;
    auto value = reply.body.take<U32>();
    if (!reply.body.done() || value > 2) return -EBADMSG;
    scheme = value;
    return 0;
}
bool valid_remote(View uri) {
    if (!uri.starts_with("smb://") && !uri.starts_with("sftp://") && !uri.starts_with("davs://"))
        return false;
    if (!valid_utf8(uri) || uri.size() >= 4096 || uri.find_first_of("@?#\\") != View::npos)
        return false;
    auto rest = part(uri, uri.find("://") + 3);
    auto host = field(rest, '/');
    if (host.empty() || host.size() > 255 || host.find('%') != View::npos) return false;
    for (auto c : host)
        if (!digit(c) && !(lower(c) >= 'a' && lower(c) <= 'z') &&
            View(".-:[]_").find(c) == View::npos)
            return false;
    while (!rest.empty()) {
        auto component = field(rest, '/');
        Name decoded;
        if (!decode(decoded, component) || !leaf(decoded)) return false;
        for (auto c : decoded.view())
            if (Byte(c) < 32 || c == 127 || c == '\\') return false;
    }
    return true;
}
// Ask the existing OS broker for an exclusive descriptor only. Formatting
// and the read-only verification still go through the selected Common module.
static long broker_partition(View device, Fd &out) {
    if (!device.starts_with("/dev/") || !leaf(part(device, 5))) return -EINVAL;
    Path object("/org/freedesktop/UDisks2/block_devices/");
    for (char c : part(device, 5)) {
        if (digit(c) || (lower(c) >= 'a' && lower(c) <= 'z'))
            object.ch(c);
        else
            object.ch('_').number(Byte(c), 16, 2);
    }
    Bus bus;
    bus.descriptors = true;
    if (auto rc = bus.connect(true, 120000, "unix:path=/run/dbus/system_bus_socket")) return rc;
    Message args;
    args.str("rw");
    args.align(4);
    auto length = args.used;
    args.dict();
    auto start = args.used;
    args.str("flags");
    args.sig("i");
    args.word(O_EXCL | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    args.set(length, args.used - start);
    Reply reply;
    if (auto rc = bus.call(udisks, object, block, "OpenDevice", "sa{sv}", args, reply, true))
        return rc;
    if (reply.signature != "h" || reply.body.take<U32>() || !reply.body.done() || !bus.received)
        return -EBADMSG;
    out.reset(bus.received.release());
    return 0;
}
long exclusive_partition(View device, Fd &out) {
    Info node{};
    if (!device.starts_with("/dev/") || !leaf(part(device, 5)) || os::stat(device, node) ||
        type(node) != 0060000)
        return -ENODEV;
    DeviceAudit audit;
    if (!audit.begin() || !audit.record("open-exclusive", device, node.st_rdev, true)) return -EIO;
    auto rc = broker_partition(device, out);
    if (!audit.record("open-exclusive", device, node.st_rdev, false, rc)) {
        out.reset();
        return -EUCLEAN;
    }
    return rc;
}
bool device_action(View v) {
    return v == "mount" || v == "unmount" || v == "eject" || v == "power-off";
}
long platform_request(View verb, View target, Path &answer) {
    if (verb == "connect" || verb == "sign-in") return remote(target, answer, verb == "sign-in");
    if (!device_action(verb)) return -EINVAL;
    return change_device(verb, target, answer);
}
View platform_error(long code) {
    switch (-code) {
    case EUCLEAN:
        return "Device result could not be recorded. Check the mount before retrying.";
    case EBUSY:
        return "Device busy. Finish transfers, close files and leave folders on this drive, then "
               "retry. Nothing was forced.";
    case EOPNOTSUPP:
        return "The desktop service or requested operation is unavailable.";
    case EACCES:
    case EPERM:
        return "The operating system denied this request.";
    case EALREADY:
        return "The device is already mounted.";
    case EIO:
    case EREMOTEIO:
        return "The provider could not complete the request. Check the device or connection.";
    case EINVAL:
        return "Choose a /dev device or a network URI without credentials.";
    default:
        return describe(code);
    }
}
bool should_notify(U64 started, U64 tick, U64 previous, bool inspection, bool more, long result) {
    return !inspection && started && tick >= started + 10000 &&
           (!previous || tick >= previous + 30000) && result != -EEXIST && result != -ECANCELED &&
           (!more || result);
}
void notify_completion(bool failed) {
    Bus bus;
    if (bus.connect(false, 1500)) return;
    Message args;
    args.str("Files");
    args.word(0);
    args.str("system-file-manager");
    args.str(tr(failed ? "File operation stopped" : "File operation completed"));
    args.str(failed ? tr("Open Files for details.") : View{});
    args.word(0);
    args.dict();
    args.word(6000);
    Reply reply;
    bus.call("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
             "org.freedesktop.Notifications", "Notify", "susssasa{sv}i", args, reply);
}
} // namespace files
