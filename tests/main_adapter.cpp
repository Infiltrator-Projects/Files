// SPDX-License-Identifier: GPL-3.0-or-later
// A test-only adapter, compiled exclusively against the pinned original core.
// It makes original file operations callable with the trial's argument syntax.
#include "operation_engine.hpp"
#include "transfer_operation_engine.hpp"
#include "recovery_operation_engine.hpp"
#include "search_engine.hpp"
#include "archive_engine.hpp"
#include <iostream>
#include <clocale>
using namespace infiltrator::files;
namespace fs = std::filesystem;
int main(int argc, char **argv) {
    // The real GTK process adopts the desktop character set. The standalone
    // adapter otherwise starts in ASCII even when LC_ALL is C.UTF-8.
    if (!std::setlocale(LC_CTYPE, "")) return 65;
    if (argc < 4) return 64;
    auto arg = [&](int n) -> std::string { return n < argc ? argv[n] : ""; };
    auto path = [&](int n) { return fs::absolute(arg(n)).lexically_normal(); };
    if (arg(1) == "--find") {
        SearchOptions options;
        std::string value = arg(3);
        if (value.starts_with("=")) {
            options.name_mode = SearchNameMode::Exact;
            options.name = value.substr(1);
        } else if (value.starts_with("text:"))
            options.content = value.substr(5);
        else if (value.starts_with("dir:")) {
            options.kind = SearchItemKind::Directories;
            options.name = value.substr(4);
        } else {
            options.name = value;
            if (value.find_first_of("*?") != std::string::npos)
                options.name_mode = SearchNameMode::Glob;
        }
        GError *error = nullptr;
        auto root = g_file_new_for_path(path(2).c_str());
        auto cancel = g_cancellable_new();
        auto report = search_files(root, options, cancel, &error);
        g_object_unref(cancel);
        g_object_unref(root);
        for (auto &h : report.hits) {
            auto p = g_filename_from_uri(h.uri.c_str(), nullptr, nullptr);
            if (p) std::cout << p << '\n';
            g_free(p);
        }
        if (error) {
            std::cerr << error->message << '\n';
            g_error_free(error);
            return 1;
        }
        return report.complete ? 0 : 1;
    }
    if (arg(1) != "--file") return 64;
    auto action = arg(2);
    OperationEngine core;
    TransferOperationEngine transfer;
    RecoveryOperationEngine recovery;
    OperationResult r;
    auto a = path(3);
    auto b = argc > 4 ? path(4) : a;
    if (action == "new-file")
        r = core.create_empty_file(a.parent_path(), a.filename().native());
    else if (action == "folder")
        r = core.create_directory(a.parent_path(), a.filename().native());
    else if (action == "sparse")
        r = core.create_sparse_file(a.parent_path(), a.filename().native(), std::stoull(arg(4)));
    else if (action == "symlink")
        r = core.create_symbolic_link(a, b.filename().native());
    else if (action == "hard-link")
        r = core.create_hard_link(a, b.filename().native());
    else if (action == "rename")
        r = core.rename_item(a, b.filename().native());
    else if (action == "permissions")
        r = core.change_permissions(a, std::stoul(arg(4), nullptr, 8));
    else if (action == "copy" || action == "move") {
        bool copy = action == "copy";
        if (argc == 6) {
            a = path(4);
            b = path(5);
        }
        if (arg(3) == "--replace")
            r = copy ? recovery.replace_copy(a, b) : recovery.replace_move(a, b);
        else {
            auto policy = arg(3) == "--keep"   ? ConflictPolicy::KeepBoth
                          : arg(3) == "--skip" ? ConflictPolicy::Skip
                                               : ConflictPolicy::Fail;
            r = copy ? transfer.copy_item(a, b, policy) : transfer.move_item(a, b, policy);
        }
    } else if (action == "zip")
        r = ArchiveEngine{}.create_zip(a, b, "comparison-zip");
    else if (action == "extract")
        r = ArchiveEngine{}.extract(a, b, "comparison-extract");
    else if (action == "delete" && arg(3) == "--permanent")
        r = recovery.delete_item(b);
    else
        return 64;
    if (!r.ok()) std::cerr << r.message << '\n';
    return r.ok() ? 0 : 1;
}
