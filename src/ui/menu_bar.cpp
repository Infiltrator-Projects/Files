// SPDX-License-Identifier: GPL-3.0-or-later
#include "interaction_controller.hpp"
#include "clipboard_controller.hpp"
#include "shared/desktop.hpp"

namespace infiltrator::files {

void InteractionController::install_menu_bar(ClipboardController &clipboard)
{
    using Scope = ActionScope;
    // All menus share the same action targets and eligibility rules with
    // right-click. Each heading has its own list of visible sections.
    auto section = [&](GtkWidget *page) {
        return desk::menu_section(page, menu_sections_.back());
    };
    auto page = [&]() {
        menu_sections_.emplace_back();
        return desk::menu_page();
    };
    auto command = [&](GtkWidget *group, const char *label, const char *id,
                       Scope scope = Scope::Always) {
        return add_command(group, label, id, scope, menu_proxies_);
    };
    auto proxy = [&](GtkWidget *group, const char *label, GtkWidget *target,
                     Scope scope = Scope::SingleSelection) {
        return create_action_button(group, label, target, scope, menu_proxies_);
    };

    GtkWidget *file = page();
    GtkWidget *group = section(file);
    command(group, "New Tab", "new-tab");
    command(group, "New Window", "new-window");
    group = section(file);
    proxy(group, "New Folder", new_folder_target_, Scope::Always);
    proxy(group, "New Empty File", new_file_target_, Scope::Always);
    proxy(group, "New Sparse File…", new_sparse_target_, Scope::Always);
    command(group, "Create from template…", "template-create");
    group = section(file);
    create_action_button(group, "Open", nullptr, Scope::SingleSelection, menu_proxies_,
                         G_CALLBACK(&InteractionController::on_open_clicked));
    open_with_actions_.push_back(command(group, "Open With…", "open-with",
                                         Scope::SingleSelection));
    open_in_tab_actions_.push_back(command(group, "Open folder in new tab", "folder-tab",
                                           Scope::SingleSelection));
    open_in_window_actions_.push_back(command(group, "Open folder in new window", "folder-window",
                                              Scope::SingleSelection));
    command(group, "Open selected folders in tabs", "selected-tabs", Scope::MultiSelection);
    group = section(file);
    proxy(group, "Rename", rename_target_);
    proxy(group, "Edit Permissions…", permissions_target_);
    create_action_button(group, "Properties", nullptr, Scope::SingleSelection, menu_proxies_,
                         G_CALLBACK(&InteractionController::on_properties_clicked));
    group = section(file);
    command(group, "Close Tab", "close-tab");
    command(group, "Close Window", "close-window");

    GtkWidget *edit = page();
    group = section(edit);
    cut_action_ = desk::command("Cut");
    copy_action_ = desk::command("Copy");
    paste_action_ = desk::command("Paste");
    for (auto *button : {cut_action_, copy_action_, paste_action_}) {
        gtk_box_append(GTK_BOX(group), button);
        g_signal_connect(button, "clicked", G_CALLBACK(+[](GtkButton *, gpointer data) {
            static_cast<InteractionController *>(data)->close_popovers();
        }), this);
    }
    clipboard.bind_menu(cut_action_, copy_action_, paste_action_);
    group = section(edit);
    proxy(group, "Copy to…", copy_target_);
    proxy(group, "Move to…", move_target_);
    proxy(group, "Copy selected to…", batch_copy_target_, Scope::MultiSelection);
    proxy(group, "Move selected to…", batch_move_target_, Scope::MultiSelection);
    proxy(group, "Create Symbolic Link…", symbolic_link_target_);
    proxy(group, "Create Hard Link…", hard_link_target_);
    group = section(edit);
    command(group, "Copy Path as Text", "copy-path", Scope::SingleSelection);
    command(group, "Copy URI as Text", "copy-uri", Scope::SingleSelection);
    command(group, "Copy selected paths as text", "copy-selected-paths", Scope::MultiSelection);
    command(group, "Copy selected URIs as text", "copy-selected-uris", Scope::MultiSelection);
    group = section(edit);
    proxy(group, "Move to Trash", trash_target_, Scope::AnySelection);
    proxy(group, "Restore", restore_target_);
    proxy(group, "Delete Permanently…", delete_target_, Scope::AnySelection);
    group = section(edit);
    command(group, "Select All", "select-all");
    command(group, "Select None", "select-none", Scope::AnySelection);
    command(group, "Invert Selection", "invert-selection");
    command(group, "Select by filename pattern…", "select-pattern");
    command(group, "Select same file type", "select-type", Scope::SingleSelection);

    GtkWidget *view = page();
    group = section(view);
    command(group, "Details", "details");
    command(group, "Icons", "icons");
    command(group, "Compact", "compact");
    group = section(view);
    zoom_smaller_actions_.push_back(command(group, "Smaller Icons", "icons-smaller"));
    zoom_larger_actions_.push_back(command(group, "Larger Icons", "icons-larger"));
    group = section(view);
    command(group, "Dual pane", "dual-pane");
    sidebar_actions_.push_back(command(group, "Hide Sidebar", "toggle-sidebar"));
    hidden_actions_.push_back(command(group, "Show Hidden Files", "toggle-hidden"));
    extension_actions_.push_back(command(group, "Hide filename extensions", "toggle-extensions"));
    folder_sort_actions_.push_back(command(group, "Folders First", "folders-first"));
    group = section(view);
    activation_actions_.push_back(command(group, "Enable Single-click Open", "single-click"));
    folder_open_actions_.push_back(command(group, "Open folders in new tabs", "folder-default-tab"));
    thumbnail_actions_.push_back(command(group, "Disable remote thumbnails", "remote-thumbnails"));
    group = section(view);
    command(group, "Refresh", "refresh");

    GtkWidget *go = page();
    group = section(go);
    proxy(group, "Back", back_target_, Scope::Always);
    proxy(group, "Forward", forward_target_, Scope::Always);
    proxy(group, "Up", up_target_, Scope::Always);
    command(group, "Home", "home");
    command(group, "Edit Location", "location");
    group = section(go);
    command(group, "Find in this folder", "find");
    command(group, "Search in subfolders…", "recursive-search");
    command(group, "Search selected folders…", "search-selected-folders", Scope::MultiSelection);
    group = section(go);
    command(group, "Duplicate Tab", "duplicate-tab");
    command(group, "Move Tab to New Window", "detach-tab");
    command(group, "Reopen Closed Tab", "reopen-tab");
    pin_file_actions_.push_back(command(group, "Pin selected file", "pin-selected",
                                        Scope::SingleSelection));

    GtkWidget *tools = page();
    group = section(tools);
    command(group, "Inspect file…", "inspect", Scope::SingleSelection);
    preview_actions_.push_back(command(group, "Quick Look", "quick-preview", Scope::SingleSelection));
    compare_actions_.push_back(command(group, "Compare two file hashes…", "compare-hashes",
                                       Scope::MultiSelection));
    group = section(tools);
    command(group, "Preview archive contents…", "preview-archive", Scope::SingleSelection);
    command(group, "Extract archive safely", "extract-archive", Scope::SingleSelection);
    command(group, "Create ZIP archive", "create-archive", Scope::SingleSelection);
    group = section(tools);
    command(group, "Tag selected files…", "tag-selected", Scope::AnySelection);
    command(group, "Copy tag catalogue as TSV", "export-tags");
    command(group, "Import tag catalogue from TSV…", "import-tags");
    group = section(tools);
    command(group, "Open terminal here", "terminal-current");
    folder_terminal_actions_.push_back(command(group, "Open selected folder in terminal",
                                               "terminal-selected", Scope::SingleSelection));

    GtkWidget *help = page();
    group = section(help);
    command(group, "Keyboard Shortcuts", "shortcuts");
    command(group, "About Files", "about");

    auto *bar = desk::menu_bar({{"_File", file}, {"_Edit", edit}, {"_View", view},
                                {"_Go", go}, {"_Tools", tools}, {"_Help", help}});
    gtk_box_prepend(GTK_BOX(gtk_window_get_child(window_)), bar);
    for (auto *column : {file, edit, view, go, tools, help}) {
        auto *popup = gtk_widget_get_ancestor(column, GTK_TYPE_POPOVER);
        if (popup == nullptr) continue;
        menu_popovers_.push_back(popup);
        // Navigation and clipboard availability can change while menus are closed.
        g_signal_connect(popup, "show", G_CALLBACK(+[](GtkWidget *, gpointer data) {
            static_cast<InteractionController *>(data)->update_action_state();
        }), this);
    }
}

void InteractionController::show_shortcuts()
{
    desk::message(window_, "Keyboard Shortcuts",
        "Ctrl+T    New tab\nCtrl+W    Close tab\nCtrl+N    New window\n"
        "Ctrl+Shift+T    Reopen closed tab\nCtrl+Shift+N    New folder\n\n"
        "Alt+Left / Right    Back / Forward\nAlt+Up    Parent folder\n"
        "Alt+Home    Home\nCtrl+L    Edit location\nCtrl+F    Find in folder\n"
        "F5    Refresh\n\nCtrl+X / C / V    Cut / Copy / Paste\n"
        "Ctrl+A    Select all\nCtrl+Shift+A    Select none\nCtrl+I    Invert selection\n"
        "F2    Rename\nSpace    Quick Look\n\nCtrl+1 / 2 / 3    Details / Icons / Compact\n"
        "Ctrl+H    Toggle hidden files\nCtrl+B    Toggle sidebar");
}
} // namespace infiltrator::files
