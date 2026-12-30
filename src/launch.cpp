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
        for (auto c : part(name, dot + 1))
            extension.ch(lower(c));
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
        {"mkv", "video/x-matroska"},
        {"mp4", "video/mp4"},
        {"odt", "application/vnd.oasis.opendocument.text"},
        {"ods", "application/vnd.oasis.opendocument.spreadsheet"},
        {"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
        {"xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
        {"zip", "application/zip"},
        {"tar", "application/x-tar"},
        {"gz", "application/gzip"}};
    for (auto m : types)
        while (!m.suffixes.empty())
            if (field(m.suffixes, ' ') == extension.view()) return m.type;
    return "application/octet-stream";
}
namespace {
Path config_dir() {
    auto d = env("XDG_CONFIG_HOME");
    return d.starts_with('/') ? Path(d) : join(home(), ".config");
}
Path data_dir() {
    auto d = env("XDG_DATA_HOME");
    return d.starts_with('/') ? Path(d) : join(join(home(), ".local"), "share");
}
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
long spawn(const char *program, const char *const *args, int cwd = -1) {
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
        if (!err) err = sys(__NR_execve, program, args, environment);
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
bool desktop_id(View id) {
    if (!leaf(id) || !id.ends_with(".desktop") || id == "files.desktop") return false;
    for (char c : id)
        if (!(digit(c) || (lower(c) >= 'a' && lower(c) <= 'z') || View("._-+").find(c) != View::npos))
            return false;
    return true;
}
} // namespace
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
long new_window(View path) {
    if (env("DISPLAY").empty()) return -EOPNOTSUPP;
    Path p(path);
    const char *args[] = {"files", "--window", p.c(), nullptr};
    return spawn("/proc/self/exe", args);
}
void Applications::discover(const Source &target) {
    file = target;
    count = 0;
    has_default = false;
    if (!regular(target.id)) return;
    auto mime = mime_type(base(target.path));
    auto collect = [&](View data) {
        while (!data.empty() && count < 32) {
            auto id = field(data, ';');
            if (!desktop_id(id)) continue;
            unsigned n = 0;
            while (n < count && choices[n].view() != id)
                ++n;
            if (n == count) choices[count++].assign(id);
        }
    };
    Path user = join(data_dir(), "applications");
    Path files[] = {join(config_dir(), "mimeapps.list"),
                    Path("/etc/xdg/mimeapps.list"),
                    join(user, "mimeapps.list"),
                    Path("/usr/local/share/applications/mimeapps.list"),
                    Path("/usr/share/applications/mimeapps.list"),
                    join(user, "mimeinfo.cache"),
                    Path("/usr/share/applications/mimeinfo.cache")};
    for (auto &path : files) {
        Document d;
        if (d.load(path)) continue;
        collect(d.value("[Default Applications]", mime));
    }
    has_default = count != 0;
    for (auto &path : files) {
        Document d;
        if (d.load(path)) continue;
        collect(d.value("[Added Associations]", mime));
        collect(d.value("[MIME Cache]", mime));
    }
}
long Applications::launch(unsigned index, bool remember) const {
    if (index >= count || !desktop_id(choices[index])) return -EINVAL;
    auto id = choices[index].view();
    Path dirs[] = {join(data_dir(), "applications"), Path("/usr/local/share/applications"),
                   Path("/usr/share/applications")};
    Document desktop;
    bool found = false;
    for (auto &dir : dirs) {
        auto rc = desktop.load(join(dir, id));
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
    Info object{};
    if (os::stat(file.path, object) || !stable(object, file.id)) return -ESTALE;
    if (remember) {
        auto rc = set_default(mime_type(base(file.path)), id);
        if (rc) return rc;
    }
    return spawn(executable.c(), args);
}
} // namespace files
