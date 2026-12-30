// SPDX-License-Identifier: GPL-3.0-or-later
#include "commands.hpp"
#include "inspection.hpp"
#include <new>
namespace files {
using namespace os;
namespace {

int error(View msg) {
    print(msg, 2);
    print("\n", 2);
    return 1;
}
} // namespace
int command(int argc, char **argv) {
    auto arg = [&](int i) { return i < argc ? View(argv[i]) : View{}; };
    Path cwd_path = cwd();
    auto path = [&](int i, bool item = false) { return argument(cwd_path, arg(i), item); };
    if (arg(1) == "--help") {
        print("Files [PATH | file:///URI ...]\n"
              "  --terminal [PATH]            Keyboard interface\n"
              "  --snapshot [PATH]            Render the browser as text\n"
              "  --list [PATH] [--all]       Browse a folder\n"
              "  --find PATH NAME            Search below PATH\n"
              "  --compare LEFT RIGHT        Check exact file contents\n"
              "  --sha256 PATH | --verify PATH DIGEST | --tree-size FOLDER\n"
              "  --pending                   Show interrupted operations\n"
              "  --file ACTION [ARGS...]     Journal a file operation\n"
              "  folder|new-file PATH, sparse PATH BYTES, permissions PATH MODE\n"
              "  rename|hard-link|symlink SOURCE TARGET, trash|restore PATH...\n"
              "  copy|move [--keep|--skip|--replace] SOURCE... DIRECTORY\n"
              "  zip|extract SOURCE DIRECTORY, delete --permanent PATH...\n");
        return 0;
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
            Text<32768> line;
            line.add(rows[i].id).ch('\t').add(rows[i].kind).ch('\t');
            encode(line, rows[i].source);
            line.ch('\t');
            encode(line, rows[i].destination);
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
    unsigned index = 0;
    for (auto name : verbs) {
        if (name == arg(2)) break;
        ++index;
    }
    if (index >= sizeof verbs / sizeof *verbs) return error("Unknown action.");
    r.op = Op(index);
    int begin = 3, end = argc;
    if (r.op == Op::Copy || r.op == Op::Move) {
        if (arg(begin) == "--keep") {
            r.conflict = Conflict::Keep;
            ++begin;
        } else if (arg(begin) == "--skip") {
            r.conflict = Conflict::Skip;
            ++begin;
        } else if (arg(begin) == "--replace") {
            r.conflict = Conflict::Replace;
            ++begin;
        }
    } else if (r.op == Op::Delete && arg(begin++) != "--permanent")
        return error("Permanent deletion requires --permanent.");
    if (r.op == Op::Mode || r.op == Op::Sparse) {
        if (argc != 5 || !parse(arg(4), r.parameter, r.op == Op::Mode ? 8 : 10))
            return error("Invalid mode or length.");
        --end;
    }
    if (creating(r.op)) {
        r.destination = path(begin, true);
        if (end - begin != 1 || !r.destination.good || !leaf(base(r.destination)))
            return error("Supply a new path.");
        auto &item = r.items[r.count++];
        item.path.assign(parent(r.destination));
        if (os::stat(item.path, item.id) || !folder(item.id)) return error("Unknown parent.");
    } else {
        if (r.op != Op::Delete && r.op != Op::Trash && r.op != Op::Restore && r.op != Op::Mode) {
            if (end - begin < 2) return error("Supply a source and destination.");
            r.destination =
                path(--end, r.op == Op::Rename || r.op == Op::HardLink || r.op == Op::SymLink);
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
    Channel progress{};
    auto result = perform(r, progress);
    if (!result.retained.empty()) {
        print("Retained at ", 2);
        print(result.retained, 2);
        print("\n", 2);
    }
    if (result.error) return error(describe(result.error));
    if (!result.target.empty()) {
        print(result.target);
        print("\n");
    }
    return 0;
}
} // namespace files
