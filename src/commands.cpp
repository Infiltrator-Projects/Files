// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.hpp"
#include "format.hpp"
#include "desktop.hpp"
#include "images.hpp"
#include "index.hpp"
#include "inspection.hpp"
#include "labels.hpp"
#include "language.hpp"
#include "providers.hpp"
#include "presentation.hpp"
#include "secret.hpp"
#include "volumes.hpp"
#include <new>
namespace files {
using namespace os;
namespace {

int error(View msg) {
    print(tr(msg), 2);
    print("\n", 2);
    return 1;
}
} // namespace
int command(int argc, char **argv) {
    auto arg = [&](int i) { return i < argc ? View(argv[i]) : View{}; };
    if (arg(1) == "--list-formats" || arg(1) == "--list-format-choices" || arg(1) == "--format")
        return format_cli(argc, argv);
    if (arg(1) == "--version" || arg(1) == "--build-info") {
        constexpr InfiltratrProjectInfo info{sizeof(InfiltratrProjectInfo),
                                             INFILTRATR_PROJECT_INFO_ABI,
                                             "Files",
                                             "files",
                                             "au.com.infiltrator.files",
                                             FILES_VERSION,
                                             "Infiltrator-Projects/Files",
                                             FILES_PROFILE,
                                             "Infiltrator Projects",
                                             "https://github.com/Infiltrator-Projects/Files",
                                             "GPL-3.0-or-later",
                                             "File manager for InfiltratorOS",
                                             "system-file-manager",
                                             "Infiltrator Projects"};
        if (!infiltratr_project_info_is_valid(&info)) return error("Invalid build identity.");
        Text<2048> out;
        if (arg(1) == "--list-formats" || arg(1) == "--list-format-choices" || arg(1) == "--format")
            return format_cli(argc, argv);
        if (arg(1) == "--version")
            out.add(info.program_name).ch(' ').add(info.version).ch('\n');
        else
            out.add("name=")
                .add(info.program_name)
                .add("\nversion=")
                .add(info.version)
                .add("\ncommon-library=infiltratr-common-" INFILTRATR_COMMON_VERSION)
                .add("\nsource-id=")
                .add(info.source_id)
                .add("\nbuild-profile=")
                .add(info.build_profile)
                .add("\napplication-id=")
                .add(info.application_id)
                .add("\nauthor=")
                .add(info.author)
                .add("\nwebsite=")
                .add(info.website)
                .add("\nlicense=")
                .add(info.license_id)
                .ch('\n');
        return out.good && print(out) ? 0 : 1;
    }
    Path cwd_path = cwd();
    auto path = [&](int i, bool item = false) { return argument(cwd_path, arg(i), item); };
    if (arg(1) == "--timestamp" && argc == 3) {
        View raw = arg(2);
        bool negative = raw.starts_with('-');
        if (negative) raw.remove_prefix(1);
        U64 epoch{};
        if (!parse(raw, epoch) || epoch > (negative ? 62135596800ULL : 253402300799ULL))
            return error("Invalid timestamp.");
        Presentation value;
        value.load();
        auto line = value.show(negative ? -long(epoch) : long(epoch));
        return print(line.ch('\n')) ? 0 : 1;
    }
    if (arg(1) == "--properties" && argc == 3) {
        Source target;
        if (!target.capture(path(2, true))) return error("Choose a local item.");
        Report report;
        describe_attributes(target.path, target.id, report);
        report.ch('\n');
        return report.good && print(report) ? 0 : 1;
    }
    if (arg(1) == "--help") {
        print("Files [PATH | file:///URI ...]\n"
              "  --version | --build-info      Print product and Common build "
              "identity\n"
              "  --accessible [PATH]          Line-oriented keyboard interface for "
              "screen readers\n"
              "  --accessibility-tree [PATH]   Inspect names, roles and states\n"
              "  --terminal [PATH]            Keyboard interface\n"
              "  --timestamp SECONDS          Format a Unix time with the system policy\n"
              "  --snapshot [PATH]            Render the browser as text\n"
              "  --list [PATH] [--all]       Browse a folder\n"
              "  --properties PATH            Inspect file type, origin and ACLs\n"
              "  --file acl | default-acl PATH RULES\n"
              "  --archive-list ARCHIVE      Inspect ZIP, 7z or compressed TAR\n"
              "  --thumbnail IMAGE           Write a PPM thumbnail to stdout\n"
              "  --providers | --provider-add 1:preview:ID:SUFFIX:png|bmp|jpeg|mjpeg|odf|ooxml\n"
              "  --provider-enable ID | --provider-disable ID | --provider-remove "
              "ID\n"
              "  --volumes                   List mounted storage\n"
              "  --mount | --unmount | --eject | --power-off DEVICE\n"
              "  --sign-in URI               Open the desktop network sign-in interface\n"
              "  --connect URI               Ask the desktop to connect without "
              "embedded "
              "credentials\n"
              "  --devices                   Inspect removable media\n"
              "  --find-in QUERY DIR...       Search selected folders\n"
              "  --index-clear                Forget cached names and keep the roots\n"
              "  --find PATH NAME            Search below PATH\n"
              "  --index-add PATH | --index-remove PATH | --index-refresh | "
              "--index-rebuild\n"
              "  --indexed QUERY             Search all indexed locations\n"
              "  --compare LEFT RIGHT        Check exact file contents\n"
              "  --sha256 PATH | --verify PATH DIGEST | --tree-size FOLDER\n"
              "  --list-formats | --list-format-choices\n"
              "  --format FORMAT_ID MODULE.so VARIANT /dev/PARTITION MAJOR MINOR DISK_SEQUENCE "
              "[LABEL [FLAGS]]\n"
              "  --tag LABELS PATH... | --tags-export | --tags-import TSV\n"
              "  --save-search NAME ROOT QUERY | --search NAME | --drop-search NAME\n"
              "  --pending                   Show interrupted operations\n"
              "  --file ACTION [ARGS...]     Journal a file operation\n"
              "  folder|new-file PATH, sparse PATH BYTES, permissions PATH MODE\n"
              "  ownership PATH UID:GID\n"
              "  rename|hard-link|symlink SOURCE TARGET, trash|restore PATH...\n"
              "  copy|move [--keep|--skip|--replace] SOURCE... DIRECTORY\n"
              "  copy --contents SOURCE... DIRECTORY   Private data copy without "
              "source metadata\n"
              "  copy --merge SOURCE_FOLDER DIRECTORY\n"
              "  batch-rename [--preview] PATTERN PATH..., template SOURCE TARGET\n"
              "  empty-trash --permanent, restore [--keep|--skip] ITEM...\n"
              "  archive-add SOURCE ARCHIVE.zip | archive-copy ARCHIVE MEMBER "
              "DIRECTORY\n"
              "  zip|tar|extract SOURCE DIRECTORY, delete --permanent PATH...\n");
        return 0;
    }
    if (arg(1) == "--index-clear" && argc == 2) {
        if (auto rc = clear_index()) return error(describe(rc));
        return 0;
    }
    if (arg(1) == "--find-in" && argc >= 4) {
        if (argc > 35) return error("Choose up to 32 folders.");
        int status = 0;
        Path chosen[32];
        for (int i = 3; i < argc; ++i) {
            auto &root = chosen[i - 3];
            root = path(i);
            if (root.empty()) return error("Invalid location.");
            for (int j = 3; j < i; ++j)
                if (beneath(root, chosen[j - 3]) || beneath(chosen[j - 3], root))
                    return error("Choose non-overlapping folders.");
        }
        for (int i = 3; i < argc; ++i) status |= listing(chosen[i - 3], arg(2), true, false);
        return status;
    }
    if (arg(1) == "--indexed" && argc == 3) {
        Line query("all:");
        query.add(arg(2));
        return query.good ? listing("/", query, true, false) : error("Search too long.");
    }
    if ((arg(1) == "--index-add" || arg(1) == "--index-remove") && argc == 3) {
        auto rc = index_root(path(2), arg(1) == "--index-add");
        return rc ? error(describe(rc)) : 0;
    }
    if ((arg(1) == "--index-rebuild" || arg(1) == "--index-refresh") && argc == 2) {
        IndexStats stats;
        if (auto rc = index_refresh(arg(1) == "--index-rebuild", stats)) return error(describe(rc));
        Line report("Scanned ");
        report.number(stats.scanned)
            .add(", reused ")
            .number(stats.reused)
            .add(", missing ")
            .number(stats.missing)
            .ch('\n');
        print(report);
        return stats.missing ? 1 : 0;
    }
    if (arg(1) == "--archive-list") {
        Source file;
        Channel channel{};
        Text<32768> report;
        if (argc != 3 || !file.capture(path(2, true))) return error("Choose a local archive.");
        if (auto rc = archive_list(file, channel, report)) return error(describe(rc));
        return print(report) ? 0 : 1;
    }
    if ((arg(1) == "--providers" && argc == 2) ||
        (arg(1).starts_with("--provider-") && argc == 3)) {
        Text<8192> out;
        if (auto rc = providers(arg(1), arg(2), out)) return error(describe(rc));
        return print(out) ? 0 : 1;
    }
    if (arg(1) == "--thumbnail") {
        Source file;
        if (argc != 3 || !file.capture(path(2, true))) return error("Choose a local image.");
        Images cache;
        cache.lookup(file);
        while (cache.pid) {
            cache.collect();
            if (cache.pid) wait(nullptr, 0, 2);
        }
        auto result = cache.lookup(file);
        if (!result) return error("Unsupported image or isolated preview unavailable.");
        Line head("P6\n");
        head.number(result->width).ch(' ').number(result->height).add("\n255\n");
        if (!print(head)) return 1;
        for (unsigned y = 0; y < result->height; y++) {
            Byte row[Raster::max_w * 3];
            for (unsigned x = 0; x < result->width; x++) {
                auto rgb = result->pixels[y * result->width + x];
                row[3 * x] = Byte(rgb >> 16);
                row[3 * x + 1] = Byte(rgb >> 8);
                row[3 * x + 2] = Byte(rgb);
            }
            if (!write(1, row, result->width * 3)) return 1;
        }
        return 0;
    }
    if (arg(1).starts_with("--") &&
        (device_action(part(arg(1), 2)) || arg(1) == "--connect" || arg(1) == "--sign-in")) {
        Path response;
        if (argc != 3) return error("Supply one device or network location.");
        if (auto rc = platform_request(part(arg(1), 2), arg(2), response))
            return error(platform_error(rc));
        print(printable_path(response));
        print("\n");
        return 0;
    }
    if (arg(1) == "--devices" && argc == 2) {
        Volumes table;
        Text<32768> report;
        if (!table.scan()) return error("Cannot read the mount table.");
        bool complete = table.report_devices(report);
        if (!print(report)) return 1;
        return complete ? 0 : 2;
    }
    if (arg(1) == "--volumes") {
        Volumes table;
        if (!table.scan()) return error("Cannot read the mount table.");
        Phones phones;
        table.discover(phones);
        table.publish(phones);
        for (unsigned i = 0; i < table.count; ++i) {
            auto &v = table.rows[i];
            Text<16384> line;
            encode(line, v.root);
            line.ch('\t')
                .add(v.type)
                .add(v.read_only ? "\tro" : "\trw")
                .add(v.remote      ? "\tremote"
                     : v.removable ? "\tremovable"
                                   : "\tlocal")
                .ch('\n');
            if (!print(line)) return 1;
        }
        return table.clipped ? 2 : 0;
    }
    if (arg(1) == "--sha256" || arg(1) == "--tree-size" || arg(1) == "--verify") {
        Source s;
        bool verify = arg(1) == "--verify", tree = arg(1) == "--tree-size";
        if (argc != (verify ? 4 : 3) || (verify && arg(3).size() != 64) ||
            !s.capture(path(2, true)) || !(tree ? folder(s.id) : regular(s.id)))
            return error("Invalid inspection target or checksum.");
        Report report;
        Channel job{};
        if (auto rc = examine(s, job, arg(3), report))
            return error(rc == -EBADMSG ? View("Checksum mismatch") : describe(rc));
        print(report);
        print("\n");
        return 0;
    }
    if (arg(1) == "--tags-export" || arg(1) == "--tags-import" || arg(1) == "--tag") {
        Labels labels;
        long rc = 0;
        if (arg(1) == "--tags-export" && argc == 2) {
            rc = labels.load();
            if (!rc) rc = labels.persist(true);
        } else if (arg(1) == "--tags-import" && argc == 3)
            rc = labels.import(path(2, true));
        else if (arg(1) == "--tag" && argc >= 4 && argc <= int(batch_limit) + 3) {
            Map m(sizeof(Request));
            if (!m.p) return error("Insufficient memory.");
            auto &r = *::new (m.p) Request{};
            for (int i = 3; i < argc; ++i)
                if (!r.items[r.count++].capture(path(i, true))) return error("Unavailable file.");
            rc = labels.edit(r, arg(2));
        } else
            return error("Invalid tag arguments.");
        return rc ? error(describe(rc)) : 0;
    }
    if (arg(1) == "--search" || arg(1) == "--drop-search" || arg(1) == "--save-search") {
        Searches presets;
        if (arg(1) == "--search" && argc == 3) {
            if (auto rc = presets.load()) return error(describe(rc));
            for (unsigned i = 0; i < presets.count; ++i) {
                auto &p = presets.rows[i];
                if (p.name.view() == arg(2))
                    return listing(p.directory, p.expression, p.recursive, p.hidden);
            }
            return error("Unknown saved search.");
        }
        bool drop = arg(1) == "--drop-search";
        if (argc != (drop ? 3 : 5) || arg(1) == "--search")
            return error("Invalid search arguments.");
        auto rc = presets.update(arg(2), path(3), arg(4), true, false, drop);
        return rc ? error(describe(rc)) : 0;
    }
    if (arg(1) == "--compare") {
        Source x, y;
        if (argc != 4 || !x.capture(path(2, true)) || !y.capture(path(3, true)))
            return error("Choose two files.");
        auto result = compare(x, y, false);
        if (result < 0) return error(describe(result));
        print(result ? "Identical\n" : "Different\n");
        return result ? 0 : 2;
    }
    if (arg(1) == "--pending") {
        Journal log;
        Map open(64 * sizeof(Pending));
        auto rows = reinterpret_cast<Pending *>(open.p);
        unsigned count{};
        if (!rows || !log.open() || !log.inspect(rows, count))
            return error("Cannot inspect the operation journal.");
        for (unsigned i = 0; i < count; i++) {
            Text<65536> line;
            line.add(rows[i].id).ch('\t').add(rows[i].kind).ch('\t');
            encode(line, rows[i].source);
            line.ch('\t');
            encode(line, rows[i].destination);
            rows[i].recovery(line);
            line.ch('\n');
            print(line);
        }
        return count ? 2 : 0;
    }
    if (arg(1) == "--list" || arg(1) == "--find") {
        bool recursive = arg(1) == "--find";
        if (recursive && argc != 4) return error("Choose a root and a search pattern.");
        return listing(argc > 2 ? path(2).view() : cwd_path.view(), recursive ? arg(3) : View{},
                       recursive, arg(3) == "--all");
    }
    if (arg(1) != "--file") return desktop(argc, argv);
    Map memory(sizeof(Request));
    if (!memory.p) return error("Not enough memory.");
    auto &r = *::new (memory.p) Request{};
    if (arg(2) == "empty-trash") {
        if (argc != 4 || arg(3) != "--permanent")
            return error("Emptying Trash requires --permanent.");
        TrashSelection trash;
        if (auto rc = trash.collect()) return error(describe(rc));
        Channel job{};
        auto result = trash.empty(job);
        return result.error ? error(failure_report(Op::Delete, result, trash.count)) : 0;
    }
    unsigned index = 0;
    for (auto name : verbs) {
        if (name == arg(2)) break;
        ++index;
    }
    if (index >= sizeof verbs / sizeof *verbs) return error("Unknown action.");
    r.op = Op(index);
    int begin = 3, end = argc;
    bool preview = false;
    if (r.op == Op::Batch) {
        if (arg(begin) == "--preview") {
            preview = true;
            ++begin;
        }
        r.destination.assign(arg(begin++));
        if (r.destination.empty()) return error("Supply a batch rename pattern.");
    }
    if (r.op == Op::Copy || r.op == Op::Move || r.op == Op::Restore) {
        if (r.op == Op::Copy && arg(begin) == "--contents") {
            r.contents_only = true;
            ++begin;
        } else if (arg(begin) == "--keep") {
            r.conflict = Conflict::Keep;
            ++begin;
        } else if (arg(begin) == "--skip") {
            r.conflict = Conflict::Skip;
            ++begin;
        } else if (r.op == Op::Copy && arg(begin) == "--merge") {
            r.conflict = Conflict::Merge;
            ++begin;
        } else if (r.op != Op::Restore && arg(begin) == "--replace") {
            r.conflict = Conflict::Replace;
            ++begin;
        }
    } else if (r.op == Op::Delete && arg(begin++) != "--permanent")
        return error("Permanent deletion requires --permanent.");
    if (acl_op(r.op)) {
        if (argc != 5 || arg(4).empty() || !r.member.assign(arg(4)).good)
            return error("Supply a path and ACL rules.");
        --end;
    }
    if (r.op == Op::Owner) {
        if (argc != 5 || !owner_pair(arg(4), r.parameter))
            return error("Supply a path and numeric UID:GID.");
        --end;
    }
    if (r.op == Op::Mode || r.op == Op::Sparse) {
        if (argc != 5 || !parse(arg(4), r.parameter, r.op == Op::Mode ? 8 : 10))
            return error("Invalid mode or length.");
        --end;
    }
    if (r.op == Op::Member) {
        if (argc != 6 || !r.items[0].capture(path(3, true)))
            return error("Choose one archive, member and destination folder.");
        r.count = 1;
        r.member.assign(arg(4));
        r.destination = path(5);
        if (r.member.empty() || r.destination.empty())
            return error("Invalid member or destination.");
    } else if (creating(r.op)) {
        r.destination = path(begin, true);
        if (end - begin != 1 || !r.destination.good || !leaf(base(r.destination)))
            return error("Supply a new path.");
        auto &item = r.items[r.count++];
        item.path.assign(parent(r.destination));
        if (os::stat(item.path, item.id) || !folder(item.id)) return error("Unknown parent.");
    } else {
        if (r.op != Op::Batch && r.op != Op::Delete && r.op != Op::Trash && r.op != Op::Restore &&
            r.op != Op::Mode && r.op != Op::Owner && !acl_op(r.op)) {
            if (end - begin < 2) return error("Supply a source and destination.");
            r.destination =
                path(--end, r.op == Op::Append || r.op == Op::Template || r.op == Op::Rename ||
                                r.op == Op::HardLink || r.op == Op::SymLink);
            if (r.destination.empty()) return error("Invalid destination.");
            if (r.op != Op::Copy && r.op != Op::Move && end - begin != 1)
                return error("Choose one source.");
        }
        if (begin >= end || end - begin > int(batch_limit)) return error("Invalid selection size.");
        for (int i = begin; i < end; ++i) {
            if (!r.items[r.count++].capture(path(i, true)))
                return error("Cannot inspect the selected item.");
        }
    }
    if (preview) {
        Text<32768> listing;
        if (auto rc = preview_rename(r, listing)) return error(describe(rc));
        return print(listing) ? 0 : 1;
    }
    Channel progress{};
    auto result = perform(r, progress);
    if ((r.op == Op::Member || r.op == Op::Extract) && result.error == -ENOKEY &&
        result.retained.empty() && !result.uncertain) {
        Secret secret;
        if (!secret.prompt()) return error("This archive needs a password entered at a terminal.");
        Channel retry{};
        result = perform(r, retry, secret.value());
        secret.clear();
        if (result.error == -EKEYREJECTED)
            return error("The archive did not accept that password.");
    }
    if (result.error) return error(failure_report(r.op, result, r.count));
    if (r.contents_only)
        print("Copied file data without preserving attributes or hard-link "
              "relationships.\n",
              2);
    if (!result.target.empty()) {
        print(result.target);
        print("\n");
    }
    return 0;
}
} // namespace files
