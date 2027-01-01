// SPDX-License-Identifier: GPL-3.0-or-later
#include "desktop.hpp"
#include "bitmap.hpp"
#include "menu_v1.h"
#include <algorithm>
#include <cstring>
#include <dlfcn.h>
#include <memory>

namespace infiltrator::files::desk {
namespace {
// Fixed system paths only. Keep the small set of libraries resident for the
// process lifetime, including while a dialog callback or worker is pending.
struct Library {
    void *handle;
    explicit Library(const char *path):handle(dlopen(path,RTLD_LOCAL|RTLD_NOW)) {}
    template<class F> F find(const char *name) const {
        return handle?reinterpret_cast<F>(dlsym(handle,name)):nullptr;
    }
};
const Library &graphics_module() {
    static const Library lib("/System/Libraries/Interface/Graphics.so");
    return lib;
}
const Library &intuition_module() {
    static const Library lib("/System/Libraries/Interface/Intuition.so");
    return lib;
}

const intuition::WindowHost windows{
    sizeof(intuition::WindowHost),
    [](void *app)->void * {
        return app?gtk_application_window_new(GTK_APPLICATION(app)):gtk_window_new();
    },
    [](void *w,const char *s){gtk_window_set_title(GTK_WINDOW(w),s);},
    [](void *w,void *p){gtk_window_set_transient_for(GTK_WINDOW(w),GTK_WINDOW(p));},
    [](void *w,bool on){gtk_window_set_destroy_with_parent(GTK_WINDOW(w),on);},
    [](void *w,bool on){gtk_window_set_modal(GTK_WINDOW(w),on);},
    [](void *w,bool on){gtk_window_set_resizable(GTK_WINDOW(w),on);},
    [](void *w,int x,int y){gtk_window_set_default_size(GTK_WINDOW(w),x,y);}
};

struct Answer { intuition::Response send; void *data; };
void answered(GObject *object,GAsyncResult *result,gpointer raw) {
    std::unique_ptr<Answer> answer(static_cast<Answer *>(raw));
    GError *error=nullptr;
    const int choice=gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(object),result,&error);
    // The transaction controller takes ownership of any error.
    answer->send(choice,error,answer->data);
}
const intuition::RequestHost requests{
    sizeof(intuition::RequestHost),
    [](const char *title)->void * {return gtk_alert_dialog_new("%s",title);},
    [](void *q,const char *s){gtk_alert_dialog_set_detail(GTK_ALERT_DIALOG(q),s);},
    [](void *q,const char *const *buttons,int cancel,int initial) {
        auto *alert=GTK_ALERT_DIALOG(q);
        gtk_alert_dialog_set_buttons(alert,buttons);
        gtk_alert_dialog_set_cancel_button(alert,cancel);
        gtk_alert_dialog_set_default_button(alert,initial);
    },
    [](void *q,void *owner){gtk_alert_dialog_show(GTK_ALERT_DIALOG(q),GTK_WINDOW(owner));},
    [](void *q,void *owner,intuition::Response send,void *data) {
        gtk_alert_dialog_choose(GTK_ALERT_DIALOG(q),GTK_WINDOW(owner),nullptr,
                                answered,new Answer{send,data});
    },
    [](void *q){g_object_unref(q);}
};

struct Selection { AslDone send; void *data; bool folder; };
void selected(GObject *object,GAsyncResult *result,gpointer raw) {
    std::unique_ptr<Selection> choice(static_cast<Selection *>(raw));
    GError *error=nullptr;
    auto *dialog=GTK_FILE_DIALOG(object);
    GFile *file=choice->folder?gtk_file_dialog_select_folder_finish(dialog,result,&error)
                              :gtk_file_dialog_open_finish(dialog,result,&error);
    const bool dismissed=g_error_matches(error,G_IO_ERROR,G_IO_ERROR_CANCELLED) ||
                         g_error_matches(error,GTK_DIALOG_ERROR,GTK_DIALOG_ERROR_DISMISSED) ||
                         g_error_matches(error,GTK_DIALOG_ERROR,GTK_DIALOG_ERROR_CANCELLED);
    char *path=file && g_file_is_native(file)?g_file_get_path(file):nullptr;
    const char *failure=error && !dismissed?error->message:nullptr;
    if(!error && file && !path) failure="Choose a local path.";
    choice->send(choice->data,error?nullptr:path,failure);
    g_free(path);
    g_clear_error(&error);
    g_clear_object(&file);
}
const AslHost files{
    sizeof(AslHost),
    [](void *p)->void * {return g_object_ref(p);},
    [](void *p){g_object_unref(p);},
    [](const char *title,void *initial)->void * {
        GtkFileDialog *dialog=gtk_file_dialog_new();
        gtk_file_dialog_set_title(dialog,title);
        if(initial) gtk_file_dialog_set_initial_folder(dialog,G_FILE(initial));
        return dialog;
    },
    [](void *d,void *w,AslDone send,void *data) {
        gtk_file_dialog_open(GTK_FILE_DIALOG(d),GTK_WINDOW(w),nullptr,
                             selected,new Selection{send,data,false});
    },
    [](void *d,void *w,AslDone send,void *data) {
        gtk_file_dialog_select_folder(GTK_FILE_DIALOG(d),GTK_WINDOW(w),nullptr,
                                      selected,new Selection{send,data,true});
    }
};
} // namespace

const gadtools::VisualInfo *visual() {
    static const Library lib("/System/Libraries/Interface/GadTools.so");
    static const auto get=lib.find<decltype(&gadtools::GetVisualInfoA)>("GetVisualInfoA");
    static const auto *info=get?get(sizeof(gadtools::VisualInfo)):nullptr;
    return info;
}

// Each rendered command keeps its own Intuition menu state. The application
// decides eligibility. Intuition owns the enable flag when installed.
void enable_command(GtkWidget *button,bool enabled) {
    using Toggle = void (*)(IfMenuItemV1 *);
    static const auto on=intuition_module().find<Toggle>("OnMenu");
    static const auto off=intuition_module().find<Toggle>("OffMenu");
    if(on && off) {
        auto *item=static_cast<IfMenuItemV1 *>(g_object_get_data(G_OBJECT(button),"ifm-menu-item"));
        if(!item) {
            item=new IfMenuItemV1{};
            g_object_set_data_full(G_OBJECT(button),"ifm-menu-item",item,
                [](gpointer p){delete static_cast<IfMenuItemV1 *>(p);});
        }
        item->label=gtk_button_get_label(GTK_BUTTON(button));
        (enabled?on:off)(item);
        item->label=nullptr;
        enabled=(item->flags & IF_MENU_DISABLED)==0;
    }
    gtk_widget_set_sensitive(button,enabled);
}

GtkWidget *window(const intuition::WindowTags &tags) {
    static const auto open=intuition_module().find<decltype(&intuition::OpenWindowTagList)>("OpenWindowTagList");
    if(open) {
        if(auto *result=open(&windows,&tags)) return GTK_WIDGET(result);
    }
    // An independent installation may have no InfiltratorOS desktop modules.
    void *w=windows.create(tags.app);
    windows.title(w,tags.title);
    if(tags.parent) windows.parent(w,tags.parent);
    windows.destroyWithParent(w,tags.destroyWithParent);
    windows.modal(w,tags.modal);
    windows.resizable(w,tags.resizable);
    windows.dimensions(w,tags.width,tags.height);
    return GTK_WIDGET(w);
}

void choose(GtkWindow *owner,const char *title,const char *detail,const char *const *buttons,
            int initial,int cancel,intuition::Response send,void *data) {
    static const auto build=intuition_module().find<decltype(&intuition::BuildEasyRequestArgs)>("BuildEasyRequestArgs");
    static const auto handle=intuition_module().find<decltype(&intuition::SysReqHandler)>("SysReqHandler");
    static const auto release=intuition_module().find<decltype(&intuition::FreeSysRequest)>("FreeSysRequest");
    if(build && handle && release) {
        const intuition::EasyRequest spec{owner,title,detail,buttons,cancel,initial};
        if(auto *q=build(&requests,&spec)) {
            const bool sent=handle(q,send,data);
            release(q);
            if(sent) return;
        }
    }
    void *q=requests.create(title);
    if(detail) requests.detail(q,detail);
    if(buttons) requests.buttons(q,buttons,cancel,initial);
    if(send) requests.ask(q,owner,send,data);
    else requests.show(q,owner);
    requests.release(q);
}

void message(GtkWindow *owner,const char *title,const char *detail) {
    choose(owner,title,detail,nullptr,0,0,nullptr,nullptr);
}

void request(GtkWindow *owner,unsigned mode,const char *title,GFile *initial,AslDone done,void *data) {
    static const Library lib(ASL_PATH);
    static const auto alloc=lib.find<decltype(&AllocAslRequest)>("AllocAslRequest");
    static const auto run=lib.find<AslRequestFn>(ASL_SYMBOL);
    static const auto release=lib.find<decltype(&FreeAslRequest)>("FreeAslRequest");
    if(alloc && run && release) {
        if(auto *q=alloc(&files,mode,title,owner,initial,done,data)) {
            const int rc=run(q,nullptr,0);
            release(q);
            if(rc==ASL_OK) return;
        }
    }
    struct Local {GtkWindow *owner; AslDone done; void *client;};
    void *q=files.create(title,initial);
    (mode==ASL_FOLDER?files.folder:files.open)(q,owner,
        [](void *raw,const char *path,const char *error) {
            std::unique_ptr<Local> keep(static_cast<Local *>(raw));
            keep->done(keep->client,path,error);
            g_object_unref(keep->owner);
        },new Local{GTK_WINDOW(g_object_ref(owner)),done,data});
    files.release(q);
}

GdkTexture *texture(GdkPixbuf *pixels,int width,int height) {
    if(!pixels) return nullptr;
    static const auto scale=graphics_module().find<decltype(&graphics::BitMapScale)>("BitMapScale");
    if(scale && gdk_pixbuf_get_bits_per_sample(pixels)==8) {
        const graphics::Bitmap image{gdk_pixbuf_read_pixels(pixels),gdk_pixbuf_get_byte_length(pixels),
            gdk_pixbuf_get_width(pixels),gdk_pixbuf_get_height(pixels),gdk_pixbuf_get_rowstride(pixels),
            gdk_pixbuf_get_n_channels(pixels)};
        struct Output {guint8 *rgba; int w,h; std::size_t bytes;} out{};
        const auto allocate=[](void *p,int w,int h,std::size_t size) {
            auto &dst=*static_cast<Output *>(p);
            dst={static_cast<guint8 *>(g_try_malloc(size)),w,h,size};
            return dst.rgba;
        };
        if(scale(&image,width,height,allocate,&out)) {
            GBytes *data=g_bytes_new_take(out.rgba,out.bytes);
            auto *result=gdk_memory_texture_new(out.w,out.h,GDK_MEMORY_R8G8B8A8,data,
                                                static_cast<gsize>(out.w)*4U);
            g_bytes_unref(data);
            return result;
        }
        g_free(out.rgba);
    }
    return gdk_texture_new_for_pixbuf(pixels);
}

std::string prefix(const char *utf8,int characters) {
    static const auto fit=graphics_module().find<decltype(&graphics::TextFit)>("TextFit");
    if(fit) return std::string(utf8,fit(utf8,std::strlen(utf8),characters,nullptr,nullptr));
    return std::string(utf8,static_cast<std::size_t>(
        g_utf8_offset_to_pointer(utf8,std::min<glong>(characters,g_utf8_strlen(utf8,-1)))-utf8));
}
} // namespace infiltrator::files::desk
