// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace gadtools {
// Display-independent gadget descriptions. Strings and child arrays are
// borrowed only until CreateGadgetA returns. The renderer owns the objects.
enum class Kind { Row, Column, Label, Icon, Button, IconButton, Toggle, Check,
                  Entry, Search, Scroller, Separator, Gauge, List, Grid, Details,
                  Split, MenuButton, Popup, Stack, Sidebar };
enum class Scroll { Auto, Never, Always };
struct Gadget {
    Kind kind;
    const char *text=nullptr;
    const char *hint=nullptr;
    const char *style=nullptr;
    int spacing=0, width=-1, height=-1;
    int left=0, right=0, top=0, bottom=0;
    bool expandX=false, expandY=false, flat=false, leftAlign=false;
    Scroll horizontal=Scroll::Auto, vertical=Scroll::Auto;
    int maxHeight=0;
    void *model=nullptr, *factory=nullptr, *group=nullptr;
    void *child=nullptr;
    void **result=nullptr;
    const Gadget *children=nullptr;
    std::size_t count=0;
};
struct Renderer {
    void *(*create)(const Gadget &);
    void (*append)(void *parent,void *child,Kind parentKind);
    void (*group)(void *button,void *first);
};
struct Metrics {
    int padding, row, separator, labelSize, keySize, inset;
};
struct Section { bool hasActions, divider; };
struct MenuSize { int width, height; bool scroll; };
struct Progress {
    std::uint64_t bytes, totalBytes, items, totalItems;
    bool cancelled;
};
struct Gauge {
    enum Phase { Preparing, Bytes, Items, Finishing, Cancelling } phase;
    bool pulse;
    double fraction;
};
enum class Scope { Always, NoSelection, SingleSelection, MultiSelection, AnySelection };
struct VisualInfo {
    std::size_t size;
    Metrics menu;
    void *(*CreateGadgetA)(const Renderer &,const Gadget &);
    bool (*GT_FilterIMsg)(Scope,std::size_t selected);
    Gauge (*GT_SetGadgetAttrsA)(const Progress &);
    void (*LayoutMenuItemsA)(Section *,std::size_t);
    MenuSize (*LayoutMenusA)(int width,int height,int screenW,int screenH);
    const char *(*CreateMenusA)(const char *command,const char *fallback);
};
extern "C" const VisualInfo *GetVisualInfoA(std::size_t size);
} // namespace gadtools
