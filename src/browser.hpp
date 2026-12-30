// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "surface.hpp"
#include "language.hpp"
#include "desktop.hpp"
#include "secret.hpp"
#include "volumes.hpp"
#include "presentation.hpp"
#include "commands.hpp"
#include "launch.hpp"
#include "format.hpp"

namespace files {
enum class Dialog {
    None,
    PathEntry,
    Filter,
    Search,
    Folder,
    Empty,
    Sparse,
    Rename,
    Mode,
    Owner,
    Acl,
    Hard,
    Soft,
    Trash,
    Erase,
    Transfer,
    Conflict,
    Queue,
    Retry,
    Preview,
    Devices,
    Help,
    Info,
    SignIn,
    Program,
    Menu,
    Bookmark,
    CopyTo,
    MoveTo,
    Label,
    Fields,
    Pattern,
    Template,
    Batch,
    BatchConfirm,
    Tags,
    SaveSearch,
    OpenWith,
    Verify,
    Finder,
    DeviceRequest,
    Member,
    Append,
    Password,
    Indexed,
    TagExport,
    TagImport,
    TagReplace,
    FormatDevice,
    FormatChoices,
    FormatVariant,
    FormatFlags,
    FormatLabel,
    FormatConfirm
};
struct Browser {
    Workspace state;
    Volumes volumes;
    Presentation presentation;
    struct SystemPolicy {
        struct Readout {
            InfiltratrTemporalPolicyV3 temporal;
            bool fallback{};
            unsigned scheme{};
        };
        Shared result;
        long reader{};
        U64 deadline{}, next{};
        bool dark{};
        ~SystemPolicy() { os::retire_reader(reader); }
    } system_policy;
    void refresh_policy();
    struct PortableReader {
        Shared result;
        long reader{};
        U64 deadline{}, next{};
        ~PortableReader() { os::retire_reader(reader); }
    } portable_reader;
    void refresh_phones();
    bool visible[7]{};
    void check_places();
    Surface screen;
    Images images;
    int fields(int x, int y, int width, const Entry *entry, View kind, Paint style, int hit);
    U64 filter_deadline{}, devices_due{};
    SelectionScope search_scope{};
    bool filtering{}, inline_editor{};
    void dismiss();
    Source preview_image;
    bool image_allowed(View file) const;
    List lists[2];
    Request work, clipboard;
    os::Map queue[8];
    unsigned first_job{}, waiting{};
    Request &pending_job(unsigned n) {
        return *reinterpret_cast<Request *>(queue[(first_job + n) % 8].p);
    }
    void advance_queue();
    void enqueue();
    void retry_transfer();
    void operation_list();
    Exchange exchange;
    bool awaiting_paste{};
    Path paste_target;
    void publish(int format = 0);
    void receive();
    bool decode_clipboard(Request &job) const;
    void transfer_prompt();
    bool gather(Request &r, Op op);
    int down{}, from_x{}, from_y{};
    int key_focus{};
    unsigned first_pane{};
    bool traversing{};
    void traverse(bool backwards);
    bool dragging{}, deferred{}, band{};
    void pointer(Event event, int hit);
    Applications apps;
    Source undo_trash;
    TrashSelection trash_selection;
    void clear_trash();
    bool secondary{}, transfer_tab{};
    Path target_window;
    Name target_focus;
    void request_window(View location, bool transfer = false);
    enum class Read { Location, Open, Choose, Preview, Properties, Link, Access, Defaults, Paste };
    void open_file(bool choose);
    void display_item(bool preview);
    void offer_app(bool choose);
    void look(Read mode);
    bool inspecting{}, archive_preview{};
    Line checksum;
    void inspect_deep(View expected = {}, bool archive = false);
    void choose_app(bool make_default);
    Tab closed[4];
    unsigned closed_count{};
    void pin(View target, bool edit);
    void jump(View target, const Workspace::BookmarkIdentity *identity = nullptr,
              bool in_tab = false, bool in_window = false);
    struct Probe {
        Shared result, paste;
        Path target;
        long pid{};
        U64 begun{};
        bool in_tab{}, in_window{};
        Read mode{};
        void cancel() {
            os::retire_reader(pid);
            pid = 0;
            result.release();
            paste.release();
        }
        ~Probe() { cancel(); }
    } probe;
    void finish_jump();
    void tab_action(int key);
    void crumbs(unsigned side, int left, int width);
    void open_location(View value);
    Shared shared;
    Channel *channel{};
    long worker{}, notifier{};
    U64 worker_started{}, last_notification{};
    int side_scroll{}, side_end{};
    Path catalogue_file;
    void begin_format();
    FormatList formats;
    FormatRequest formatting;
    void format_step(Dialog which);
    Name platform_action;
    Path platform_target;
    Secret password;
    void request_service(View action, View target);
    os::Fd monitor;
    bool running = true, redraw = true, dirty = false, prompt_replace = false;
    unsigned edited_pin{};
    U64 refresh_at{}, save_at{}, last_click{}, last_paint{};
    int last_hit{}, page{}, columns = 1;
    Dialog dialog{};
    Path input, status, composition;
    size_t composing_begin{}, composing_end{};
    int field_x{}, field_y{};
    bool field_visible{};
    void draw_field(int x, int y, int width);
    size_t caret{}, anchor{};
    void edit_field(Event event);
    void paint_field(int x, int y, int width);
    Line title;
    Text<32768> body;
    View places[7]{};
    Path special[7];
    int actions[96]{};
    unsigned action_count{}, menu_pos{};
    int scroll{};
    Tab &tab() { return state.tab(); }
    Pane &pane() { return state.pane(); }
    List &list() { return lists[tab().active]; }
    View path() { return pane().history.path(); }
    void schedule() {
        dirty = true;
        save_at = os::now() + 1200;
    }
    void notice(View line) {
        status.assign(tr(line));
        redraw = true;
    }
    void init(int argc, char **argv, int start, bool snapshot);
    void refresh(bool switch_tab = false);
    void save_view();
    void go(View path, View select = {});
    void step(int delta);
    void new_tab(View path, View focus = {});
    void close_tab();
    void poll();
    void input_event(Event event);
    void activate();
    void prompt(Dialog which, View caption, View initial = {});
    void complete();
    void show(Dialog which, View heading, View message);
    void inspect_item(bool preview);
    void menu();
    void capture(Op operation, bool stash = false);
    void capture_ready(Op op);
    void start();
    void result();
    void paint();
    void draw_list(unsigned side, int left, int width);
    void draw_dialog();
};
inline constexpr int tab_hit = 900, place_hit = 1100, pin_hit = 1200, recent_hit = 1350,
                     menu_hit = 1400, pane_hit = 1600, volume_hit = 1700, row_hit = 1000000,
                     side_stride = 100001, crumb_hit = 1210000, crumb_side = 4096;
inline constexpr Op drop_operation(int key) {
    return !(key & shift) ? Op::Copy : (key & control) ? Op::SymLink : Op::Move;
}
inline constexpr int ctrl(int key) { return key | control; }
inline constexpr int meta(int key) { return key | alt; }
Line summary(U64 bytes);

} // namespace files
