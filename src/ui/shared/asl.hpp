// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

inline constexpr char ASL_PATH[]="/System/Libraries/Interface/ASL.so";
inline constexpr char ASL_SYMBOL[]="AslRequest";

enum { ASL_OPEN = 1, ASL_SAVE_AS, ASL_FOLDER, ASL_OPEN_OR_FOLDER };
enum { ASL_OK = 1, ASL_CANCELLED = 0, ASL_INVALID = -1, ASL_NO_SPACE = -2,
       ASL_UNAVAILABLE = -3, ASL_IO = -4 };

/* ASL draws and runs the window. A caller may provide filtering and
 * pixels, never controls or layout. The callbacks are serial and may run on a
 * worker while this call is active. No data is retained when the call ends.
 * preview fills at most edge*edge packed ARGB pixels in row order, setting
 * width and height, then returns 1 on success. Use zero for unavailable. */
typedef struct {
    size_t size;
    uint32_t mode;
    uint32_t parent_xid;
    const char *title;
    const char *directory;
    const char *suggested_name;
    void *context;
    int (*accepts)(void *, const char *);
    int (*preview)(void *, const char *, uint32_t edge, uint32_t *pixels,
                   uint32_t *width, uint32_t *height);
} AslFileRequest;

extern "C" int AslRequest(const AslFileRequest *, char *, size_t);
using AslRequestFn=decltype(&AslRequest);
