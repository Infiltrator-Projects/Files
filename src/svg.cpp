// SPDX-License-Identifier: GPL-3.0-or-later
// Static SVG thumbnails. Parse geometric data only, with no XML entity
// expansion, resource resolver, script engine, fonts, or document callbacks.
#include "raster_formats.hpp"
namespace files {
namespace {
void space(View &s) {
    while (!s.empty() && (Byte(s[0]) <= 32 || s[0] == ',')) s.remove_prefix(1);
}
View trim(View s) {
    space(s);
    while (!s.empty() && Byte(s.back()) <= 32) s.remove_suffix(1);
    return s;
}
bool take(View &s, char c) {
    if (s.empty() || s[0] != c) return false;
    s.remove_prefix(1);
    return true;
}
bool number(View &s, double &v) {
    space(s);
    bool negative = take(s, '-');
    if (!negative) take(s, '+');
    bool point = false, any = false;
    double step = 1;
    v = 0;
    while (!s.empty()) {
        char c = s[0];
        if (c == '.' && !point)
            point = true;
        else if (digit(c)) {
            any = true;
            if (point) {
                step *= 0.1;
                v += (c - '0') * step;
            } else
                v = v * 10 + c - '0';
            if (v > 1e10) return false;
        } else
            break;
        s.remove_prefix(1);
    }
    if (take(s, 'e') || take(s, 'E')) {
        bool down = take(s, '-');
        if (!down) take(s, '+');
        if (s.empty() || !digit(s[0])) return false;
        unsigned scale = 0;
        while (!s.empty() && digit(s[0])) {
            scale = 10 * scale + s[0] - '0';
            if (scale > 20) return false;
            s.remove_prefix(1);
        }
        while (scale--) v *= down ? 0.1 : 10;
    }
    if (negative) v = -v;
    return any && v <= 1e7 && v >= -1e7;
}
bool length(View s, double &v, double relative = 0) {
    if (!number(s, v)) return false;
    s = trim(s);
    if (s == "%" && relative > 0) {
        v *= relative / 100;
        return true;
    }
    return s.empty() || s == "px";
}
bool paint(View s, U32 &colour) {
    if (s.starts_with("rgb(") && s.ends_with(")")) {
        s = part(s, 4, s.size() - 5);
        colour = 255;
        for (int k = 0; k < 3; ++k) {
            double c;
            if (!number(s, c)) return false;
            if (take(s, '%')) c *= 2.55;
            colour = colour * 256 + unsigned(max(0., min(c, 255.)) + .5);
        }
        return trim(s).empty();
    }
    return image_colour(s, colour, true);
}
struct Tag {
    View name;
    struct Attr {
        View key, value;
    };
    Attr fields[48];
    unsigned used{};
    bool end{}, single{};
    bool parse(View s) {
        s = trim(s);
        end = take(s, '/');
        if (s.ends_with("/")) {
            single = true;
            s.remove_suffix(1);
        }
        auto word = [&]() {
            size_t n = 0;
            while (n < s.size() && Byte(s[n]) > 32 && s[n] != '=') ++n;
            View result = part(s, 0, n);
            s.remove_prefix(n);
            space(s);
            return result;
        };
        name = word();
        if (name.empty() || (end && (!s.empty() || single))) return false;
        while (!s.empty()) {
            auto k = word();
            if (k.empty() || !take(s, '=') || used == 48) return false;
            space(s);
            if (s.empty() || (s[0] != '"' && s[0] != '\'')) return false;
            char quote = s[0];
            s.remove_prefix(1);
            if (s.find(quote) == View::npos) return false;
            auto value = trim(field(s, quote));
            space(s);
            if (k == "href" || k == "xlink:href" || k.starts_with("on") || k == "clip-path" ||
                k == "mask" || k == "filter")
                return false;
            fields[used++] = {k, value};
        }
        return true;
    }
    View get(View k) const {
        for (unsigned i = 0; i < used; ++i)
            if (fields[i].key == k) return fields[i].value;
        return {};
    }
    bool dimension(View k, double &value, double relative = 0) const {
        auto v = get(k);
        return v.empty() || length(v, value, relative);
    }
};
struct Point {
    double x{}, y{};
    Point operator+(Point b) const { return {x + b.x, y + b.y}; }
    Point operator-(Point b) const { return {x - b.x, y - b.y}; }
    Point operator*(double v) const { return {x * v, y * v}; }
    bool read(View &s) { return number(s, x) && number(s, y); }
    bool bounded() const { return x >= -1e7 && x <= 1e7 && y >= -1e7 && y <= 1e7; }
};
struct Matrix {
    Point x{1, 0}, y{0, 1}, origin{};
    Point map(Point p) const { return x * p.x + y * p.y + origin; }
    bool transform(View s) {
        while (!s.empty()) {
            auto fn = trim(field(s, '('));
            if (s.find(')') == View::npos) return false;
            auto args = field(s, ')');
            Matrix m;
            if (fn == "matrix") {
                if (!m.x.read(args) || !m.y.read(args) || !m.origin.read(args)) return false;
            } else if (fn == "scale" || fn == "translate") {
                double a, b = 0;
                if (!number(args, a)) return false;
                if (fn == "scale") b = a;
                if (!trim(args).empty() && !number(args, b)) return false;
                if (fn == "scale") {
                    m.x.x = a;
                    m.y.y = b;
                } else
                    m.origin = {a, b};
            } else
                return false;
            if (!trim(args).empty()) return false;
            auto u = x * m.x.x + y * m.x.y, v = x * m.y.x + y * m.y.y;
            origin = map(m.origin);
            x = u;
            y = v;
            if (!x.bounded() || !y.bounded() || !origin.bounded()) return false;
            space(s);
        }
        return true;
    }
};
struct Style {
    Matrix matrix;
    U32 fill = 0xff000000, stroke{};
    double opacity = 1, fill_opacity = 1, stroke_opacity = 1, thickness = 1;
    bool even{};
    bool property(View k, View v) {
        if (k == "fill" || k == "stroke") return paint(v, k == "fill" ? fill : stroke);
        if (k == "fill-rule") {
            even = v == "evenodd";
            return even || v == "nonzero";
        }
        if (k == "stroke-width") return length(v, thickness) && thickness >= 0;
        if (k == "opacity" || k == "fill-opacity" || k == "stroke-opacity") {
            double amount;
            if (!length(v, amount, 1) || amount < 0 || amount > 1) return false;
            if (k == "opacity") opacity *= amount;
            if (k == "fill-opacity") fill_opacity = amount;
            if (k == "stroke-opacity") stroke_opacity = amount;
        }
        if ((k == "display" && v == "none") || (k == "visibility" && v == "hidden")) opacity = 0;
        return true;
    }
    bool apply(const Tag &t) {
        if (!matrix.transform(t.get("transform"))) return false;
        for (unsigned i = 0; i < t.used; ++i)
            if (!property(t.fields[i].key, t.fields[i].value)) return false;
        auto css = t.get("style");
        while (!css.empty()) {
            auto row = field(css, ';');
            auto k = trim(field(row, ':'));
            if (!property(k, trim(row))) return false;
        }
        return true;
    }
};
struct Edge {
    Point a, b;
    bool implicit;
};
struct Geometry {
    static constexpr unsigned limit = 8192;
    Edge *edges;
    Matrix matrix;
    Point first{}, last{};
    unsigned count{};
    bool close(bool implicit) {
        if (first.x == last.x && first.y == last.y) return true;
        if (!line(first)) return false;
        edges[count - 1].implicit = implicit;
        return true;
    }
    bool move(Point p) {
        if (!close(true)) return false;
        last = first = p;
        return p.bounded();
    }
    bool line(Point p) {
        if (count == limit) return false;
        Point a = matrix.map(last), b = matrix.map(p);
        if (!a.bounded() || !b.bounded()) return false;
        edges[count++] = {a, b, false};
        last = p;
        return true;
    }
    bool curve(Point a, Point b, Point c) {
        auto start = last;
        for (unsigned i = 1; i <= 16; ++i) {
            double t = i / 16., u = 1 - t;
            if (!line(start * (u * u * u) + a * (3 * t * u * u) + b * (3 * t * t * u) +
                      c * (t * t * t)))
                return false;
        }
        return true;
    }
    bool path(View s) {
        char command = 0, prior = 0;
        Point control_point;
        while (!s.empty()) {
            if (lower(s[0]) >= 'a' && lower(s[0]) <= 'z') {
                command = s[0];
                s.remove_prefix(1);
            }
            auto op = lower(command);
            auto offset = command == op ? last : Point{};
            if (!prior && op != 'm') return false;
            Point a, b, p;
            if (op == 'z') {
                if (!close(false)) return false;
                command = 0;
            } else if (op == 'h' || op == 'v') {
                p = last;
                double v;
                if (!number(s, v)) return false;
                if (op == 'h')
                    p.x = v + offset.x;
                else
                    p.y = v + offset.y;
                if (!line(p)) return false;
            } else if (op == 'm' || op == 'l') {
                if (!p.read(s)) return false;
                if (op == 'm') {
                    if (!move(p + offset)) return false;
                    command = command == 'M' ? 'L' : 'l';
                } else if (!line(p + offset))
                    return false;
            } else if (op == 'c' || op == 's' || op == 'q' || op == 't') {
                bool cubic = op == 'c' || op == 's';
                if (op == 'c' || op == 'q') {
                    if (!a.read(s)) return false;
                    a = a + offset;
                } else {
                    bool reflect =
                        cubic ? (prior == 'c' || prior == 's') : (prior == 't' || prior == 'q');
                    a = reflect ? last * 2 - control_point : last;
                }
                if (cubic) {
                    if (!b.read(s)) return false;
                    b = b + offset;
                }
                if (!p.read(s)) return false;
                p = p + offset;
                control_point = cubic ? b : a;
                if (!cubic) {
                    b = (p + a * 2) * (1. / 3);
                    a = (last + a * 2) * (1. / 3);
                }
                if (!curve(a, b, p)) return false;
            } else
                return false;
            prior = op;
            space(s);
        }
        return count && close(true);
    }
    bool build(const Tag &t, double w, double h) {
        if (t.name == "path") return path(t.get("d"));
        if (t.name == "polygon" || t.name == "polyline") {
            auto points = t.get("points");
            Point pt;
            if (!pt.read(points) || !move(pt)) return false;
            while (!trim(points).empty())
                if (!pt.read(points) || !line(pt)) return false;
            return close(t.name == "polyline");
        }
        double x = 0, y = 0, a = 0, b = 0;
        if (t.name == "line")
            return t.dimension("x1", x, w) && t.dimension("y1", y, h) && t.dimension("x2", a, w) &&
                   t.dimension("y2", b, h) && move({x, y}) && line({a, b}) && close(true);
        if (t.name == "rect")
            return t.dimension("x", x, w) && t.dimension("y", y, h) && t.dimension("width", a, w) &&
                   t.dimension("height", b, h) && a >= 0 && b >= 0 && move({x, y}) &&
                   line({x + a, y}) && line({x + a, y + b}) && line({x, y + b}) && close(false);
        if (t.name != "circle" && t.name != "ellipse") return false;
        if (!t.dimension("cx", x, w) || !t.dimension("cy", y, h)) return false;
        if (t.name == "circle") {
            if (!t.dimension("r", a, min(w, h))) return false;
            b = a;
        } else if (!t.dimension("rx", a, w) || !t.dimension("ry", b, h))
            return false;
        if (a < 0 || b < 0 || !move({x + a, y})) return false;
        double u = a * .55228474983, v = b * .55228474983;
        return curve({x + a, y + v}, {x + u, y + b}, {x, y + b}) &&
               curve({x - u, y + b}, {x - a, y + v}, {x - a, y}) &&
               curve({x - a, y - v}, {x - u, y - b}, {x, y - b}) &&
               curve({x + u, y - b}, {x + a, y - v}, {x + a, y});
    }
};
struct Canvas {
    static constexpr unsigned max_width = 2 * Raster::max_w, max_height = 2 * Raster::max_h;
    U32 pixels[max_width * max_height];
    Byte ink[max_width * max_height];
    Edge edges[Geometry::limit];
    unsigned w{}, h{};
    double units_w{}, units_h{};
    U64 remaining = 48000000;
    bool view(const Tag &t, Raster &out, Matrix &m) {
        auto box = t.get("viewBox");
        double x = 0, y = 0;
        if (!box.empty() && (!number(box, x) || !number(box, y) || !number(box, units_w) ||
                             !number(box, units_h) || !trim(box).empty()))
            return false;
        double width = units_w, height = units_h;
        if (!t.dimension("width", width, units_w) || !t.dimension("height", height, units_h) ||
            width < 1e-5 || height < 1e-5)
            return false;
        if (t.get("viewBox").empty()) {
            units_w = width;
            units_h = height;
        }
        if (units_w < 1e-5 || units_h < 1e-5) return false;
        double scale = min(Raster::max_w / width, Raster::max_h / height);
        out.width = max(1u, unsigned(width * scale + .5));
        out.height = max(1u, unsigned(height * scale + .5));
        w = out.width * 2;
        h = out.height * 2;
        double sx = w / units_w, sy = h / units_h;
        if (t.get("preserveAspectRatio") != "none") sx = sy = min(sx, sy);
        m = {{sx, 0}, {0, sy}, {(w - units_w * sx) / 2 - x * sx, (h - units_h * sy) / 2 - y * sy}};
        for (unsigned i = 0; i < w * h; ++i) pixels[i] = 0xd0d0d0;
        return true;
    }
    bool work(U64 amount) {
        if (remaining < amount) return false;
        remaining -= amount;
        return true;
    }
    void blend(unsigned i, U32 colour, double alpha) {
        unsigned a = unsigned(255 * alpha + .5);
        U32 rgb = 0;
        for (unsigned shift : {0, 8, 16}) {
            auto foreground = colour >> shift & 255, background = pixels[i] >> shift & 255;
            rgb |= ((foreground * a + background * (255 - a) + 127) / 255) << shift;
        }
        pixels[i] = rgb;
    }
    bool draw(const Tag &tag, const Style &s) {
        Geometry g{edges, s.matrix};
        if (!g.build(tag, units_w, units_h) || !work(U64(h) * (w + g.count))) return false;
        if (s.fill && s.opacity)
            for (unsigned y = 0; y < h; ++y) {
                // Accumulate winding changes in output columns. Offscreen edges
                // still contribute to the winding at the left border.
                int crossings[max_width + 1]{};
                double row = y + .5;
                for (unsigned i = 0; i < g.count; ++i) {
                    auto a = edges[i].a, b = edges[i].b;
                    if ((a.y > row) == (b.y > row)) continue;
                    double x = a.x + (b.x - a.x) * ((row - a.y) / (b.y - a.y));
                    unsigned column = unsigned(max(0., min(x + .5, double(w))));
                    crossings[column] += b.y > a.y ? 1 : -1;
                }
                int winding = 0;
                for (unsigned x = 0; x < w; ++x) {
                    winding += crossings[x];
                    if (s.even ? (winding & 1) : winding)
                        blend(y * w + x, s.fill, s.opacity * s.fill_opacity);
                }
            }
        if (!s.stroke || !s.thickness || !s.opacity) return true;
        __builtin_memset(ink, 0, w * h);
        auto norm = [](Point p) { return p.x * p.x + p.y * p.y; };
        double r2 = (norm(s.matrix.x) + norm(s.matrix.y)) * s.thickness * s.thickness / 8;
        double guard = 1;
        while (guard * guard < r2) guard *= 2;
        auto clip = [](double x, unsigned limit) {
            return unsigned(max(0., min(x, double(limit))));
        };
        for (unsigned i = 0; i < g.count; ++i) {
            if (edges[i].implicit) continue;
            auto a = edges[i].a, b = edges[i].b, d = b - a;
            auto left = clip(min(a.x, b.x) - guard, w), right = clip(max(a.x, b.x) + guard + 1, w);
            auto top = clip(min(a.y, b.y) - guard, h), bottom = clip(max(a.y, b.y) + guard + 1, h);
            if (!work((bottom - top) * (right - left))) return false;
            for (unsigned y = top; y < bottom; ++y)
                for (unsigned x = left; x < right; ++x) {
                    Point delta = Point{x + .5, y + .5} - a;
                    double t =
                        norm(d) ? max(0., min(1., (delta.x * d.x + delta.y * d.y) / norm(d))) : 0;
                    if (norm(delta - d * t) <= r2) ink[y * w + x] = 1;
                }
        }
        for (unsigned i = 0; i < w * h; ++i)
            if (ink[i]) blend(i, s.stroke, s.opacity * s.stroke_opacity);
        return true;
    }
    bool render(View source, Raster &out) {
        struct Layer {
            View element;
            Style style;
        } stack[32]{};
        unsigned depth = 0, tags = 0, drawn = 0;
        bool root = false;
        if (source.starts_with("\xef\xbb\xbf")) source.remove_prefix(3);
        if (source.find('\0') != View::npos || !valid_utf8(source)) return false;
        for (source = trim(source); !source.empty(); source = trim(source)) {
            if (++tags > 32768) return false;
            if (source.starts_with("<!--") || source.starts_with("<?xml ")) {
                View end = source.starts_with("<!--") ? View("-->") : View("?>");
                auto n = source.find(end);
                if (n == View::npos) return false;
                source.remove_prefix(n + end.size());
                continue;
            }
            if (!take(source, '<') || source.find('>') == View::npos) return false;
            Tag t;
            if (!t.parse(field(source, '>'))) return false;
            if (t.end) {
                if (!depth || stack[depth - 1].element != t.name) return false;
                --depth;
                continue;
            }
            Style style;
            if (!depth) {
                if (root || t.name != "svg" || !view(t, out, style.matrix)) return false;
                root = true;
            } else {
                auto &parent = stack[depth - 1];
                if (parent.element != "g" && parent.element != "svg") return false;
                style = parent.style;
                if (t.name == "title" || t.name == "desc") {
                    if (!t.single) {
                        auto n = source.find('<');
                        auto end = t.name == "title" ? View("</title>") : View("</desc>");
                        if (n == View::npos || part(source, n, end.size()) != end) return false;
                        source.remove_prefix(n + end.size());
                    }
                    continue;
                }
            }
            if (!style.apply(t)) return false;
            if (depth && t.name != "g") {
                if (!draw(t, style)) return false;
                ++drawn;
            }
            if (!t.single) {
                if (depth == 32) return false;
                stack[depth++] = {t.name, style};
            }
        }
        if (!drawn || depth) return false;
        for (unsigned y = 0; y < h; y += 2)
            for (unsigned x = 0; x < w; x += 2) {
                unsigned i = y * w + x;
                U32 value = 0;
                for (unsigned shift : {0, 8, 16}) {
                    U32 sum = 0;
                    for (unsigned offset : {0u, 1u, w, w + 1})
                        sum += (pixels[i + offset] >> shift) & 255;
                    value |= ((sum + 2) / 4) << shift;
                }
                out.pixels[(y / 2) * out.width + x / 2] = value;
            }
        return true;
    }
};
} // namespace
bool svg_thumbnail(View source, Raster &out) {
    os::Map buffer(sizeof(Canvas));
    return buffer.p && (::new (buffer.p) Canvas)->render(source, out);
}
} // namespace files
