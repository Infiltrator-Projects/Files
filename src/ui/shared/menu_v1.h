#ifndef INFILTRATR_MENU_V1_H
#define INFILTRATR_MENU_V1_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Shared by GadTools and Intuition. All strings are borrowed UTF-8.
   Keep the groups, items and strings alive while the layout is in use. */
#define IF_MENU_ABI 2u
#define IF_MENU_LIMIT 32
#define IF_MENU_ITEM_LIMIT 4096

enum IfMenuFlags {
    IF_MENU_DISABLED = 1u,
    IF_MENU_CHECKED = 2u,
    IF_MENU_SEPARATOR = 4u,
    IF_MENU_BRANCH = 8u
};
enum IfMenuModifiers {
    IF_MENU_CTRL = 1u,
    IF_MENU_SHIFT = 2u,
    IF_MENU_ALT = 4u
};
enum IfMenuKey {
    IF_MENU_ESCAPE = 0x110000, IF_MENU_ENTER,
    IF_MENU_UP, IF_MENU_DOWN, IF_MENU_LEFT, IF_MENU_RIGHT,
    IF_MENU_HOME, IF_MENU_END, IF_MENU_F1, IF_MENU_F10, IF_MENU_F11,
    IF_MENU_DELETE, IF_MENU_PAGE_UP, IF_MENU_PAGE_DOWN
};

typedef struct IfMenuItemV1 {
    const char *command;   /* Returned to the application on activation. */
    const char *label;
    const char *shortcut;  /* Display text, or NULL. */
    uint32_t key;          /* Character or IfMenuKey, zero for no shortcut. */
    uint32_t modifiers;
    uint32_t mnemonic;     /* Character used while this menu is open. */
    uint32_t flags;
    int32_t child;         /* Group index, used only for IF_MENU_BRANCH. */
} IfMenuItemV1;

typedef struct IfMenuGroupV1 {
    const char *title;
    uint32_t mnemonic;
    const IfMenuItemV1 *items;
    int32_t count;
} IfMenuGroupV1;

typedef struct IfMenuRectV1 {
    int32_t x, y, w, h;
} IfMenuRectV1;

typedef struct IfMenuMetricsV1 {
    IfMenuRectV1 title;
    int32_t width;
    int32_t height;
} IfMenuMetricsV1;

typedef struct IfMenuLayoutV1 {
    uint32_t size, version;
    const IfMenuGroupV1 *groups;
    int32_t count, titles; /* First titles groups form the menu bar. */
    int32_t width, height; /* Host canvas, in pixels. */
    int32_t bar_height, row_height, rule_height, padding;
    int32_t label_size, shortcut_size;
    IfMenuMetricsV1 metrics[IF_MENU_LIMIT];
} IfMenuLayoutV1;

#ifdef __cplusplus
}
#endif
#endif
