// SPDX-License-Identifier: GPL-3.0-or-later
#include "launch.hpp"
namespace files {
using namespace os;
Uri file_uri(View path) {
    Uri uri("file://");
    for (char c : path) {
        if ((lower(c) >= 'a' && lower(c) <= 'z') || digit(c) || View("/-._~").find(c) != View::npos)
            uri.ch(c);
        else
            uri.ch('%').number(Byte(c), 16, 2);
    }
    return uri;
}
View mime_type(View name) {
    auto dot = name.rfind('.');
    Name extension;
    if (dot != name.npos)
        for (auto c : part(name, dot + 1)) extension.ch(lower(c));
    struct Mapping {
        View suffixes, type;
    };
    constexpr Mapping types[] = {
        {"txt log cpp c h hpp ini conf csv sh py rs", "text/plain"},
        {"md", "text/markdown"},
        {"png", "image/png"},
        {"jpg jpeg", "image/jpeg"},
        {"gif", "image/gif"},
        {"svg", "image/svg+xml"},
        {"webp", "image/webp"},
        {"bmp", "image/bmp"},
        {"pdf", "application/pdf"},
        {"json", "application/json"},
        {"htm html", "text/html"},
        {"mp3", "audio/mpeg"},
        {"wav", "audio/x-wav"},
        {"ogg", "audio/ogg"},
        {"flac", "audio/flac"},
        {"avi", "video/x-msvideo"},
        {"mkv", "video/x-matroska"},
        {"mp4", "video/mp4"},
        {"odt", "application/vnd.oasis.opendocument.text"},
        {"ods", "application/vnd.oasis.opendocument.spreadsheet"},
        {"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
        {"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
        {"zip", "application/zip"},
        {"tar", "application/x-tar"},
        {"gz tgz", "application/gzip"},
        {"xz txz", "application/x-xz"},
        {"bz2 tbz tbz2", "application/x-bzip2"}};
    for (auto m : types)
        while (!m.suffixes.empty())
            if (field(m.suffixes, ' ') == extension.view()) return m.type;
    return "application/octet-stream";
}
long identify(int fd, const Source &file, FilePolicy &policy, bool sample) {
    policy = {};
    auto &s = file.id;
    Info actual{};
    if (!regular(s) || !inspect(fd, actual) || !stable(actual, s) ||
        actual.st_ctime != s.st_ctime || actual.st_ctime_nsec != s.st_ctime_nsec)
        return -ESTALE;
    for (auto key : {"user.xdg.origin.url", "user.xdg.referrer.url", "user.xdg.quarantine",
                     "user.quarantine", "user.com.apple.quarantine", "user.Zone.Identifier",
                     "user.DosStream.Zone.Identifier:$DATA"}) {
        auto rc = sys(__NR_fgetxattr, fd, key, nullptr, 0);
        if (rc >= 0)
            policy.origin = true;
        else if (rc != -ENODATA && rc != -EOPNOTSUPP)
            policy.unknown = true;
    }
    if (!sample) {
        policy.unknown = true;
        return 0;
    }
    char bytes[8192];
    size_t n = size_t(min(U64(sizeof bytes), U64(s.st_size)));
    if (n && !pread(fd, bytes, n, 0)) return -EIO;
    View raw(bytes, n);
    auto declared = mime_type(base(file.path));
    bool elf = raw.starts_with("\177ELF"), script = raw.starts_with("#!");
    bool desktop =
        raw.find("[Desktop Entry]") != raw.npos || file.path.view().ends_with(".desktop");
    policy.program = elf || script || desktop || (s.st_mode & 0111);
    policy.script = script;
    policy.can_run = (script || elf) && !desktop && !policy.origin && !policy.unknown &&
                     (s.st_mode & 0111) && !(s.st_mode & 06022) && sys(__NR_geteuid) != 0 &&
                     owned(s);
    auto &t = policy.type;
    if (elf)
        t = "application/x-executable";
    else if (script)
        t = "text/x-script";
    else if (desktop)
        t = "application/x-desktop";
    else if (raw.starts_with("%PDF-"))
        t = "application/pdf";
    else if (raw.starts_with("\x89PNG\r\n\032\n"))
        t = "image/png";
    else if (raw.starts_with("\xff\xd8\xff"))
        t = "image/jpeg";
    else if (raw.starts_with("GIF87a") || raw.starts_with("GIF89a"))
        t = "image/gif";
    else if (raw.starts_with("BM") && n >= 54)
        t = "image/bmp";
    else if (raw.starts_with("RIFF") && part(raw, 8, 4) == "AVI ")
        t = "video/x-msvideo";
    else if (raw.starts_with("RIFF") && part(raw, 8, 4) == "WEBP")
        t = "image/webp";
    else if (raw.starts_with("RIFF") && part(raw, 8, 4) == "WAVE")
        t = "audio/x-wav";
    else if (raw.starts_with("OggS"))
        t = "audio/ogg";
    else if (raw.starts_with("fLaC"))
        t = "audio/flac";
    else if (raw.starts_with("ID3"))
        t = "audio/mpeg";
    else if (n >= 12 && part(raw, 4, 4) == "ftyp")
        t = "video/mp4";
    else if (raw.starts_with("PK\003\004") || raw.starts_with("PK\005\006"))
        t = "application/zip";
    else if (raw.starts_with("\037\213"))
        t = "application/gzip";
    else if (raw.starts_with("BZh"))
        t = "application/x-bzip2";
    else if (raw.starts_with(View("\xfd"
                                  "7zXZ\0",
                                  6)))
        t = "application/x-xz";
    else if (n >= 512 && part(raw, 257, 5) == "ustar")
        t = "application/x-tar";
    else if (raw.find('\0') == View::npos && valid_utf8(raw))
        t = declared.starts_with("text/") || declared == "application/json" ||
                    declared == "image/svg+xml"
                ? declared
                : View("text/plain");
    policy.mismatch = declared != t && declared != "application/octet-stream";
    if (!inspect(fd, actual) || !stable(actual, s) || actual.st_ctime != s.st_ctime ||
        actual.st_ctime_nsec != s.st_ctime_nsec)
        return -ESTALE;
    return 0;
}
namespace {
Path config_dir() { return config_home(); }
Path data_dir() { return data_home(); }
struct Document {
    Map allocation;
    View data;
    Info id{};
    long load(View path) {
        auto fd = os::open(path);
        if (!fd) return fd.n;
        if (!inspect(fd.n, id) || !regular(id) || id.st_size < 0 || id.st_size > 1048576 ||
            (id.st_uid && !owned(id)) || (id.st_mode & 0022))
            return -EACCES;
        if (!allocation.get(size_t(id.st_size) + 1) || !pread(fd.n, allocation.p, id.st_size, 0))
            return -EIO;
        data = View(reinterpret_cast<const char *>(allocation.p), id.st_size);
        return data.find('\0') == data.npos ? 0 : -EINVAL;
    }
    View value(View section, View key) const {
        View lines = data, result;
        bool inside = false;
        while (!lines.empty()) {
            auto line = field(lines, '\n');
            if (line.ends_with('\r')) line.remove_suffix(1);
            if (line.starts_with('['))
                inside = line == section;
            else if (inside && field(line, '=') == key)
                result = line;
        }
        return result;
    }
};
long set_default(View mime, View id) {
    auto folder = config_dir();
    if (folder.empty()) return -EACCES;
    long rc = sys(__NR_mkdirat, AT_FDCWD, folder.c(), 0700);
    if (rc && rc != -EEXIST) return rc;
    auto dir = directory(folder);
    Info check{};
    if (!dir || !inspect(dir.n, check) || !owned(check) || (check.st_mode & 0022) ||
        sys(__NR_flock, dir.n, 6))
        return -EACCES;
    constexpr auto name = "mimeapps.list";
    Document old;
    auto status = old.load(join(folder, name));
    if (status && status != -ENOENT) return status;
    Line tmp(".files-association-");
    tmp.number(random(), 16);
    auto output = openat(dir.n, tmp.c(), O_CREAT | O_EXCL | O_WRONLY);
    if (!output) return output.n;
    auto write_new = [&]() {
        Text<768> entry(mime);
        entry.ch('=').add(id).add(";\n");
        bool active = false, found = false;
        auto rest = old.data;
        while (!rest.empty()) {
            auto line = field(rest, '\n');
            if (line.starts_with('[')) {
                active = line == "[Default Applications]" || line == "[Default Applications]\r";
                if (active && found) return false;
            }
            View copy = line;
            if (active && field(copy, '=') == mime) continue;
            if (!print(line, output.n) || !print("\n", output.n)) return false;
            if (active && !found) {
                if (!print(entry, output.n)) return false;
                found = true;
            }
        }
        if (!found && (!print("[Default Applications]\n", output.n) || !print(entry, output.n)))
            return false;
        if (!output.sync()) return false;
        rc = info(dir.n, name, check);
        if (status ? (rc != -ENOENT) : (rc || !stable(check, old.id))) return false;
        return sys(__NR_renameat2, dir.n, tmp.c(), dir.n, name, status ? 1 : 0) == 0 && dir.sync();
    };
    if (write_new()) return 0;
    sys(__NR_unlinkat, dir.n, tmp.c(), 0);
    return -EIO;
}
// Launch only at the user's request. All arguments are separate byte strings.
// A close-on-exec status pipe reports failure without blocking on the new app.
long spawn(const char *program, const char *const *args, int cwd = -1, int held = -1,
           bool script = false) {
    int ends[2];
    auto rc = sys(__NR_pipe2, ends, O_CLOEXEC);
    if (rc) return rc;
    Fd rx(ends[0]), tx(ends[1]);
    long child = sys(__NR_fork);
    if (child < 0) return child;
    if (!child) {
        rx.reset();
        auto next = sys(__NR_fork);
        if (next > 0) quit(0);
        long err = next < 0 ? next : cwd >= 0 ? sys(__NR_fchdir, cwd) : 0;
        if (!err && held >= 0) {
            err = sys(__NR_prctl, 38, 1, 0, 0, 0);
            // A shebang interpreter must still be able to read this descriptor.
            if (!err && script) err = sys(__NR_fcntl, held, F_SETFD, 0);
            if (!err) err = sys(__NR_execveat, held, "", args, environment, AT_EMPTY_PATH);
        } else if (!err)
            err = sys(__NR_execve, program, args, environment);
        write(tx.n, &err, sizeof err);
        quit(1);
    }
    tx.reset();
    int status{};
    do {
        rc = sys(__NR_wait4, child, &status, 0, 0);
    } while (rc == -EINTR);
    if (rc < 0 || status) return -EIO;
    long err{};
    auto n = read(rx.n, &err, sizeof err);
    return !n ? 0 : n == long(sizeof err) ? err : -EIO;
}
// The same ordered application directories must be used when resolving
// associations and when opening the chosen desktop entry.
struct DesktopPaths {
    Path dirs[34];
    unsigned count{}, first_application{};
    Name desktops[8];
    unsigned desktop_count{};
    void add(View root, bool apps) {
        if (!root.starts_with('/') || root.size() >= 4096 || count == 34) return;
        auto directory_name = resolve("/", root);
        if (apps) directory_name = join(directory_name, "applications");
        if (!directory_name.good || directory_name.empty()) return;
        for (unsigned i = 0; i < count; ++i)
            if (dirs[i].view() == directory_name.view()) return;
        dirs[count++] = directory_name;
    }
    void add_list(View values, View defaults, bool apps) {
        if (values.empty()) values = defaults;
        for (unsigned i = 0; i < 16 && !values.empty(); ++i) add(field(values, ':'), apps);
    }
    DesktopPaths() {
        add(config_dir(), false);
        add_list(env("XDG_CONFIG_DIRS"), "/etc/xdg", false);
        first_application = count;
        add(data_dir(), true);
        add_list(env("XDG_DATA_DIRS"), "/usr/local/share:/usr/share", true);
        auto current = env("XDG_CURRENT_DESKTOP");
        while (!current.empty() && desktop_count < 8) {
            auto item = field(current, ':');
            if (!leaf(item)) continue;
            Name profile;
            for (char c : item) {
                if (!digit(c) && !(lower(c) >= 'a' && lower(c) <= 'z') &&
                    View("._-").find(c) == View::npos) {
                    profile.reset();
                    break;
                }
                profile.ch(lower(c));
            }
            if (!profile.empty() && profile.add("-mimeapps.list").good)
                desktops[desktop_count++] = profile;
        }
    }
};
bool desktop_id(View id) {
    if (!leaf(id) || !id.ends_with(".desktop") || id == "files.desktop") return false;
    for (char c : id)
        if (!(digit(c) || (lower(c) >= 'a' && lower(c) <= 'z') ||
              View("._-+").find(c) != View::npos))
            return false;
    return true;
}
} // namespace
long open_settings() {
    constexpr auto program = "/Programs/system-settings";
    const char *args[] = {program, nullptr};
    return spawn(program, args);
}
long open_terminal(View path, const Info *selected) {
    // Never interpolate a directory into a command. Change directory on the
    // verified descriptor in the child only, then start the selected terminal.
    auto terminal = env("TERMINAL");
    if (terminal.empty()) terminal = "/usr/bin/x-terminal-emulator";
    Path program(terminal), target(path);
    if (!program.good || !target.good || !terminal.starts_with('/') || !path.starts_with('/'))
        return -EINVAL;
    auto at = os::open(path, O_PATH | O_DIRECTORY);
    if (!at) return at.n;
    Info actual{};
    if (!inspect(at.n, actual) || !folder(actual) || (selected && !same(*selected, actual)))
        return -ESTALE;
    const char *args[] = {program.c(), nullptr};
    return spawn(program.c(), args, at.n);
}
void Applications::discover(const Source &target) {
    file = target;
    count = 0;
    has_default = false;
    policy = {};
    error = -EINVAL;
    if (!regular(target.id)) return;
    auto fd = os::open(file.path, O_RDONLY | O_NOATIME);
    if (!fd && (fd.n == -EPERM || fd.n == -EINVAL)) fd = os::open(file.path);
    error = fd ? identify(fd.n, file, policy) : fd.n;
    if (error || policy.program || policy.origin || policy.unknown) return;
    auto mime = policy.type;
    DesktopPaths paths;
    Name excluded[64], alternatives[32];
    unsigned blocked = 0, extra = 0;
    auto collect = [&](View data, Name *items, unsigned &used, unsigned limit) {
        while (!data.empty() && used < limit) {
            auto id = field(data, ';');
            if (!desktop_id(id)) continue;
            auto contains = [&](Name *names, unsigned amount) {
                for (unsigned n = 0; n < amount; ++n)
                    if (names[n].view() == id) return true;
                return false;
            };
            if (contains(excluded, blocked) || contains(items, used)) continue;
            items[used++].assign(id);
        }
    };
    for (unsigned i = 0; i < paths.count && blocked < 64; ++i) {
        const auto &dir = paths.dirs[i];
        for (unsigned j = 0; j < paths.desktop_count; ++j) {
            Document profile;
            if (!profile.load(join(dir, paths.desktops[j])))
                collect(profile.value("[Default Applications]", mime), choices, count, 32);
        }
        Document file_list;
        if (!file_list.load(join(dir, "mimeapps.list"))) {
            collect(file_list.value("[Default Applications]", mime), choices, count, 32);
            collect(file_list.value("[Removed Associations]", mime), excluded, blocked, 64);
            collect(file_list.value("[Added Associations]", mime), alternatives, extra, 32);
        }
        if (i >= paths.first_application && blocked < 64) {
            Document cache;
            if (!cache.load(join(dir, "mimeinfo.cache")))
                collect(cache.value("[MIME Cache]", mime), alternatives, extra, 32);
        }
    }
    has_default = count != 0;
    for (unsigned i = 0; i < extra && count < 32; ++i) {
        unsigned j = 0;
        while (j < count && choices[j].view() != alternatives[i].view()) ++j;
        if (j == count) choices[count++] = alternatives[i];
    }
}
long Applications::launch(unsigned index, bool remember) const {
    if (index >= count || !desktop_id(choices[index])) return -EINVAL;
    auto id = choices[index].view();
    DesktopPaths paths;
    Document desktop;
    bool found = false;
    for (unsigned i = paths.first_application; i < paths.count; ++i) {
        auto rc = desktop.load(join(paths.dirs[i], id));
        if (rc == -ENOENT) continue;
        if (rc) return rc;
        found = true;
        break;
    }
    if (!found) return -ENOENT;
    auto value = [&](View field_name) { return desktop.value("[Desktop Entry]", field_name); };
    if (value("Type") != "Application" || value("Terminal") == "true" || value("Hidden") == "true")
        return -EOPNOTSUPP;
    auto command = value("Exec");
    Path param[32];
    const char *args[34]{};
    unsigned n = 0;
    bool inserted = false;
    auto uri = file_uri(file.path);
    while (!command.empty()) {
        if (n == 32) return -E2BIG;
        bool quote = false;
        auto &token = param[n];
        token.reset();
        while (!command.empty()) {
            char c = command.front();
            command.remove_prefix(1);
            if (c == '"') {
                quote = !quote;
                continue;
            }
            if (!quote && (c == ' ' || c == '\t')) break;
            if (c == '\\') {
                if (command.empty()) return -EINVAL;
                c = command.front();
                command.remove_prefix(1);
            }
            if (Byte(c) < 32) return -EINVAL;
            token.ch(c);
        }
        if (!token.good || quote) return -EINVAL;
        if (token.empty()) continue;
        View word = token;
        if (word == "%i" || word == "%c" || word == "%k") continue;
        if (word == "%f" || word == "%F" || word == "%u" || word == "%U") {
            if (!n || inserted || !uri.good) return -EINVAL;
            args[n] = (word == "%u" || word == "%U") ? uri.c() : file.path.c();
            inserted = true;
        } else {
            if (word.find('%') != word.npos) return -EOPNOTSUPP;
            args[n] = token.c();
        }
        ++n;
    }
    if (!n) return -EINVAL;
    if (!inserted) args[n] = file.path.c();
    auto program = View(args[0]);
    Path executable;
    constexpr View roots[] = {"/Programs", "/usr/local/bin", "/usr/bin", "/bin", "/opt"};
    for (auto root : roots) {
        auto candidate = program.starts_with('/') ? Path(program) : join(root, program);
        if (candidate.good && beneath(candidate, root) &&
            resolve("/", candidate).view() == candidate.view() &&
            sys(__NR_faccessat, AT_FDCWD, candidate.c(), 1) == 0) {
            executable = candidate;
            break;
        }
    }
    auto exe = base(executable);
    if (executable.empty() || exe == "files" || exe == "sh" || exe == "bash" || exe == "dash" ||
        exe == "env" || exe == "xdg-open")
        return -EOPNOTSUPP;
    auto fd = os::open(file.path);
    if (!fd) return fd.n;
    FilePolicy latest;
    if (auto rc = identify(fd.n, file, latest)) return rc;
    if (latest.program || latest.unknown || latest.origin || latest.type != policy.type)
        return -EACCES;
    if (auto rc = spawn(executable.c(), args)) return rc;
    return remember ? set_default(policy.type, id) : 0;
}
long Applications::execute() const {
    if (error || !policy.can_run) return -EACCES;
    auto fd = os::open(file.path);
    if (!fd) return fd.n;
    FilePolicy latest;
    if (auto rc = identify(fd.n, file, latest)) return rc;
    if (!latest.can_run || latest.type != policy.type) return -EACCES;
    const char *args[] = {file.path.c(), nullptr};
    return spawn(nullptr, args, -1, fd.n, latest.script);
}
} // namespace files
