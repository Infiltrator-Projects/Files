// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "storage.hpp"
#include <new>

namespace files {
struct Shared {
    Byte *data{};
    size_t bytes{};
    Shared() = default;
    Shared(const Shared &) = delete;
    bool allocate(size_t length) {
        release();
        long p = os::sys(__NR_mmap, 0, length, 3, 0x21, -1, 0);
        if (p < 0) return false;
        data = reinterpret_cast<Byte *>(p);
        bytes = length;
        return true;
    }
    void release() {
        if (data) os::sys(__NR_munmap, data, bytes);
        data = nullptr;
        bytes = 0;
    }
    ~Shared() { release(); }
};
struct Entry {
    os::Info id;
    unsigned offset;
    U16 length;
    bool marked;
    bool broken{}, mount{}, birth_known{};
    long birth{};
};
enum class Order { Filename, Size, Modified, Kind, Created };
enum class ViewMode { Details, Icons, Compact, Gallery };
struct Options {
    bool hidden = false, folders_first = true, reverse = false, extensions = true;
    Order sort = Order::Filename;
    unsigned group{};
};
struct SelectionScope {
    Name folders[32];
    os::Info ids[32]{};
    unsigned count{};
};
struct Catalogue {
    static constexpr unsigned capacity = 100000, space = 16 * 1024 * 1024;
    unsigned count, used, visited, ready, skipped, published;
    long error;
    unsigned sorted[capacity];
    bool restore[capacity];
    void restore_marks(const Catalogue &previous);
    void restore_names(View selected);
    os::Info directory_id;
    Entry rows[capacity];
    char names[space];
    View name(unsigned i) const { return {names + rows[i].offset, rows[i].length}; }
    void scan(View root, View query, const Options &options, bool recursive,
              const SelectionScope *scope = nullptr);
    void duplicates(int root);
    void sort(unsigned *order, unsigned n, const Options &options) const;
};
struct List {
    Shared shared;
    Catalogue *catalogue{};
    long child{};
    unsigned size{}, cursor{}, first{}, anchor{};
    unsigned order[Catalogue::capacity]{};
    bool loading{}, partial{};
    long error{};
    Path focus, location;
    unsigned marked_count{};
    bool range{}, changed{};
    void mark(unsigned index, bool value);
    bool start(View root, View query, const Options &options, bool recursive, int monitor = -1,
               const SelectionScope *scope = nullptr, const Catalogue *carried = nullptr,
               View selected = {});
    bool collect(const Options &options);
    void cancel();
    ~List() { cancel(); }
    Entry &item(unsigned n) const { return catalogue->rows[order[n]]; }
    View name(unsigned n) const { return catalogue->name(order[n]); }
    unsigned marked() const;
    void clear();
    void mark_matching(View input);
    bool select(View raw);
    Path full(unsigned n) const;
    void move(int pos, bool extend);
};
// These bytes belong to the UI process. Duplicate tabs and temporary
// session candidates share immutable snapshots until either side changes.
// This avoids reserving a 4 KB pathname for every possible history entry.
class SavedText {
    struct Block {
        unsigned users;
        unsigned primary, secondary;
        const char *data() const { return reinterpret_cast<const char *>(this + 1); }
    };
    Block *block{};

  public:
    SavedText() = default;
    SavedText(const SavedText &other) : block(other.block) {
        if (block) ++block->users;
    }
    SavedText &operator=(const SavedText &other) {
        if (block != other.block) {
            reset();
            block = other.block;
            if (block) ++block->users;
        }
        return *this;
    }
    ~SavedText() { reset(); }
    void reset();
    bool assign(View text, View suffix = {});
    View view() const { return block ? View(block->data(), block->primary) : View{}; }
    View suffix() const {
        return block ? View(block->data() + block->primary, block->secondary) : View{};
    }
};
struct Visit {
    SavedText text;
    unsigned first{};
    View directory() const { return text.view().empty() ? View("/") : text.view(); }
    View focus() const { return text.suffix(); }
    bool set(View path, View name = {}) {
        if (path == "/" && name.empty()) {
            text.reset();
            return true;
        }
        return text.assign(path, name);
    }
    bool refocus(View name) { return set(directory(), name); }
};
struct History {
    static constexpr unsigned limit = 128;
    Visit visits[limit];
    unsigned pos{}, length{};
    View path() const { return visits[pos].directory(); }
    bool go(View path);
    bool step(int delta);
};
struct Pane {
    static constexpr unsigned selection_limit = 1024;
    History history;
    SavedText selection;
    ViewMode mode{};
    Line filter;
    SelectionScope scope;
    bool recursive{};
};
struct SelectionNames {
    os::Map bytes;
    unsigned count{}, used{};
    bool add(View value) {
        if (count >= Pane::selection_limit || !leaf(value)) return false;
        if (!bytes.p && !bytes.get(Pane::selection_limit * 256)) return false;
        __builtin_memcpy(bytes.p + used, value.data(), value.size());
        used += unsigned(value.size());
        bytes.p[used++] = 0;
        ++count;
        return true;
    }
    View view() const { return used ? View(reinterpret_cast<char *>(bytes.p), used) : View{}; }
};
struct Tab {
    Pane panes[2];
    unsigned active{};
    bool split{};
    Pane &pane() { return panes[active]; }
};
struct Columns {
    struct Field {
        unsigned kind, width;
    };
    Field items[8]{{0, 11}, {1, 14}, {2, 26}};
    unsigned count = 3;
    bool read(View config);
    Line config() const;
};
struct Volumes;
struct Workspace {
    Columns fields;
    unsigned image_policy = 1, thumbnail = 1;
    struct BookmarkIdentity {
        U64 device{}, inode{};
    } pinned_ids[128];
    static constexpr unsigned limit = 128;
    Tab tabs[limit];
    unsigned count{}, active{};
    Path bookmarks[128], recent[24];
    Text<513> labels[128];
    unsigned width = 22, density = 1;
    bool single_click = false, preview_pane = false;
    unsigned open_policy{};
    struct FolderView {
        Path folder;
        ViewMode mode{};
    };
    FolderView views[128];
    unsigned remembered{};
    ViewMode default_view{};
    ViewMode view(View folder) const;
    bool set_view(View folder, ViewMode mode);
    void swap_pins(unsigned a, unsigned b);
    // Ephemeral change counters for the in-process window router.
    unsigned pins_changed{}, views_changed{};
    unsigned pinned{}, recents{};
    Options options;
    int appearance = 0;
    bool sidebar = true, can_save = true;
    Tab &tab() { return tabs[active]; }
    Pane &pane() { return tab().pane(); }
    bool add(View path);
    void remember(View path);
    void filter_recent();
    unsigned window_width{}, window_height{};
    bool maximized{};
    bool store(const Volumes *mounts = nullptr) const;
    bool restore();
    bool parse_session(View raw);
};
// Parsing is transactional. Release every shared snapshot on any exit.
struct WorkspaceCandidate {
    os::Map storage{sizeof(Workspace)};
    Workspace *value = storage.p ? ::new (storage.p) Workspace{} : nullptr;
    ~WorkspaceCandidate() {
        if (value) value->~Workspace();
    }
};
bool import_presentation(Workspace &out);
bool import_previous(Workspace &out);
bool glob(View name, View pattern, bool sensitive = false);
} // namespace files
