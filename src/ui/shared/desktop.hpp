// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <gtk/gtk.h>
#include "asl_host.hpp"
#include "visual.hpp"
#include "window_host.hpp"
#include <string>
#include <vector>

namespace infiltrator::files::desk {
GtkWidget *window(const intuition::WindowTags &);
void message(GtkWindow *,const char *title,const char *detail=nullptr);
void choose(GtkWindow *,const char *title,const char *detail,const char *const *buttons,
            int initial,int cancel,intuition::Response,void *);
void request(GtkWindow *,unsigned mode,const char *title,GFile *initial,AslDone,void *);
GdkTexture *texture(GdkPixbuf *,int width,int height);
std::string prefix(const char *utf8,int characters);

using gadtools::Gadget;
using gadtools::Kind;
using gadtools::Scroll;
using gadtools::Scope;
const gadtools::VisualInfo *visual();
gadtools::Metrics metrics();
GtkWidget *create(const Gadget &);
bool visible(Scope,std::size_t count);
gadtools::Gauge gauge(const gadtools::Progress &);
void sections(const std::vector<GtkWidget *> &);
GtkWidget *command(const char *caption);
GtkWidget *context_menu();
void popup(GtkWidget *popover,GtkWidget *view,double x,double y);
} // namespace infiltrator::files::desk
