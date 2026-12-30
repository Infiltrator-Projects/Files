// SPDX-License-Identifier: GPL-3.0-or-later
#include "access.hpp"
#include "bus.hpp"
namespace files {
namespace {
using namespace os;
using namespace desktop_bus;
constexpr View root = "/org/a11y/atspi/accessible/root", prefix = "/org/a11y/atspi/accessible/n",
               null_ref = "/org/a11y/atspi/null";
constexpr View accessible = "org.a11y.atspi.Accessible", application = "org.a11y.atspi.Application",
               properties = "org.freedesktop.DBus.Properties", text_iface = "org.a11y.atspi.Text",
               selection_iface = "org.a11y.atspi.Selection";
Line object(int i) {
    Line p;
    if (i <= 0)
        p.assign(i ? null_ref : root);
    else
        p.add(prefix).number(unsigned(i));
    return p;
}
struct Array {
    Message &out;
    size_t offset, begin;
    Array(Message &m, unsigned alignment = 8) : out(m) {
        out.word(0);
        offset = out.used - 4;
        out.align(alignment);
        begin = out.used;
    }
    ~Array() {
        if (out.good) out.set(offset, U32(out.used - begin));
    }
};
struct Bridge {
    Bus bus;
    Name parent_bus;
    Line parent_object;
    U32 app_id{};
    void reference(Message &m, int id) {
        m.align(8);
        m.str(id < 0 ? View{} : bus.unique.view());
        m.str(object(id));
    }
    void parent(Message &m, int id, const Accessible &node) {
        if (id) {
            reference(m, node.parent);
            return;
        }
        m.align(8);
        m.str(parent_bus);
        m.str(parent_object);
    }
    void interfaces(Message &m, const Tree &t, int id) {
        Array list(m, 4);
        m.str(accessible);
        if (!id) m.str(application);
        if (id && t.entry_text.node == unsigned(id)) m.str(text_iface);
        if (t.nodes[id].role == Role::List) m.str(selection_iface);
    }
    static void states(Message &m, const Accessible &node) {
        m.word(8);
        m.word(node.states());
        m.word(0);
    }
    static unsigned children(const Tree &t, int id) {
        unsigned n = 0;
        for (unsigned i = 1; i < t.count; ++i)
            if (t.nodes[i].parent == id) ++n;
        return n;
    }
    static int index_in_parent(const Tree &t, int id) {
        int n = 0;
        for (int i = 1; i < id; ++i)
            if (t.nodes[i].parent == t.nodes[id].parent) ++n;
        return n;
    }
    bool property(Message &m, const Tree &t, int id, View iface, View name) {
        const auto &node = t.nodes[id];
        if (iface == accessible) {
            if (name == "Name") {
                m.sig("s");
                m.str(node.name);
            } else if (name == "Description") {
                m.sig("s");
                m.str(node.detail);
            } else if (name == "Parent") {
                m.sig("(so)");
                parent(m, id, node);
            } else if (name == "ChildCount") {
                m.sig("i");
                m.word(children(t, id));
            } else if (name == "Locale") {
                m.sig("s");
                m.str(message_locale());
            } else if (name == "AccessibleId") {
                m.sig("s");
                m.str(object(id));
            } else
                return false;
        } else if (id && t.entry_text.node == unsigned(id) && iface == text_iface) {
            if (name != "CharacterCount" && name != "CaretOffset") return false;
            m.sig("i");
            m.word(name == "CharacterCount" ? t.entry_text.count : t.entry_text.caret);
        } else if (node.role == Role::List && iface == selection_iface &&
                   name == "NSelectedChildren") {
            unsigned total = 0;
            for (unsigned i = 1; i < t.count; ++i)
                if (t.nodes[i].parent == id && t.nodes[i].selected) ++total;
            m.sig("i");
            m.word(total);
        } else if (!id && iface == application) {
            if (name == "Id") {
                m.sig("i");
                m.word(app_id);
            } else if (name == "ToolkitName") {
                m.sig("s");
                m.str("Files");
            } else if (name == "Version") {
                m.sig("s");
                m.str("1");
            } else if (name == "AtspiVersion") {
                m.sig("s");
                m.str("2.1");
            } else
                return false;
        } else
            return false;
        return true;
    }
    long respond(Reply &request, const Tree &t) {
        auto path = request.path, member = request.member, iface = request.interface;
        Name sender(request.sender);
        if (sender.empty() || !sender.view().starts_with(':')) return -EBADMSG;
        Message out;
        auto reply = [&](View signature) {
            return bus.send(2, sender, {}, {}, {}, signature, out, request.serial);
        };
        auto fail = [&]() {
            Message error;
            error.str("Unknown accessible object, property or method");
            return bus.send(3, sender, {}, {}, "org.freedesktop.DBus.Error.UnknownMethod", "s",
                            error, request.serial);
        };
        auto &body = request.body;
        if (path == "/org/a11y/atspi/cache" && iface == "org.a11y.atspi.Cache" &&
            member == "GetItems") {
            {
                Array cache(out);
                for (unsigned i = 0; i < t.count; ++i) {
                    auto &n = t.nodes[i];
                    size_t saved = out.used;
                    reference(out, int(i));
                    reference(out, 0);
                    parent(out, int(i), n);
                    out.word(index_in_parent(t, int(i)));
                    out.word(children(t, int(i)));
                    interfaces(out, t, int(i));
                    out.str(n.name);
                    out.word(unsigned(n.role));
                    out.str(n.detail);
                    states(out, n);
                    if (!out.good || out.used > 61000) {
                        out.used = saved;
                        out.good = true;
                        break;
                    }
                }
            }
            return reply("a((so)(so)(so)iiassusau)");
        }
        U64 index = 0;
        if (path != root && (!path.starts_with(prefix) ||
                             !parse(part(path, prefix.size()), index) || index >= t.count))
            return fail();
        auto id = int(index);
        auto &n = t.nodes[id];
        if (iface == properties) {
            auto type = body.str();
            if (member == "Get" && request.signature == "ss") {
                auto key = body.str();
                if (!body.done() || !property(out, t, id, type, key)) return fail();
                return reply("v");
            }
            if (!id && member == "Set" && request.signature == "ssv" && type == application &&
                body.str() == "Id" && body.str(true) == "i") {
                auto value = body.take<U32>();
                if (!body.done()) return fail();
                app_id = value;
                return reply("");
            }
            if (member == "GetAll" && body.done()) {
                {
                    Array entries(out);
                    for (auto key : {"Name", "Description", "Parent", "ChildCount", "Locale",
                                     "AccessibleId", "Id", "ToolkitName", "Version", "AtspiVersion",
                                     "NSelectedChildren", "CharacterCount", "CaretOffset"}) {
                        auto saved = out.used;
                        out.align(8);
                        out.str(key);
                        if (!property(out, t, id, type, key)) out.used = saved;
                    }
                }
                return reply("a{sv}");
            }
        }
        if (iface == application && !id) {
            if (member == "GetLocale") {
                out.str(message_locale());
                return reply("s");
            }
            if (member == "GetApplicationBusAddress") {
                out.str("");
                return reply("s");
            }
        }
        if (iface == selection_iface && n.role == Role::List && request.signature == "i") {
            auto which = body.take<U32>();
            if (!body.done()) return fail();
            int child = -1;
            for (unsigned i = 1; i < t.count; ++i)
                if (t.nodes[i].parent == id &&
                    (member != "GetSelectedChild" || t.nodes[i].selected) && !which--) {
                    child = int(i);
                    break;
                }
            if (member == "GetSelectedChild") {
                reference(out, child);
                return reply("(so)");
            }
            if (member == "IsChildSelected") {
                out.word(child >= 0 && t.nodes[child].selected);
                return reply("b");
            }
            return fail();
        }
        if (iface == text_iface && id && t.entry_text.node == unsigned(id)) {
            const auto &f = t.entry_text;
            if (member == "GetNSelections" && body.done()) {
                out.word(f.caret != f.anchor);
                return reply("i");
            }
            if (request.signature != "i" && request.signature != "ii" && request.signature != "iu")
                return fail();
            auto start = body.take<U32>();
            if (member == "GetSelection" && body.done() && !start && f.caret != f.anchor) {
                out.word(min(f.caret, f.anchor));
                out.word(max(f.caret, f.anchor));
                return reply("ii");
            }
            if (member == "GetCharacterAtOffset" && body.done()) {
                out.word(f.character(start));
                return reply("i");
            }
            if (member == "GetText" && request.signature == "ii") {
                auto end = body.take<U32>();
                if (!body.done()) return fail();
                out.str(f.slice(start, min(end, f.count)));
                return reply("s");
            }
            if (member == "GetStringAtOffset" && request.signature == "iu") {
                auto unit = body.take<U32>();
                if (!body.done() || unit > 4) return fail();
                unsigned end = start;
                if (start >= f.count)
                    start = end = f.count;
                else if (!unit)
                    ++end;
                else if (unit == 1) {
                    auto word = [&](unsigned pos) {
                        auto c = f.character(pos);
                        return c >= 128 || digit(char(c)) || c == '_' ||
                               (lower(char(c)) >= 'a' && lower(char(c)) <= 'z');
                    };
                    auto match = word(start);
                    while (start && word(start - 1) == match) --start;
                    while (end < f.count && word(end) == match) ++end;
                } else if (unit == 2) {
                    auto stop = [&](unsigned pos) {
                        auto c = f.character(pos);
                        return c == '.' || c == '?' || c == '!';
                    };
                    while (start && !stop(start - 1)) --start;
                    while (end < f.count && !stop(end)) ++end;
                    if (end < f.count) ++end;
                } else {
                    start = 0;
                    end = f.count;
                }
                out.str(f.slice(start, end));
                out.word(start);
                out.word(end);
                return reply("sii");
            }
            return fail();
        }
        if (iface != accessible) return fail();
        if (member == "GetChildAtIndex" && request.signature == "i") {
            auto which = body.take<U32>();
            if (!body.done()) return fail();
            int choice = -1;
            for (unsigned i = 1; i < t.count; ++i)
                if (t.nodes[i].parent == id && !which--) {
                    choice = int(i);
                    break;
                }
            reference(out, choice);
            return reply("(so)");
        }
        if (!body.done()) return fail();
        if (member == "GetChildren") {
            {
                Array list(out);
                for (unsigned i = 1; i < t.count; ++i)
                    if (t.nodes[i].parent == id) reference(out, int(i));
            }
            return reply("a(so)");
        }
        if (member == "GetApplication") {
            reference(out, 0);
            return reply("(so)");
        }
        if (member == "GetIndexInParent") {
            out.word(index_in_parent(t, id));
            return reply("i");
        }
        if (member == "GetRole") {
            out.word(unsigned(n.role));
            return reply("u");
        }
        if (member == "GetRoleName" || member == "GetLocalizedRoleName") {
            out.str(member == "GetLocalizedRoleName" ? tr(role_name(n.role)) : role_name(n.role));
            return reply("s");
        }
        if (member == "GetState") {
            states(out, n);
            return reply("au");
        }
        if (member == "GetInterfaces") {
            interfaces(out, t, id);
            return reply("as");
        }
        if (member == "GetAttributes") {
            out.dict();
            return reply("a{ss}");
        }
        if (member == "GetRelationSet") {
            out.dict();
            return reply("a(ua(so))");
        }
        return fail();
    }
    long start() {
        Line address(env("AT_SPI_BUS_ADDRESS"));
        Message args;
        Reply answer;
        if (address.empty()) {
            Bus session;
            if (auto rc = session.connect(false, 1500)) return rc;
            if (auto rc = session.call("org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus",
                                       "GetAddress", "", args, answer))
                return rc;
            address.assign(answer.body.str());
            if (!answer.body.done() || answer.signature != "s" || address.empty()) return -EBADMSG;
        }
        if (auto rc = bus.connect(false, 3000, address)) return rc;
        reference(args, 0);
        // Registry implementations may set Application.Id before replying
        // to Embed. Process that scalar property while registration is pending.
        if (auto rc = bus.send(1, "org.a11y.atspi.Registry", root, "org.a11y.atspi.Socket", "Embed",
                               "(so)", args))
            return rc;
        auto serial = bus.serial;
        for (unsigned i = 0; i < 32; ++i) {
            if (auto rc = bus.receive(answer)) return rc;
            if (answer.kind == 1 && answer.interface == properties && answer.member == "Set" &&
                answer.path == root) {
                auto &value = answer.body;
                if (value.str() != application || value.str() != "Id" || value.str(true) != "i")
                    return -EBADMSG;
                app_id = value.take<U32>();
                Name sender(answer.sender);
                Message ok;
                if (!value.done() || bus.send(2, sender, {}, {}, {}, "", ok, answer.serial))
                    return -EIO;
            }
            if (answer.reply != serial) continue;
            if (answer.kind != 2 || answer.signature != "(so)") return -EBADMSG;
            parent_bus.assign(answer.body.str());
            parent_object.assign(answer.body.str());
            return answer.body.done() && !parent_object.empty() && !parent_bus.empty() ? 0
                                                                                       : -EBADMSG;
        }
        return -ETIMEDOUT;
    }
    void event(unsigned i, View name, View detail, U32 active, View value, bool window = false,
               U32 length = 0) {
        Message args;
        args.str(detail);
        args.word(active);
        args.word(length);
        args.sig("s");
        args.str(value);
        args.dict();
        bus.send(4, {}, object(int(i)),
                 window ? "org.a11y.atspi.Event.Window" : "org.a11y.atspi.Event.Object", name,
                 "siiva{sv}", args);
    }
};
} // namespace
void Access::serve(long parent) {
    Bridge bridge;
    Map data(sizeof(Tree));
    if (!data.p || bridge.start()) return;
    auto &tree = *::new (data.p) Tree{};
    unsigned seen = 0, focus = 0;
    bool active = false;
    Text<1024> previous, status;
    EntryText last_field;
    U64 last_update = 0;
    while (parent == sys(__NR_getppid)) {
        auto begin = __atomic_load_n(&pub->sequence, __ATOMIC_ACQUIRE);
        bridge.bus.deadline = now() + 1000;
        if (begin != seen && !(begin & 1)) {
            __builtin_memcpy(&tree, &pub->tree, sizeof tree);
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            if (begin != __atomic_load_n(&pub->sequence, __ATOMIC_ACQUIRE)) continue;
            if (!tree.count || tree.focus >= tree.count || tree.message >= tree.count) continue;
            seen = begin;
            if (active != tree.nodes[1].active) {
                active = tree.nodes[1].active;
                bridge.event(1, "StateChanged", "active", active, "");
                bridge.event(1, active ? "Activate" : "Deactivate", "", 0, tree.nodes[1].name,
                             true);
                if (active) focus = 0;
            }
            const auto &current = tree.nodes[tree.focus];
            if (focus != tree.focus || previous.view() != current.name.view()) {
                if (focus && focus != tree.focus)
                    bridge.event(focus, "StateChanged", "focused", 0, "");
                focus = tree.focus;
                previous = current.name;
                bridge.event(focus, "PropertyChange", "accessible-name", 0, current.name);
                bridge.event(focus, "StateChanged", "focused", 1, "");
            }
            const auto &current_field = tree.entry_text;
            if (current_field.node && current_field.node == focus) {
                if (last_field.node != focus) last_field = {};
                unsigned first = 0;
                while (first < last_field.count && first < current_field.count &&
                       last_field.character(first) == current_field.character(first))
                    ++first;
                auto a = last_field.count, b = current_field.count;
                while (a > first && b > first &&
                       last_field.character(a - 1) == current_field.character(b - 1)) {
                    --a;
                    --b;
                }
                if (a > first)
                    bridge.event(focus, "TextChanged", "delete", first, last_field.slice(first, a),
                                 false, a - first);
                if (b > first)
                    bridge.event(focus, "TextChanged", "insert", first,
                                 current_field.slice(first, b), false, b - first);
                if (last_field.node != focus || last_field.caret != current_field.caret)
                    bridge.event(focus, "TextCaretMoved", "", current_field.caret, "");
                if ((last_field.caret != last_field.anchor ||
                     current_field.caret != current_field.anchor) &&
                    (last_field.anchor != current_field.anchor ||
                     last_field.caret != current_field.caret))
                    bridge.event(focus, "TextSelectionChanged", "", 0, "");
                last_field = current_field;
            } else
                last_field = {};
            auto &message = tree.nodes[tree.message];
            if (status.view() != message.name.view() &&
                (!message.busy || now() - last_update > 1000)) {
                status = message.name;
                last_update = now();
                bridge.event(tree.message, "PropertyChange", "accessible-name", 0, status);
                bridge.event(tree.message, "Announcement", "", 1, status);
            }
        }
        Poll item{bridge.bus.fd.n, 1, 0};
        if (wait(&item, 1, 60) <= 0) continue;
        Reply request;
        if (bridge.bus.receive(request)) break;
        if (request.kind == 1 && bridge.respond(request, tree)) break;
    }
}
} // namespace files
