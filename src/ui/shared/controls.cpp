// SPDX-License-Identifier: GPL-3.0-or-later
#include "desktop.hpp"
#include <algorithm>
#include <cstring>

namespace infiltrator::files::desk {
namespace {
GtkPolicyType policy(Scroll type) {
    if(type==Scroll::Never) return GTK_POLICY_NEVER;
    if(type==Scroll::Always) return GTK_POLICY_ALWAYS;
    return GTK_POLICY_AUTOMATIC;
}

// The model is borrowed. Each view receives its own reference. A list
// factory is passed directly to the new view, which takes ownership.
void *render(const Gadget &g) {
    GtkWidget *w=nullptr;
    switch(g.kind) {
    case Kind::Row: w=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,g.spacing); break;
    case Kind::Column: w=gtk_box_new(GTK_ORIENTATION_VERTICAL,g.spacing); break;
    case Kind::Label: w=gtk_label_new(g.text); break;
    case Kind::Icon: w=gtk_image_new_from_icon_name(g.text); break;
    case Kind::Button: w=g.text?gtk_button_new_with_label(g.text):gtk_button_new(); break;
    case Kind::IconButton: w=gtk_button_new_from_icon_name(g.text); break;
    case Kind::Toggle:
        w=gtk_toggle_button_new();
        if(g.text) gtk_button_set_child(GTK_BUTTON(w),gtk_image_new_from_icon_name(g.text));
        break;
    case Kind::Check: w=g.text?gtk_check_button_new_with_label(g.text):gtk_check_button_new(); break;
    case Kind::Entry:
        w=gtk_entry_new();
        if(g.text) gtk_entry_set_placeholder_text(GTK_ENTRY(w),g.text);
        break;
    case Kind::Search:
        w=gtk_search_entry_new();
        if(g.text) gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(w),g.text);
        break;
    case Kind::Scroller:
        w=gtk_scrolled_window_new();
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(w),policy(g.horizontal),policy(g.vertical));
        if(g.maxHeight>0) {
            gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(w),TRUE);
            gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(w),g.maxHeight);
        }
        break;
    case Kind::Separator: w=gtk_separator_new(GTK_ORIENTATION_HORIZONTAL); break;
    case Kind::Gauge:
        w=gtk_progress_bar_new();
        gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(w),TRUE);
        break;
    case Kind::List:
        w=gtk_list_view_new(GTK_SELECTION_MODEL(g_object_ref(g.model)),GTK_LIST_ITEM_FACTORY(g.factory));
        gtk_list_view_set_single_click_activate(GTK_LIST_VIEW(w),FALSE);
        break;
    case Kind::Details:
        w=gtk_column_view_new(GTK_SELECTION_MODEL(g_object_ref(g.model)));
        gtk_column_view_set_single_click_activate(GTK_COLUMN_VIEW(w),FALSE);
        gtk_column_view_set_enable_rubberband(GTK_COLUMN_VIEW(w),TRUE);
        gtk_column_view_set_reorderable(GTK_COLUMN_VIEW(w),TRUE);
        break;
    case Kind::Grid:
        w=gtk_grid_view_new(GTK_SELECTION_MODEL(g_object_ref(g.model)),GTK_LIST_ITEM_FACTORY(g.factory));
        gtk_grid_view_set_single_click_activate(GTK_GRID_VIEW(w),FALSE);
        gtk_grid_view_set_enable_rubberband(GTK_GRID_VIEW(w),TRUE);
        gtk_grid_view_set_max_columns(GTK_GRID_VIEW(w),64U);
        break;
    case Kind::Split: w=gtk_paned_new(GTK_ORIENTATION_HORIZONTAL); break;
    case Kind::MenuButton: w=gtk_menu_button_new(); break;
    case Kind::Popup: w=gtk_popover_new(); break;
    case Kind::Stack: w=gtk_stack_new(); break;
    case Kind::Sidebar:
        w=gtk_list_box_new();
        gtk_list_box_set_selection_mode(GTK_LIST_BOX(w),GTK_SELECTION_NONE);
        break;
    }
    if(g.hint) gtk_widget_set_tooltip_text(w,g.hint);
    if(g.style) gtk_widget_add_css_class(w,g.style);
    if(g.flat) gtk_widget_add_css_class(w,"flat");
    if(g.leftAlign) {
        GtkWidget *label=GTK_IS_BUTTON(w)?gtk_button_get_child(GTK_BUTTON(w)):w;
        if(GTK_IS_LABEL(label)) {
            gtk_label_set_xalign(GTK_LABEL(label),0.0F);
            gtk_widget_set_hexpand(label,TRUE);
            gtk_widget_set_halign(label,GTK_ALIGN_FILL);
        }
    }
    if(g.left) gtk_widget_set_margin_start(w,g.left);
    if(g.right) gtk_widget_set_margin_end(w,g.right);
    if(g.top) gtk_widget_set_margin_top(w,g.top);
    if(g.bottom) gtk_widget_set_margin_bottom(w,g.bottom);
    if(g.expandX) gtk_widget_set_hexpand(w,TRUE);
    if(g.expandY) gtk_widget_set_vexpand(w,TRUE);
    if(g.width!=-1 || g.height!=-1) gtk_widget_set_size_request(w,g.width,g.height);
    return w;
}

void append(void *parent,void *child,Kind kind) {
    auto *w=GTK_WIDGET(child);
    if(kind==Kind::Scroller) gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(parent),w);
    else if(kind==Kind::Popup) gtk_popover_set_child(GTK_POPOVER(parent),w);
    else if(kind==Kind::Button || kind==Kind::Toggle) gtk_button_set_child(GTK_BUTTON(parent),w);
    else gtk_box_append(GTK_BOX(parent),w);
}
void group(void *button,void *first) {
    gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(button),GTK_TOGGLE_BUTTON(first));
}
const gadtools::Renderer renderer{render,append,group};

// The standalone package can render the same descriptions before the
// InfiltratorOS components are installed, without downloading anything.
GtkWidget *local(const Gadget &node) {
    auto *w=GTK_WIDGET(render(node));
    if(node.result) *node.result=w;
    if(node.child) append(w,node.child,node.kind);
    if(node.group) group(w,node.group);
    GtkWidget *first=nullptr;
    for(std::size_t i=0;i<node.count;++i) {
        const auto &child=node.children[i];
        GtkWidget *part=local(child);
        if(child.kind==Kind::Toggle && !child.group) {
            if(first) group(part,first);
            else first=part;
        }
        append(w,part,node.kind);
    }
    return w;
}
}

GtkWidget *create(const Gadget &spec) {
    if(const auto *info=visual()) {
        if(auto *w=info->CreateGadgetA(renderer,spec)) return GTK_WIDGET(w);
    }
    return local(spec);
}

gadtools::Metrics metrics() {
    const auto *info=visual();
    return info?info->menu:gadtools::Metrics{4,26,7,13,12,10};
}

gadtools::Gauge gauge(const gadtools::Progress &p) {
    if(const auto *info=visual()) return info->GT_SetGadgetAttrsA(p);
    using G=gadtools::Gauge;
    const auto total=p.totalBytes?p.totalBytes:p.totalItems;
    const auto done=p.totalBytes?p.bytes:p.items;
    return {p.cancelled?G::Cancelling:!total?G::Preparing:done>=total?G::Finishing:
            p.totalBytes?G::Bytes:G::Items,!total,total?std::min(1.0,double(done)/double(total)):0.0};
}

GtkWidget *command(const char *caption) {
    const char *id=nullptr;
    if(!std::strcmp(caption,"Cut")) id="cut";
    else if(!std::strcmp(caption,"Copy")) id="copy";
    else if(!std::strcmp(caption,"Paste")) id="paste";
    if(id && visual()) caption=visual()->CreateMenusA(id,caption);
    auto *button=create({.kind=Kind::Button,.text=caption,.flat=true,.leftAlign=true});
    gtk_widget_set_halign(button,GTK_ALIGN_FILL);
    return button;
}

void sections(const std::vector<GtkWidget *> &groups) {
    std::vector<gadtools::Section> states(groups.size());
    std::vector<GtkWidget *> dividers(groups.size());
    bool previous=false;
    for(std::size_t i=0;i<groups.size();++i) {
        for(auto *child=gtk_widget_get_first_child(groups[i]);child;
            child=gtk_widget_get_next_sibling(child)) {
            if(GTK_IS_SEPARATOR(child)) dividers[i]=child;
            else if(gtk_widget_get_visible(child)) states[i].hasActions=true;
        }
        if(!visual() && states[i].hasActions) {
            states[i].divider=previous;
            previous=true;
        }
    }
    if(const auto *info=visual()) info->LayoutMenuItemsA(states.data(),states.size());
    for(std::size_t i=0;i<groups.size();++i) {
        gtk_widget_set_visible(groups[i],states[i].hasActions);
        if(dividers[i]) gtk_widget_set_visible(dividers[i],states[i].divider);
    }
}

GtkWidget *menu_page() {
    const int pad=metrics().padding;
    return create({.kind=Kind::Column,.style="ifm-context-actions",
                   .left=pad,.right=pad,.top=pad,.bottom=pad});
}

GtkWidget *menu_section(GtkWidget *page,std::vector<GtkWidget *> &groups) {
    auto *group=create({.kind=Kind::Column});
    if(!groups.empty()) gtk_box_append(GTK_BOX(group),create({.kind=Kind::Separator}));
    gtk_box_append(GTK_BOX(page),group);
    groups.push_back(group);
    return group;
}

// Let the existing desktop renderer handle menu tracking, mnemonics, screen
// edges and scrolling. Each heading hosts the same command rows as right-click.
GtkWidget *menu_bar(std::initializer_list<std::pair<const char *,GtkWidget *>> pages) {
    GMenu *model=g_menu_new();
    for(const auto &[title,page] : pages) {
        GMenu *submenu=g_menu_new();
        GMenuItem *slot=g_menu_item_new(nullptr,nullptr);
        g_menu_item_set_attribute(slot,"custom","s",title);
        g_menu_append_item(submenu,slot);
        g_menu_append_submenu(model,title,G_MENU_MODEL(submenu));
        g_object_unref(slot);
        g_object_unref(submenu);
    }
    auto *bar=gtk_popover_menu_bar_new_from_model(G_MENU_MODEL(model));
    g_object_unref(model);
    gtk_widget_add_css_class(bar,"ifm-menubar");
    for(const auto &[title,page] : pages) {
        gtk_popover_menu_bar_add_child(GTK_POPOVER_MENU_BAR(bar),page,title);
        auto *popover=gtk_widget_get_ancestor(page,GTK_TYPE_POPOVER);
        if(popover) {
            gtk_widget_add_css_class(popover,"ifm-context-popover");
            gtk_popover_set_has_arrow(GTK_POPOVER(popover),FALSE);
        }
    }
    return bar;
}

GtkWidget *context_menu() {
    GtkWidget *menu=create({.kind=Kind::Popup,.style="ifm-context-popover"});
    gtk_popover_set_has_arrow(GTK_POPOVER(menu),FALSE);
    gtk_popover_set_position(GTK_POPOVER(menu),GTK_POS_RIGHT);
    return menu;
}

void popup(GtkWidget *popover,GtkWidget *view,double x,double y) {
    auto *menu=GTK_POPOVER(popover);
    GtkWidget *scroll=gtk_popover_get_child(menu);
    if(GTK_IS_SCROLLED_WINDOW(scroll)) {
        GdkRectangle bounds{0,0,gtk_widget_get_width(view),gtk_widget_get_height(view)};
        auto *native=gtk_widget_get_native(view);
        auto *surface=native?gtk_native_get_surface(native):nullptr;
        if(auto *monitor=surface?gdk_display_get_monitor_at_surface(gtk_widget_get_display(view),surface):nullptr)
            gdk_monitor_get_geometry(monitor,&bounds);
        auto *child=gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(scroll));
        if(GTK_IS_VIEWPORT(child)) child=gtk_viewport_get_child(GTK_VIEWPORT(child));
        int width=0,height=0;
        gtk_widget_measure(child,GTK_ORIENTATION_HORIZONTAL,-1,nullptr,&width,nullptr,nullptr);
        gtk_widget_measure(child,GTK_ORIENTATION_VERTICAL,width,nullptr,&height,nullptr,nullptr);
        const auto *info=visual();
        const int limit=std::max(26,bounds.height-96);
        auto size=info?info->LayoutMenusA(width,height,bounds.width,bounds.height):
            gadtools::MenuSize{std::max(160,width),std::min(limit,std::max(26,height)),height>limit};
        auto *scroller=GTK_SCROLLED_WINDOW(scroll);
        gtk_scrolled_window_set_max_content_height(scroller,size.height);
        gtk_scrolled_window_set_propagate_natural_height(scroller,TRUE);
        gtk_scrolled_window_set_overlay_scrolling(scroller,FALSE);
        gtk_widget_set_size_request(scroll,size.width,-1);
        gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(scroller),0);
    }
    GdkRectangle anchor{static_cast<int>(x),static_cast<int>(y),1,1};
    gtk_popover_set_pointing_to(menu,&anchor);
    gtk_popover_popup(menu);
}
} // namespace infiltrator::files::desk
