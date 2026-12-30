// SPDX-License-Identifier: GPL-3.0-or-later
#include "presentation.hpp"
#include <infiltratr/arithmetic.h>
namespace files {
using namespace os;
namespace {
U64 big(const Byte *p, size_t n = 4) {
    U64 x = 0;
    while (n--)
        x = (x << 8) | *p++;
    return x;
}
long instant(const Byte *p, size_t n) {
    return n == 4 ? long(std::int32_t(big(p))) : long(big(p, 8));
}
bool load_zone(Presentation &v) {
    auto tz = env("TZ");
    Path path;
    if (tz.starts_with(':')) tz.remove_prefix(1);
    if (tz == "UTC" || tz == "UTC0" || tz == "Etc/UTC" || tz == "GMT") {
        v.explicit_utc = true;
        return true;
    }
    if (tz.empty())
        path.assign("/etc/localtime");
    else {
        if (tz.starts_with('/') || tz.find("..") != View::npos ||
            tz.find_first_of("\\\r\n") != View::npos)
            return false;
        path.add("/usr/share/zoneinfo/").add(tz);
    }
    // System zoneinfo files can be symlinks. Only read an ordinary, bounded
    // file from the machine's trusted database. No arbitrary TZ file paths.
    Fd file(sys(__NR_openat, AT_FDCWD, path.c(), O_RDONLY | O_CLOEXEC | O_NONBLOCK, 0));
    Info id{}, system{};
    if (!file || !inspect(file.n, id) || !regular(id) ||
        (id.st_uid && (os::stat("/usr/share/zoneinfo", system) || !folder(system) ||
                       system.st_uid != id.st_uid || (system.st_mode & 0022))) ||
        id.st_mode & 0022 || id.st_size < 50 || id.st_size > 1024 * 1024 ||
        !v.zone.get(size_t(id.st_size)) || !pread(file.n, v.zone.p, v.zone.size, 0))
        return false;
    size_t pos = 0;
    for (int width = 4; width <= 8; width += 4) {
        if (v.zone.size - pos < 44) return false;
        auto h = v.zone.p + pos;
        if (__builtin_memcmp(h, "TZif", 4) ||
            !(h[4] == 0 || h[4] == '2' || h[4] == '3' || h[4] == '4'))
            return false;
        auto gmt = big(h + 20), std = big(h + 24), leaps = big(h + 28), n = big(h + 32),
             k = big(h + 36), strings = big(h + 40);
        if (!k || k > 256 || leaps || n > 65536 || (gmt && gmt != k) || (std && std != k))
            return false;
        size_t extent = 44 + n * (width + 1) + k * 6 + strings + std + gmt;
        if (extent > v.zone.size - pos) return false;
        pos += extent;
        if (h[4] && width == 4) continue;
        if (width == 8 && pos + 2 <= v.zone.size && v.zone.p[pos] == '\n' &&
            v.zone.p[v.zone.size - 1] == '\n')
            v.future = View(reinterpret_cast<char *>(v.zone.p + pos + 1), v.zone.size - pos - 2);
        v.records = h + 44;
        v.indices = v.records + n * width;
        v.offsets = v.indices + n;
        v.count = n;
        v.types = k;
        v.bytes = size_t(width);
        for (size_t i = 0; i < n; ++i)
            if (v.indices[i] >= k || (i && instant(v.records + i * width, width) <=
                                               instant(v.records + (i - 1) * width, width)))
                return false;
        for (size_t i = 0; i < k; ++i) {
            long delta = instant(v.offsets + i * 6, 4);
            if (delta < -86400 || delta > 86400 || v.offsets[i * 6 + 4] > 1 ||
                v.offsets[i * 6 + 5] >= strings)
                return false;
        }
        return true;
    }
    return false;
}
} // namespace
void Presentation::load() {
    future = {};
    zone.release();
    records = indices = offsets = nullptr;
    explicit_utc = fallback = false;
    civil = load_zone(*this);
    infiltratr_temporal_policy_v3_default(&policy);
    auto cfg = env("XDG_CONFIG_HOME");
    Path dir = cfg.starts_with('/') ? Path(cfg) : join(home(), ".config");
    auto file = os::open(join(join(dir, "infiltrator"), "presentation.conf"));
    if (!file && file.n == -ENOENT) return;
    Info s{};
    char raw[1024]{};
    InfiltratrTemporalPolicyV3 parsed{};
    if (!file || !inspect(file.n, s) || !regular(s) || !owned(s) || s.st_size <= 0 ||
        s.st_size >= long(sizeof raw) || !pread(file.n, raw, s.st_size, 0) ||
        View(raw, size_t(s.st_size)).find('\0') != View::npos ||
        !infiltratr_temporal_policy_v3_parse(raw, &parsed)) {
        fallback = true;
        return;
    }
    policy = parsed;
    View mode = policy.clock_mode;
    if (View(policy.calendar) != "gregorian" ||
        (mode != "standard" && mode != "standard-12" && mode != "standard-24"))
        fallback = true;
}
bool Presentation::offset(long epoch, long &seconds) const {
    seconds = 0;
    if (!civil) return false;
    if (explicit_utc) return true;
    size_t low = 0, high = count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (instant(records + middle * bytes, bytes) <= epoch)
            low = middle + 1;
        else
            high = middle;
    }
    // Slim TZif files can rely on the recurrence footer even for contemporary years.
    if (low == count && (!count || epoch > instant(records + (count - 1) * bytes, bytes))) {
        if (!future.empty()) return seasonal_offset(future, epoch, seconds);
        if (count && types > 1) return false;
    }
    seconds = instant(offsets + (low ? indices[low - 1] : 0) * 6, 4);
    return true;
}
Line Presentation::show(long epoch, bool detail) const {
    long delta = 0;
    bool local = offset(epoch, delta);
    std::int64_t adjusted{};
    if (!infiltratr_i64_add_checked(epoch, delta, &adjusted)) return Line("-");
    auto out = timestamp(adjusted);
    if (out.used != 16) return out;
    bool twelve = View(policy.clock_mode) == "standard-12";
    unsigned h = (out.data[11] - '0') * 10 + (out.data[12] - '0');
    if (twelve) {
        unsigned display = h % 12 ? h % 12 : 12;
        out.data[11] = char('0' + display / 10);
        out.data[12] = char('0' + display % 10);
    }
    if (detail || policy.show_seconds) out.ch(':').number(U64((adjusted % 60 + 60) % 60), 10, 2);
    if (twelve) out.add(h < 12 ? " AM" : " PM");
    if (detail) {
        out.add(" UTC");
        if (local && delta) {
            out.ch(delta < 0 ? '-' : '+');
            if (delta < 0) delta = -delta;
            out.number(U64(delta / 3600), 10, 2).ch(':').number(U64(delta / 60 % 60), 10, 2);
        }
    } else if (!local || explicit_utc)
        out.ch('Z');
    return out;
}
} // namespace files
