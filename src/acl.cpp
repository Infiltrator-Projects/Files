// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.hpp"
#include <linux/posix_acl.h>
#include <linux/posix_acl_xattr.h>
namespace files {
using namespace os;
namespace {
// The Linux xattr ABI is little endian, as is the supported amd64 target.
struct Rules {
    posix_acl_xattr_header header{POSIX_ACL_XATTR_VERSION};
    posix_acl_xattr_entry entries[128]{};
    unsigned used{};
    size_t bytes() const { return sizeof(header) + sizeof(entries[0]) * used; }
    bool valid() const {
        unsigned required = 0;
        bool named = false, mask = false;
        for (unsigned i = 0; i < used; ++i) {
            auto [tag, perm, id] = entries[i];
            if (perm > 7) return false;
            bool has_id = tag == ACL_USER || tag == ACL_GROUP;
            if (has_id == (id == ~U32(0))) return false;
            if (i && (tag < entries[i - 1].e_tag ||
                      (tag == entries[i - 1].e_tag && (!has_id || entries[i - 1].e_id >= id))))
                return false;
            if (has_id)
                named = true;
            else if (tag == ACL_MASK)
                mask = true;
            else if (tag == ACL_USER_OBJ || tag == ACL_GROUP_OBJ || tag == ACL_OTHER)
                required |= tag;
            else
                return false;
        }
        return required == (ACL_USER_OBJ | ACL_GROUP_OBJ | ACL_OTHER) && (!named || mask);
    }
    bool parse_rules(View spec) {
        if (spec.ends_with(',')) return false;
        while (!spec.empty()) {
            if (used == 128) return false;
            auto row = field(spec, ',');
            auto kind = field(row, ':'), who = field(row, ':');
            U64 id = ~U32(0);
            if (!who.empty() && ((kind != "u" && kind != "g") || !parse(who, id) || id >= ~U32(0)))
                return false;
            unsigned tag = kind == "u"   ? (who.empty() ? ACL_USER_OBJ : ACL_USER)
                           : kind == "g" ? (who.empty() ? ACL_GROUP_OBJ : ACL_GROUP)
                           : kind == "m" ? ACL_MASK
                           : kind == "o" ? ACL_OTHER
                                         : 0;
            if (!tag || row.size() != 3) return false;
            unsigned perm = 0;
            for (unsigned j = 0; j < 3; ++j) {
                if (row[j] == "rwx"[j])
                    perm |= 4 >> j;
                else if (row[j] != '-')
                    return false;
            }
            entries[used++] = {U16(tag), U16(perm), U32(id)};
        }
        return valid();
    }
};
const char *key(bool defaults) {
    return defaults ? "system.posix_acl_default" : "system.posix_acl_access";
}
void rights(Path &out, unsigned mask) {
    for (unsigned i = 0; i < 3; ++i) out.ch(mask & (4 >> i) ? "rwx"[i] : '-');
}
} // namespace
long acl_text(int fd, const Info &id, bool defaults, Path &out) {
    out.reset();
    if ((!folder(id) && defaults) || (!folder(id) && !regular(id))) return -EINVAL;
    Rules acl;
    auto n = sys(__NR_fgetxattr, fd, key(defaults), &acl.header,
                 sizeof(acl.header) + sizeof(acl.entries));
    if (n == -ENODATA) {
        if (defaults) {
            out.add("none");
            return 0;
        }
        out.add("u::");
        rights(out, id.st_mode >> 6);
        out.add(",g::");
        rights(out, id.st_mode >> 3);
        out.add(",o::");
        rights(out, id.st_mode);
        return 0;
    }
    if (n < 0) return n;
    if (n < 4 || (n - 4) % 8 || acl.header.a_version != POSIX_ACL_XATTR_VERSION) return -EBADMSG;
    acl.used = unsigned(n - 4) / 8;
    if (!acl.valid()) return -EBADMSG;
    for (unsigned i = 0; i < acl.used; ++i) {
        auto [tag, perm, who] = acl.entries[i];
        if (i) out.ch(',');
        out.ch(tag == ACL_USER_OBJ || tag == ACL_USER     ? 'u'
               : tag == ACL_GROUP_OBJ || tag == ACL_GROUP ? 'g'
               : tag == ACL_MASK                          ? 'm'
                                                          : 'o')
            .ch(':');
        if (who != ~U32(0)) out.number(who);
        rights(out.ch(':'), perm);
    }
    return out.good ? 0 : -E2BIG;
}
long edit_acl(int fd, const Info &s, bool defaults, View text, Outcome &result) {
    if ((s.st_mode & 07000) || (defaults && !folder(s))) return -EINVAL;
    Rules acl;
    bool clear = defaults && text == "none";
    if (!clear && !acl.parse_rules(text)) return -EINVAL;
    Info now{};
    if (!inspect(fd, now) || !stable(now, s) || now.st_uid != s.st_uid || now.st_gid != s.st_gid ||
        now.st_ctime != s.st_ctime || now.st_ctime_nsec != s.st_ctime_nsec)
        return -ESTALE;
    auto rc = clear ? sys(__NR_fremovexattr, fd, key(true))
                    : sys(__NR_fsetxattr, fd, key(defaults), &acl.header, acl.bytes(), 0);
    if (rc && !(clear && rc == -ENODATA)) return rc;
    result.uncertain = true;
    Path readback;
    if (sys(__NR_fsync, fd) || !inspect(fd, now) || !same(now, s) ||
        acl_text(fd, now, defaults, readback))
        return -EIO;
    Rules check;
    if (clear ? readback.view() != "none"
              : (!check.parse_rules(readback) || acl.used != check.used ||
                 __builtin_memcmp(acl.entries, check.entries, acl.used * sizeof(acl.entries[0]))))
        return -EIO;
    result.uncertain = false;
    return 0;
}
} // namespace files
