// SPDX-License-Identifier: GPL-3.0-or-later
#include "launch.hpp"
#include "language.hpp"
#include "bus.hpp"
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
        {"jpg jpeg jpe jfif", "image/jpeg"},
        {"gif", "image/gif"},
        {"svg", "image/svg+xml"},
        {"svgz", "image/svg+xml-compressed"},
        {"webp", "image/webp"},
        {"bmp", "image/bmp"},
        {"tif tiff", "image/tiff"},
        {"pbm", "image/x-portable-bitmap"},
        {"pgm", "image/x-portable-graymap"},
        {"ppm", "image/x-portable-pixmap"},
        {"pnm", "image/x-portable-anymap"},
        {"tga", "image/x-tga"},
        {"ico", "image/vnd.microsoft.icon"},
        {"cur", "image/x-win-bitmap"},
        {"ani", "application/x-navi-animation"},
        {"icns", "image/x-icns"},
        {"qtif qif", "image/x-quicktime"},
        {"xpm", "image/x-xpixmap"},
        {"xbm", "image/x-xbitmap"},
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
        {"7z", "application/x-7z-compressed"},
        {"zst zstd", "application/zstd"},
        {"lz4 tlz4", "application/x-lz4"},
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
    else if (raw.starts_with(View("II*\0", 4)) || raw.starts_with(View("MM\0*", 4)))
        t = "image/tiff";
    else if (raw.starts_with(View("\0\0\1\0", 4)) && n >= 22)
        t = "image/vnd.microsoft.icon";
    else if (raw.starts_with(View("\0\0\2\0", 4)) && n >= 22)
        t = "image/x-win-bitmap";
    else if (raw.starts_with("RIFF") && part(raw, 8, 4) == "ACON")
        t = "application/x-navi-animation";
    else if (raw.starts_with("icns") && n >= 16)
        t = "image/x-icns";
    else if (part(raw, 4, 4) == "idsc" || part(raw, 4, 4) == "idat")
        t = "image/x-quicktime";
    else if (raw.starts_with("/* XPM") || raw.starts_with("! XPM2"))
        t = "image/x-xpixmap";
    else if (raw.starts_with("#define") && raw.find("_width") != View::npos &&
             raw.find("_height") != View::npos)
        t = "image/x-xbitmap";
    else if (n >= 3 && raw[0] == 'P' && raw[1] >= '1' && raw[1] <= '6' &&
             View(" \t\r\n").find(raw[2]) != View::npos)
        t = (raw[1] == '1' || raw[1] == '4')   ? "image/x-portable-bitmap"
            : (raw[1] == '2' || raw[1] == '5') ? "image/x-portable-graymap"
                                               : "image/x-portable-pixmap";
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
        t = declared == "image/svg+xml-compressed" ? declared : View("application/gzip");
    else if (raw.starts_with("7z\xbc\xaf\x27\x1c"))
        t = "application/x-7z-compressed";
    else if (raw.starts_with("\x04\x22\x4d\x18"))
        t = "application/x-lz4";
    else if (raw.starts_with("\x28\xb5\x2f\xfd"))
        t = "application/zstd";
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
// Desktop IDs flatten subdirectories with a dash. Try the direct name first
// then walk only matching components. Bound ambiguous names and skip links.
long desktop_file(View root, View id, Document &entry, Path &source, unsigned &budget,
                  unsigned depth = 0) {
    if (!budget || depth > 8 || !leaf(id)) return -ENOENT;
    --budget;
    source = join(root, id);
    auto rc = entry.load(source);
    if (rc != -ENOENT) return rc;
    for (size_t sep = 1; budget && sep + 1 < id.size(); ++sep) {
        if (id[sep] != '-' || !leaf(part(id, 0, sep))) continue;
        auto dir = join(root, part(id, 0, sep));
        Info info{};
        if (os::stat(dir, info) || !folder(info) || (info.st_uid && !owned(info)) ||
            (info.st_mode & 0022))
            continue;
        rc = desktop_file(dir, part(id, sep + 1), entry, source, budget, depth + 1);
        if (rc != -ENOENT) return rc;
    }
    return -ENOENT;
}
bool valid_type(View type) {
    auto slash = type.find('/');
    if (type.size() > 255 || slash == 0 || slash == type.npos || slash + 1 == type.size() ||
        type.rfind('/') != slash)
        return false;
    for (char c : type)
        if (!digit(c) && !(lower(c) >= 'a' && lower(c) <= 'z') &&
            View("/-.+_").find(c) == View::npos)
            return false;
    return true;
}
// Only supply file associations for unknown formats. A matching glob must
// never undo an executable, quarantine or content/extension conflict.
Name association_for(const DesktopPaths &paths, View file, const FilePolicy &policy) {
    Name result(policy.type);
    if (policy.mismatch || mime_type(file) != "application/octet-stream" ||
        (policy.type != "application/octet-stream" && policy.type != "text/plain"))
        return result;
    unsigned best = 0;
    size_t length = 0;
    for (unsigned i = paths.first_application; i < paths.count; ++i) {
        Document globs;
        if (globs.load(join(join(parent(paths.dirs[i]), "mime"), "globs2"))) continue;
        auto lines = globs.data;
        while (!lines.empty()) {
            auto row = field(lines, '\n');
            U64 weight{};
            if (row.empty() || row.front() == '#' || !parse(field(row, ':'), weight) ||
                weight > 100 || weight < best)
                continue;
            auto type = field(row, ':'), pattern = field(row, ':');
            if (!valid_type(type) || pattern.empty() ||
                (weight == best && pattern.size() <= length))
                continue;
            bool good = true;
            bool suffix = pattern.starts_with("*.");
            View text = suffix ? part(pattern, 1) : pattern;
            if (text.size() > file.size() || (!suffix && file.size() != text.size())) continue;
            auto tail = part(file, file.size() - text.size());
            for (size_t j = 0; j < text.size(); ++j)
                if (row == "cs" ? tail[j] != text[j] : lower(tail[j]) != lower(text[j])) {
                    good = false;
                    break;
                }
            if (!good) continue;
            result.assign(type);
            best = unsigned(weight);
            length = pattern.size();
        }
    }
    return result;
}
// Keep exact types and aliases together. Discover parents breadth-first and
// visit each name once, even with cycles or overlapping data directories.
struct MimeFamily {
    static constexpr unsigned limit = 16;
    Name types[limit];
    unsigned rank[limit]{}, size{};
    bool add(View type, unsigned level) {
        if (size == limit || !valid_type(type)) return false;
        for (unsigned i = 0; i < size; ++i)
            if (types[i].view() == type) return false;
        rank[size] = level;
        types[size++].assign(type);
        return true;
    }
    MimeFamily(const DesktopPaths &paths, View type, bool parents) {
        add(type, 0);
        if (!size) return;
        Document aliases[17], inheritance[17];
        unsigned n = 0;
        for (unsigned i = paths.first_application; i < paths.count && n < 17; ++i, ++n) {
            auto root = join(parent(paths.dirs[i]), "mime");
            aliases[n].load(join(root, "aliases"));
            if (parents) inheritance[n].load(join(root, "subclasses"));
        }
        auto each = [&](const Document &doc, auto visit) {
            for (View lines = doc.data; !lines.empty() && size < limit;) {
                auto row = field(lines, '\n');
                if (row.empty() || row[0] == '#') continue;
                auto from = field(row, ' ');
                if (!row.empty()) visit(from, row);
            }
        };
        for (unsigned start = 0, level = 0; start < size && size < limit; ++level) {
            for (unsigned i = start; i < size; ++i) {
                for (unsigned j = 0; j < n; ++j)
                    each(aliases[j], [&](View from, View to) {
                        if (types[i].view() == from)
                            add(to, level);
                        else if (types[i].view() == to)
                            add(from, level);
                    });
            }
            if (!parents) break;
            unsigned end = size;
            for (unsigned i = start; i < end; ++i) {
                for (unsigned j = 0; j < n; ++j)
                    each(inheritance[j], [&](View from, View to) {
                        if (from == types[i].view()) add(to, level + 1);
                    });
                if (types[i].view().starts_with("text/")) add("text/plain", level + 1);
            }
            start = end;
        }
    }
};
View display_name(const Document &entry) {
    auto locale = message_locale();
    auto base_locale = part(locale, 0, locale.find('@'));
    auto modifier = part(locale, locale.find('@'));
    auto territory = part(base_locale, 0, base_locale.find('.'));
    auto language = part(territory, 0, territory.find('_'));
    for (auto suffix : {modifier, View{}}) {
        for (auto region : {territory, language}) {
            if (region.empty()) continue;
            Name key("Name[");
            key.add(region).add(suffix).ch(']');
            auto name = entry.value("[Desktop Entry]", key);
            if (!name.empty()) return name;
        }
        if (modifier.empty()) break;
    }
    return entry.value("[Desktop Entry]", "Name");
}
bool registered(Document &entry) {
    auto get = [&](View key) { return entry.value("[Desktop Entry]", key); };
    if (get("Type") != "Application" || get("Hidden") == "true" ||
        (get("Exec").empty() && get("DBusActivatable") != "true"))
        return false;
    auto included = [&](View group) {
        auto active = env("XDG_CURRENT_DESKTOP");
        while (!active.empty()) {
            auto session = field(active, ':');
            auto names = group;
            while (!names.empty())
                if (field(names, ';') == session) return true;
        }
        return false;
    };
    if (included(get("NotShowIn")) || (!get("OnlyShowIn").empty() && !included(get("OnlyShowIn"))))
        return false;
    auto required = get("TryExec");
    if (!required.empty()) {
        bool present = false;
        for (View dir : {"/Programs", "/usr/local/bin", "/usr/bin", "/bin", "/opt"}) {
            auto program = required.starts_with('/') ? Path(required) : join(dir, required);
            if (program.good && beneath(program, dir) &&
                !sys(__NR_faccessat, AT_FDCWD, program.c(), 1))
                present = true;
        }
        if (!present) return false;
    }
    return true;
}
long activate(View desktop_id_value, View uri) {
    using namespace desktop_bus;
    auto id = part(desktop_id_value, 0, desktop_id_value.size() - 8);
    if (id.find('.') == View::npos || id.size() > 255) return -EINVAL;
    Path object("/");
    for (char c : id) {
        if (c == '.')
            object.ch('/');
        else if (c == '-')
            object.ch('_');
        else if (digit(c) || c == '_' || (lower(c) >= 'a' && lower(c) <= 'z'))
            object.ch(c);
        else
            return -EINVAL;
    }
    Bus connection;
    if (auto rc = connection.connect(false)) return rc;
    Message payload;
    payload.word(0);
    payload.str(uri);
    payload.set(0, payload.used - 4);
    payload.dict();
    Reply response;
    return connection.call(id, object, "org.freedesktop.Application", "Open", "asa{sv}", payload,
                           response);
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
    DesktopPaths paths;
    association = association_for(paths, base(file.path), policy);
    MimeFamily family(paths, association, !policy.mismatch);
    if (!family.size) return;
    struct Group {
        Name excluded[64], defaults[32], alternatives[32];
        unsigned blocked{}, preferred{}, extra{};
        bool contains(const Name *names, unsigned amount, View id) const {
            for (unsigned k = 0; k < amount; ++k)
                if (names[k].view() == id) return true;
            return false;
        }
        void collect(View data, Name *items, unsigned &used, unsigned limit) {
            while (!data.empty() && used < limit) {
                auto id = field(data, ';');
                if (!desktop_id(id) || contains(excluded, blocked, id) || contains(items, used, id))
                    continue;
                items[used++].assign(id);
            }
        }
        void prefer(View ids) { collect(ids, defaults, preferred, 32); }
        void remove(View ids) { collect(ids, excluded, blocked, 64); }
        void offer(View ids) { collect(ids, alternatives, extra, 32); }
    };
    Map buffer(sizeof(Group) * family.size);
    if (!buffer.p) {
        error = -ENOMEM;
        return;
    }
    auto groups = ::new (buffer.p) Group[family.size]{};
    auto read = [&](View path, bool profile, bool cache) {
        Document list;
        if (list.load(path)) return;
        for (unsigned k = 0; k < family.size; ++k) {
            auto &g = groups[family.rank[k]];
            auto mime = family.types[k].view();
            if (cache)
                g.offer(list.value("[MIME Cache]", mime));
            else {
                g.prefer(list.value("[Default Applications]", mime));
                if (!profile) {
                    g.remove(list.value("[Removed Associations]", mime));
                    g.offer(list.value("[Added Associations]", mime));
                }
            }
        }
    };
    for (unsigned i = 0; i < paths.count; ++i) {
        const auto &dir = paths.dirs[i];
        for (unsigned j = 0; j < paths.desktop_count; ++j)
            read(join(dir, paths.desktops[j]), true, false);
        read(join(dir, "mimeapps.list"), false, false);
        if (i >= paths.first_application) {
            read(join(dir, "mimeinfo.cache"), false, true);
            // Scan each directory once even for a deep MIME hierarchy.
            unsigned seen = 0;
            auto scan = [&](auto &&self, View root, View prefix, unsigned depth) -> void {
                Directory entries(directory(root));
                View name;
                while (entries.fd && seen++ < 4096 && entries.next(name)) {
                    Name id(prefix);
                    id.add(name);
                    if (!id.good) continue;
                    auto path = join(root, name);
                    if (depth < 8 && (!entries.kind || entries.kind == 4)) {
                        Info folder_info{};
                        if (!os::stat(path, folder_info) && folder(folder_info) &&
                            (!folder_info.st_uid || owned(folder_info)) &&
                            !(folder_info.st_mode & 0022)) {
                            self(self, path, id.ch('-'), depth + 1);
                            continue;
                        }
                    }
                    if (!desktop_id(id)) continue;
                    Document entry;
                    if (entry.load(path)) continue;
                    auto types = entry.value("[Desktop Entry]", "MimeType");
                    while (!types.empty()) {
                        auto type = field(types, ';');
                        for (unsigned k = 0; k < family.size; ++k)
                            if (type == family.types[k].view()) groups[family.rank[k]].offer(id);
                    }
                }
            };
            scan(scan, dir, {}, 0);
        }
    }
    auto available = [&](View id) {
        for (unsigned j = paths.first_application; j < paths.count; ++j) {
            Document entry;
            Path path;
            unsigned budget = 64;
            auto rc = desktop_file(paths.dirs[j], id, entry, path, budget);
            if (rc == -ENOENT) continue;
            if (rc || !registered(entry)) return false;
            auto label = display_name(entry);
            bool readable = !label.empty() && valid_utf8(label);
            for (char ch : label)
                if (Byte(ch) < 32 || Byte(ch) == 127) readable = false;
            if (!readable || !names[count].assign(label).good) names[count].assign(id);
            return true;
        }
        return false;
    };
    for (unsigned level = 0; level <= family.rank[family.size - 1] && count < 32; ++level) {
        auto &g = groups[level];
        auto accept = [&](const Name &id, bool preferred) {
            if (count >= 32 || g.contains(choices, count, id)) return;
            for (unsigned prior = 0; prior < level; ++prior)
                if (g.contains(groups[prior].excluded, groups[prior].blocked, id)) return;
            if (!available(id)) return;
            if (!count) has_default = preferred;
            choices[count++] = id;
        };
        for (unsigned i = 0; i < g.preferred; ++i) accept(g.defaults[i], true);
        for (unsigned i = 0; i < g.extra; ++i) accept(g.alternatives[i], false);
    }
}
long Applications::launch(unsigned index, bool remember) const {
    if (index >= count || !desktop_id(choices[index])) return -EINVAL;
    auto id = choices[index].view();
    DesktopPaths paths;
    Document desktop;
    Path source;
    bool found = false;
    for (unsigned i = paths.first_application; i < paths.count; ++i) {
        unsigned budget = 64;
        auto rc = desktop_file(paths.dirs[i], id, desktop, source, budget);
        if (rc == -ENOENT) continue;
        if (rc) return rc;
        found = true;
        break;
    }
    if (!found) return -ENOENT;
    auto value = [&](View field_name) { return desktop.value("[Desktop Entry]", field_name); };
    if (!registered(desktop)) return -EOPNOTSUPP;
    auto fd = os::open(file.path);
    if (!fd) return fd.n;
    FilePolicy latest;
    if (auto rc = identify(fd.n, file, latest)) return rc;
    if (latest.program || latest.unknown || latest.origin || latest.type != policy.type ||
        association_for(paths, base(file.path), latest).view() != association.view())
        return -EACCES;
    auto uri = file_uri(file.path);
    if (!uri.good) return -E2BIG;
    if (value("DBusActivatable") == "true") {
        auto rc = activate(id, uri);
        if (!rc) return remember ? set_default(association, id) : 0;
        if (value("Exec").empty() || (rc != -EOPNOTSUPP && rc != -ENOENT)) return rc;
    }
    auto command = value("Exec");
    Path param[32];
    const char *args[34]{};
    unsigned n = 0;
    bool inserted = false;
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
        if (word == "%i") {
            auto icon = value("Icon");
            if (icon.empty()) continue;
            if (!n || n >= 31 || !param[n + 1].assign(icon).good) return -EINVAL;
            args[n] = "--icon";
            args[n + 1] = param[n + 1].c();
            n += 2;
            continue;
        }
        if (word == "%f" || word == "%F" || word == "%u" || word == "%U") {
            if (!n || inserted || !uri.good) return -EINVAL;
            args[n] = (word == "%u" || word == "%U") ? uri.c() : file.path.c();
            inserted = true;
        } else {
            if (word.find('%') != word.npos) {
                if (!n) return -EINVAL;
                Path expanded;
                while (!word.empty()) {
                    auto c = word.front();
                    word.remove_prefix(1);
                    if (c != '%') {
                        expanded.ch(c);
                        continue;
                    }
                    if (word.empty()) return -EINVAL;
                    auto code = word.front();
                    word.remove_prefix(1);
                    if (code == '%')
                        expanded.ch('%');
                    else if (code == 'c')
                        expanded.add(display_name(desktop));
                    else if (code == 'k')
                        expanded.add(source);
                    else if ((code == 'f' || code == 'u') && !inserted) {
                        expanded.add(code == 'f' ? file.path.view() : uri.view());
                        inserted = true;
                    } else
                        return -EOPNOTSUPP;
                }
                if (!expanded.good) return -E2BIG;
                token = expanded;
            }
            args[n] = token.c();
        }
        ++n;
    }
    if (!n) return -EINVAL;
    if (!inserted) args[n++] = file.path.c();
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
    Fd working;
    auto cwd_value = value("Path");
    if (!cwd_value.empty()) {
        if (!cwd_value.starts_with('/')) return -EINVAL;
        working = directory(cwd_value);
        if (!working) return working.n;
    }
    if (value("Terminal") == "true") {
        Path terminal(env("TERMINAL"));
        if (terminal.empty()) terminal.assign("/usr/bin/x-terminal-emulator");
        if (!terminal.view().starts_with('/') || !terminal.good) return -EINVAL;
        const char *wrapped[37]{terminal.c(), "-e", executable.c()};
        for (unsigned i = 1; i < n; ++i) wrapped[i + 2] = args[i];
        if (auto rc = spawn(terminal.c(), wrapped, working.n)) return rc;
    } else if (auto rc = spawn(executable.c(), args, working.n))
        return rc;
    return remember ? set_default(association, id) : 0;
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
