// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "asl.hpp"

// Optional asynchronous host for an application with its own display loop.
// All opaque objects stay in the renderer. Path and error are borrowed only
// during completion. Both null means the user dismissed the requester.
using AslDone = void (*)(void *context,const char *path,const char *error);
struct AslHost {
    size_t size;
    void *(*retain)(void *);
    void (*release)(void *);
    void *(*create)(const char *title,void *initial);
    void (*open)(void *dialog,void *owner,AslDone,void *);
    void (*folder)(void *dialog,void *owner,AslDone,void *);
};
constexpr uint32_t ASL_HOSTED = 0x10000U;
extern "C" {
AslFileRequest *AllocAslRequest(const AslHost *,uint32_t mode,const char *title,
                                void *owner,void *initial,AslDone,void *);
void FreeAslRequest(AslFileRequest *);
}
// Start with AslRequest(request,nullptr,0), then release the caller's
// reference immediately. A successful start retains the parent, initial
// folder and native requester through the end of the completion callback.
