// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "catalogue.hpp"
namespace files {
struct RecordFile {
    os::Map bytes;
    os::Fd dir;
    View text;
    os::Info before{};
    bool found{};
    unsigned capacity = 1024 * 1024;
    long read(const char *name, bool edit, bool raw = false);
    long save(const char *name, View content);
};
struct Labels {
    struct Item {
        Path path;
        Text<1041> labels;
    };
    os::Map memory;
    Item *rows{};
    unsigned count{};
    RecordFile storage;
    long load(bool editing = false);
    long edit(const Request &batch, View labels);
    long import(View path);
    long replace_tsv(View bytes);
    long persist(bool output, int fd = 1);
    long export_file(View path);
    View lookup(View path) const;
    bool has(View path, View label, bool exact) const;

  private:
    long parse_tsv(View contents);
    long put(View path, View label);
};
struct Searches {
    struct Preset {
        Name name;
        Path directory;
        Line expression;
        bool recursive{}, hidden{};
    };
    Preset rows[16];
    unsigned count{};
    RecordFile storage;
    long load(bool editing = false);
    long update(View name, View root, View query, bool recursive, bool hidden, bool remove = false);
};
} // namespace files
