// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "browser.hpp"
namespace files {
enum class Role : unsigned {
    Dialog = 16,
    Frame = 23,
    Label = 29,
    List = 31,
    Item = 32,
    Menu = 35,
    Tab = 37,
    Password = 40,
    Button = 43,
    Status = 54,
    App = 75,
    Entry = 79
};
View role_name(Role role);
struct Accessible {
    Role role{};
    int parent = -1;
    int hit{};
    bool selected{}, focused{}, busy{}, disabled{}, active{};
    Text<1024> name;
    Line detail;
    U32 states() const;
};
struct EntryText {
    Path value;
    U16 offsets[sizeof value.data]{};
    unsigned node{}, count{}, caret{}, anchor{};
    void set(unsigned id, View input, size_t position, size_t mark);
    View slice(unsigned start, unsigned end) const {
        if (start > end || end > count) return {};
        return part(value, offsets[start], offsets[end] - offsets[start]);
    }
    U32 character(unsigned index) const;
};
struct Tree {
    EntryText entry_text;

    static constexpr unsigned max_nodes = 768;
    Accessible nodes[max_nodes];
    unsigned count{}, focus{}, message{};
    Accessible &add(Role role, int parent, View label, int hit = 0);
    void read(Browser &app);
    void dump() const;
};
struct Access {
    struct Publication {
        unsigned sequence;
        Tree tree;
    };
    Shared shared;
    Publication *pub{};
    long child{};
    bool spoken{}, attempted{};
    Text<4096> last;
    U64 last_spoken{};
    void publish(Browser &app);
    void announce(Browser &app);
    void serve(long parent);
    ~Access();
};
} // namespace files
