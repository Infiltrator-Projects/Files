// SPDX-License-Identifier: GPL-3.0-or-later
#include "typeface.hpp"
#include <infiltratr/design.h>
#include <new>
namespace files {
namespace {
unsigned be16(View v, size_t offset) {
    if (offset >= v.size() || v.size() - offset < 2) return 0;
    return 256 * Byte(v[offset]) + Byte(v[offset + 1]);
}
int sign16(View v, size_t offset) { return int(int16_t(be16(v, offset))); }
unsigned be32(View v, size_t offset) { return (be16(v, offset) << 16) | be16(v, offset + 2); }
View table(View v, View name) {
    unsigned count = be16(v, 4);
    if (count > 512 || 12 + 16 * count > v.size()) return {};
    for (unsigned i = 12; i < 12 + 16 * count; i += 16) {
        if (part(v, i, 4) != name) continue;
        size_t offset = be32(v, i + 8), length = be32(v, i + 12);
        if (offset > v.size() || length > v.size() - offset) return {};
        return part(v, offset, length);
    }
    return {};
}
unsigned percent(View raw) {
    while (raw.starts_with(' ') || raw.starts_with('\t'))
        raw.remove_prefix(1);
    while (raw.ends_with(' ') || raw.ends_with('\r'))
        raw.remove_suffix(1);
    U64 integer{};
    if (!parse(field(raw, '.'), integer) || integer > 1000) return 0;
    unsigned value = unsigned(integer) * 100;
    unsigned at = 10;
    for (auto c : raw) {
        if (!digit(c)) return 0;
        value += at * unsigned(c - '0');
        at /= 10;
    }
    return value;
}
struct Point {
    double x, y;
    bool on;
};
Point middle(Point a, Point b) { return {(a.x + b.x) * 0.5, (a.y + b.y) * 0.5, true}; }
struct Transform {
    double xx = 1, xy = 0, yx = 0, yy = 1, x = 0, y = 0;
    Point place(double a, double b, bool on) const {
        return {xx * a + xy * b + x, yx * a + yy * b + y, on};
    }
};
struct Ink {
    const Face &font;
    int w, h;
    // Winding increments on a 4x supersampled grid. One prefix pass per row
    // preserves counters in letters and handles composite outlines.
    int16_t winding[Typography::max_height * 4][Typography::max_width * 4 + 1]{};
    unsigned budget = 4096, parts = 0;
    void edge(Point a, Point b) {
        if (a.y == b.y) return;
        int direction = 1;
        if (a.y > b.y) {
            auto old = a;
            a = b;
            b = old;
            direction = -1;
        }
        for (int y = 0; y < h * 4; ++y) {
            double center = y + 0.5;
            if (center < a.y || center >= b.y) continue;
            double at = a.x + (b.x - a.x) * ((center - a.y) / (b.y - a.y));
            if (at >= 4 * w) continue;
            int column = at <= 0.5 ? 0 : int(at + 0.5);
            winding[y][column] = int16_t(winding[y][column] + direction);
        }
    }
    void curve(Point a, Point b, Point c) {
        Point last = a;
        for (int step = 1; step <= 6; ++step) {
            double t = double(step) / 6, u = 1 - t;
            Point p{u * u * a.x + 2 * u * t * b.x + t * t * c.x,
                    u * u * a.y + 2 * u * t * b.y + t * t * c.y, true};
            edge(last, p);
            last = p;
        }
    }
    void contour(const Point *points, unsigned n) {
        auto current = points[0].on       ? points[0]
                       : points[n - 1].on ? points[n - 1]
                                          : middle(points[n - 1], points[0]);
        auto first = current;
        for (unsigned i = 0; i < n; ++i) {
            auto a = points[i];
            if (a.on) {
                edge(current, a);
                current = a;
            } else {
                auto b = points[(i + 1) % n];
                auto end = b.on ? b : middle(a, b);
                curve(current, a, end);
                current = end;
                if (b.on) ++i;
            }
        }
        edge(current, first);
    }
    bool simple(View v, Transform matrix, unsigned contours) {
        if (contours > 128 || v.size() < 12 + 2 * contours) return false;
        unsigned count = be16(v, 8 + 2 * contours) + 1;
        if (count > 1024 || count > budget) return false;
        budget -= count;
        size_t at = 12 + 2 * contours + be16(v, 10 + 2 * contours);
        Byte flags[1024];
        Point points[1024];
        for (unsigned i = 0; i < count;) {
            if (at >= v.size()) return false;
            Byte f = Byte(v[at++]);
            unsigned repeat = 1;
            if (f & 8) {
                if (at >= v.size()) return false;
                repeat += Byte(v[at++]);
            }
            if (repeat > count - i) return false;
            while (repeat--)
                flags[i++] = f;
        }
        for (unsigned axis = 0; axis < 2; ++axis) {
            int coordinate = 0;
            for (unsigned i = 0; i < count; ++i) {
                bool positive_or_same = flags[i] & (16 << axis);
                if (flags[i] & (2 << axis)) {
                    if (at >= v.size()) return false;
                    coordinate += (positive_or_same ? 1 : -1) * Byte(v[at++]);
                } else if (!positive_or_same) {
                    if (at + 2 > v.size()) return false;
                    coordinate += sign16(v, at);
                    at += 2;
                }
                if (coordinate < -32768 || coordinate > 32767) return false;
                if (!axis)
                    points[i].x = coordinate;
                else
                    points[i] = matrix.place(points[i].x, coordinate, flags[i] & 1);
            }
        }
        unsigned begin = 0;
        for (unsigned i = 0; i < contours; ++i) {
            unsigned end = be16(v, 10 + 2 * i) + 1;
            if (end <= begin || end > count) return false;
            contour(points + begin, end - begin);
            begin = end;
        }
        return begin == count;
    }
    bool draw(unsigned glyph, Transform transform, unsigned depth = 0) {
        if (depth > 8 || ++parts > 32) return false;
        auto data = font.outline(glyph);
        if (data.size() < 10) return false;
        int contours = sign16(data, 0);
        if (contours >= 0) return !contours || simple(data, transform, unsigned(contours));
        size_t at = 10;
        unsigned flags;
        do {
            if (at + 6 > data.size()) return false;
            flags = be16(data, at);
            unsigned component = be16(data, at + 2);
            at += 4;
            if (!(flags & 2)) return false;
            bool words = flags & 1;
            int dx = words ? sign16(data, at) : int8_t(data[at]);
            int dy = words ? sign16(data, at + 2) : int8_t(data[at + 1]);
            at += words ? 4 : 2;
            auto factor = [&]() {
                auto scale = sign16(data, at) / 16384.0;
                at += 2;
                return scale;
            };
            double a = 1, b = 0, c = 0, d = 1;
            if (flags & 8)
                a = d = factor();
            else if (flags & 64) {
                a = factor();
                d = factor();
            } else if (flags & 128) {
                a = factor();
                b = factor();
                c = factor();
                d = factor();
            }
            if (at > data.size()) return false;
            auto origin = transform.place(dx, dy, true);
            Transform next{transform.xx * a + transform.xy * b,
                           transform.xx * c + transform.xy * d,
                           transform.yx * a + transform.yy * b,
                           transform.yx * c + transform.yy * d,
                           origin.x,
                           origin.y};
            if (!draw(component, next, depth + 1)) return false;
        } while (flags & 32);
        return true;
    }
    bool render(U16 ch, Byte *dest) {
        unsigned index = font.lookup(ch);
        auto shape = font.outline(index);
        if (shape.size() < 10 || !index) return false;
        int left = sign16(shape, 2), right = sign16(shape, 6);
        if (right <= left) return false;
        double size = h * 2.82 / font.units;
        double sx = min(size, (4.0 * w - 1) / (right - left));
        Transform matrix{sx, 0, 0, -size, 2.0 * w - sx * (left + right) * 0.5, 3.04 * h};
        if (!draw(index, matrix)) return false;
        for (int y = 0; y < h * 4; ++y) {
            int sum = 0;
            for (int x = 0; x < w * 4; ++x) {
                sum += winding[y][x];
                if (sum) ++dest[(y / 4) * w + x / 4];
            }
        }
        return true;
    }
};
} // namespace
bool Face::load(View path) {
    using namespace os;
    auto file = os::open(path);
    Info before{}, after{};
    if (!file || !inspect(file.n, before) || !regular(before) || before.st_size < 100 ||
        before.st_size > 16 * 1024 * 1024)
        return false;
    if (!bytes.get(before.st_size) || !pread(file.n, bytes.p, bytes.size, 0) ||
        !inspect(file.n, after) || !stable(before, after))
        return false;
    View content(reinterpret_cast<char *>(bytes.p), bytes.size);
    if (be32(content, 0) != 0x10000) return false;
    auto header = table(content, "head"), map = table(content, "cmap");
    auto count = be16(table(content, "maxp"), 4);
    auto em = be16(header, 18);
    auto outlines = table(content, "glyf"), offsets = table(content, "loca");
    auto format = be16(header, 50);
    if (!count || em < 16 || em > 16384 || header.size() < 54 || format > 1 || map.size() < 4 ||
        outlines.empty() || offsets.size() < (count + 1) * (format ? 4 : 2))
        return false;
    auto n = be16(map, 2);
    if (n > 256 || 4 + 8 * n > map.size()) return false;
    for (unsigned i = 4; i < 4 + 8 * n; i += 8) {
        unsigned platform = be16(map, i);
        if (platform != 0 && !(platform == 3 && be16(map, i + 2) == 1)) continue;
        auto sub = part(map, be32(map, i + 4));
        auto size = be16(sub, 2), twice = be16(sub, 6);
        if (be16(sub, 0) != 4 || !twice || twice % 2 || size > sub.size() || size < 16 + 4 * twice)
            continue;
        cmap = part(sub, 0, size);
        glyphs = outlines;
        locations = offsets;
        units = em;
        wide = format;
        glyph_count = count;
        return true;
    }
    return false;
}
unsigned Face::lookup(U16 code) const {
    unsigned n = be16(cmap, 6) / 2;
    for (unsigned i = 0; i < n; ++i) {
        auto end = be16(cmap, 14 + i * 2);
        if (code > end) continue;
        auto start = be16(cmap, 16 + n * 2 + i * 2);
        if (code < start) return 0;
        auto delta = be16(cmap, 16 + n * 4 + i * 2);
        size_t offset = 16 + n * 6 + i * 2;
        auto range = be16(cmap, offset);
        if (!range) return U16(code + delta);
        auto value = be16(cmap, offset + range + 2 * (code - start));
        return value ? U16(value + delta) : 0;
    }
    return 0;
}
View Face::outline(unsigned index) const {
    if (index >= glyph_count) return {};
    auto locate = [&](unsigned i) {
        return wide ? be32(locations, i * 4) : be16(locations, i * 2) * 2;
    };
    auto start = locate(index), end = locate(index + 1);
    if (end < start || end > glyphs.size()) return {};
    return part(glyphs, start, end - start);
}
unsigned text_scale(View resources) {
    auto window = percent(os::env("GDK_SCALE"));
    auto text = percent(os::env("GDK_DPI_SCALE"));
    auto other = percent(os::env("QT_SCALE_FACTOR"));
    unsigned dpi = 0;
    while (!resources.empty()) {
        auto line = field(resources, '\n');
        auto property = field(line, ':');
        if (property == "Xft.dpi" || property == "Xft*Dpi") dpi = percent(line);
    }
    U64 value = 100;
    if (window || text)
        value = U64(window ? window : 100) * (text ? text : 100) / 100;
    else if (other)
        value = other;
    else if (dpi)
        value = (dpi + 48) / 96;
    return unsigned(min(U64(300), max(U64(75), value)));
}
bool Typography::open(View resources, int line_height) {
    auto spec = infiltratr_typography();
    if (!infiltratr_typography_is_valid(spec)) return false;
    scale = text_scale(resources);
    height = min(max_height, max(14, (line_height * int(scale) + 50) / 100));
    width = min(max_width, max(6, (9 * int(scale) + 50) / 100));
    auto load = [&](Face &face, View filename) {
        auto user = join(os::data_home(), "fonts");
        for (View dir : {user.view(), View("/usr/local/share/fonts"),
                         View("/usr/share/fonts/truetype/infiltrator"), View("/usr/share/fonts")})
            if (face.load(join(dir, filename))) return true;
        return false;
    };
    bool ui = load(regular, spec->ui_regular_filename);
    bool bold = load(strong, spec->ui_bold_filename);
    load(brand, spec->brand_regular_filename);
    if (!ui && !regular.load("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf") &&
        !regular.load("/usr/share/fonts/truetype/liberation2/LiberationMono-Regular.ttf"))
        return false;
    if (!bold) strong.load("/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf");
    if (!cache.get(sizeof(Glyph) * 512)) return false;
    ::new (cache.p) Glyph[512]{};
    return true;
}
const Byte *Typography::mask(U16 code, unsigned role) {
    if (!cache.p || code == 32) return nullptr;
    auto &glyph = reinterpret_cast<Glyph *>(cache.p)[(code * 29u + role * 131u) % 512];
    U32 tag = 1 + code + 65536 * role;
    if (glyph.tag != tag) {
        glyph.tag = tag;
        __builtin_memset(glyph.coverage, 0, sizeof glyph.coverage);
        auto &face = role == 2 && brand.units ? brand : role && strong.units ? strong : regular;
        Ink ink{face, width, height};
        if (!ink.render(code, glyph.coverage)) {
            Ink fallback{regular, width, height};
            fallback.render('?', glyph.coverage);
        }
    }
    return glyph.coverage;
}
} // namespace files
