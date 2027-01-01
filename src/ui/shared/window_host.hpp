// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>

namespace intuition {
// Typed host operations for desktops that already run their own event loop.
// None of the display objects cross into the native X11 implementation.
struct WindowHost {
    std::size_t size;
    void *(*create)(void *application);
    void (*title)(void *,const char *);
    void (*parent)(void *,void *);
    void (*destroyWithParent)(void *,bool);
    void (*modal)(void *,bool);
    void (*resizable)(void *,bool);
    void (*dimensions)(void *,int,int);
};
struct WindowTags {
    void *app, *parent;
    const char *title;
    int width, height;
    bool modal, destroyWithParent, resizable;
};

using Response = void (*)(int answer,void *error,void *data);
struct RequestHost {
    std::size_t size;
    void *(*create)(const char *);
    void (*detail)(void *,const char *);
    void (*buttons)(void *,const char *const *,int cancel,int initial);
    void (*show)(void *,void *owner);
    void (*ask)(void *,void *owner,Response,void *);
    void (*release)(void *);
};
struct EasyRequest {
    void *owner;
    const char *title,*detail;
    const char *const *buttons; // Null-terminated or null for a notification.
    int cancel, initial;
};
struct SystemRequest;
extern "C" {
void *OpenWindowTagList(const WindowHost *,const WindowTags *);
SystemRequest *BuildEasyRequestArgs(const RequestHost *,const EasyRequest *);
bool SysReqHandler(SystemRequest *,Response,void *);
void FreeSysRequest(SystemRequest *);
}
} // namespace intuition
