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
            if (((k == "href" || k == "xlink:href") &&
                 (!value.starts_with("#") || value.size() < 2)) ||
                k.starts_with("on"))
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
    View link() const {
        auto v = get("href");
        if (v.empty()) v = get("xlink:href");
        return part(v, 1);
    }
    View styled(View key) const {
        View value = get(key), text = get("style");
        while (!text.empty()) {
            auto row = field(text, ';');
            if (trim(field(row, ':')) == key) value = trim(row);
        }
        return value;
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
// Reduce the angle before evaluating sine so even rotations of large
// coordinates stay well below one subpixel at thumbnail resolution.
double sine(double degrees) {
    degrees -= 360 * int(degrees / 360);
    if (degrees > 180) degrees -= 360;
    if (degrees < -180) degrees += 360;
    if (degrees > 90) degrees = 180 - degrees;
    if (degrees < -90) degrees = -180 - degrees;
    double t = degrees * 0.017453292519943295, term = t, result = t;
    for (int n = 2; n <= 18; n += 2) {
        term *= -t * t / (n * (n + 1));
        result += term;
    }
    return result;
}
double root_of(double square) {
    if (square <= 0) return 0;
    double root;
    __asm__("sqrtsd %1, %0" : "=x"(root) : "x"(square));
    return root;
}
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
            } else if (fn == "rotate") {
                double angle;
                Point centre;
                if (!number(args, angle) || (!trim(args).empty() && !centre.read(args)))
                    return false;
                m.x = {sine(90 - angle), sine(angle)};
                m.y = {-m.x.y, m.x.x};
                m.origin = centre - m.map(centre);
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
struct Sheet {
    struct Rule {
        View selector, properties;
    };
    Rule entries[128];
    size_t count{}, used{};
    bool read(View text) {
        if (text.size() > 32768 - used || text.find('@') != View::npos ||
            text.find("url(") != View::npos)
            return false;
        used += text.size();
        if (text.starts_with("<![CDATA[") && text.ends_with("]]>"))
            text = part(text, 9, text.size() - 12);
        while (!trim(text).empty()) {
            text = trim(text);
            if (text.starts_with("/*")) {
                auto end = text.find("*/");
                if (end == View::npos) return false;
                text.remove_prefix(end + 2);
                continue;
            }
            auto selectors = field(text, '{');
            if (text.find('}') == View::npos) return false;
            auto props = field(text, '}');
            while (!selectors.empty()) {
                auto key = trim(field(selectors, ','));
                if (key.empty() || key.size() > 128 || count == 128) return false;
                entries[count++] = {key, props};
            }
        }
        return true;
    }
    static bool matches(const Tag &t, View selector, unsigned priority) {
        if (selector[0] == '#') return priority == 2 && part(selector, 1) == t.get("id");
        if (selector[0] != '.') return priority == 0 && (selector == "*" || selector == t.name);
        if (priority != 1) return false;
        auto names = trim(t.get("class"));
        while (!names.empty()) {
            auto end = names.find_first_of(" \r\n\t");
            if (part(selector, 1) == part(names, 0, end)) return true;
            if (end == View::npos) break;
            names = trim(part(names, end));
        }
        return false;
    }
};
View local_ref(View s) {
    if (!s.starts_with("url(#") || !s.ends_with(")") || s.size() < 7) return {};
    return part(s, 5, s.size() - 6);
}
struct Style {
    U64 clips{};
    View ramp, stroke_ramp;
    Matrix matrix;
    U32 fill = 0xff000000, stroke{}, current = 0xff000000;
    bool fill_current{}, stroke_current{};
    double opacity = 1, fill_opacity = 1, stroke_opacity = 1, thickness = 1;
    bool even{};
    bool property(View k, View v) {
        if (v == "inherit") return true;
        if (k == "color") return v == "currentColor" || paint(v, current);
        if (k == "fill" || k == "stroke") {
            auto &use_current = k == "fill" ? fill_current : stroke_current;
            auto &gradient = k == "fill" ? ramp : stroke_ramp;
            gradient = local_ref(v);
            if (!gradient.empty()) {
                use_current = false;
                (k == "fill" ? fill : stroke) = 0xff000000;
                return true;
            }
            use_current = v == "currentColor" || v == "currentcolor";
            return use_current || paint(v, k == "fill" ? fill : stroke);
        }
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
    bool declarations(View css) {
        while (!css.empty()) {
            auto row = field(css, ';');
            auto k = trim(field(row, ':'));
            if (!property(k, trim(row))) return false;
        }
        return true;
    }
    bool apply(const Tag &t, const Sheet &sheet) {
        if (!matrix.transform(t.get("transform"))) return false;
        for (unsigned i = 0; i < t.used; ++i)
            if (!property(t.fields[i].key, t.fields[i].value)) return false;
        for (unsigned rank = 0; rank < 3; ++rank)
            for (size_t j = 0; j < sheet.count; ++j) {
                auto &rule = sheet.entries[j];
                if (Sheet::matches(t, rule.selector, rank) && !declarations(rule.properties))
                    return false;
            }
        if (!declarations(t.get("style"))) return false;
        if (fill_current) fill = current;
        if (stroke_current) stroke = current;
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
    bool curve(Point a, Point b, Point c, unsigned level = 0) {
        // Subdivide where the projected control polygon still bends by
        // more than a fraction of a pixel. Straight runs need just one edge.
        auto flat = [&](Point v) {
            auto d = matrix.x * v.x + matrix.y * v.y;
            return d.x * d.x + d.y * d.y < 0.0625;
        };
        if (level == 9 || (flat(last - a * 2 + b) && flat(a - b * 2 + c))) return line(c);
        Point l = (last + a) * .5, m = (a + b) * .5, r = (b + c) * .5;
        Point u = (l + m) * .5, v = (m + r) * .5;
        return curve(l, u, (u + v) * .5, level + 1) && curve(v, r, c, level + 1);
    }
    bool arc(View &s, Point offset) {
        Point r, end;
        double angle;
        if (!r.read(s) || !number(s, angle)) return false;
        auto flag = [&](bool &bit) {
            space(s);
            bit = take(s, '1');
            return bit || take(s, '0');
        };
        bool large, sweep;
        if (!flag(large) || !flag(sweep) || !end.read(s)) return false;
        end = end + offset;
        if (!end.bounded()) return false;
        if (end.x == last.x && end.y == last.y) return true;
        r.x = __builtin_fabs(r.x);
        r.y = __builtin_fabs(r.y);
        if (min(r.x, r.y) < 1e-10) return line(end);
        // Work on the unit circle. For an undersized ellipse, scale the
        // radii together until the chord fits. SVG 2, appendix B.2.4–5.
        Point ux{sine(90 - angle), sine(angle)}, uy{-ux.y, ux.x};
        Point d = (last - end) * .5;
        Point half{(ux.x * d.x + ux.y * d.y) / r.x, (uy.x * d.x + uy.y * d.y) / r.y};
        auto length_of = [](Point p) { return root_of(p.x * p.x + p.y * p.y); };
        double span = length_of(half);
        if (span < 1e-14) return line(end);
        if (span > 1) {
            r = r * span;
            half = half * (1 / span);
            span = 1;
        }
        auto middle = Point{-half.y, half.x} * ((sweep ? 1. : -1.) / span);
        auto delta = middle * ((large ? 1. : -1.) * root_of(1 - span * span));
        auto centre = (last + end) * .5 + ux * (r.x * delta.x) + uy * (r.y * delta.y);
        auto split = [&](auto &&self, Point a, Point b, unsigned depth) -> bool {
            if (!depth) return line(centre + ux * (r.x * b.x) + uy * (r.y * b.y));
            auto v = a + b;
            double size = length_of(v);
            v = size < 1e-12 ? Point{-a.y, a.x} * (sweep ? 1. : -1.) : v * (1 / size);
            return self(self, a, v, depth - 1) && self(self, v, b, depth - 1);
        };
        if (!split(split, half - delta, middle, 4) || !split(split, middle, half * (-1) - delta, 4))
            return false;
        last = end;
        edges[count - 1].b = matrix.map(end);
        return edges[count - 1].b.bounded();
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
            // A missing final argument leaves the preceding complete segments visible.
            if (count && op != 'z' && s.empty()) break;
            auto offset = command == op ? last : Point{};
            if (!prior && op != 'm') return false;
            Point a, b, p;
            if (op == 'z') {
                if (!close(false)) return false;
                command = 0;
            } else if (op == 'a') {
                if (!arc(s, offset)) return false;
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
struct Gradient {
    struct Colour {
        double offset, alpha;
        U32 value;
    };
    Tag tag;
    Colour stops[32]{};
    unsigned count{};
    bool append(const Tag &t, const Sheet &sheet) {
        if (count == 32) return false;
        Colour c{0, 1, 0xff000000};
        auto colour = t.styled("stop-color"), alpha = t.styled("stop-opacity");
        if (colour == "currentColor") {
            Style style;
            if (!style.apply(tag, sheet) || !style.apply(t, sheet)) return false;
            c.value = style.current;
            colour = {};
        }
        if (!t.dimension("offset", c.offset, 1) || (!colour.empty() && !paint(colour, c.value)) ||
            (!alpha.empty() && !length(alpha, c.alpha, 1)))
            return false;
        c.alpha = c.value ? max(0., min(c.alpha, 1.)) : 0;
        c.offset = max(count ? stops[count - 1].offset : 0., min(1., c.offset));
        stops[count++] = c;
        return true;
    }
};
struct Brush {
    const Gradient *colours{};
    Point step{};
    double bias{};
    U32 sample(unsigned x, unsigned y, double &alpha) const {
        double t = (x + .5) * step.x + (y + .5) * step.y + bias;
        auto stops = colours->stops;
        unsigned k = 0;
        while (k < colours->count && stops[k].offset <= t) ++k;
        if (!k || k == colours->count) {
            auto &v = stops[k ? k - 1 : 0];
            alpha *= v.alpha;
            return v.value;
        }
        auto a = stops[k - 1], b = stops[k];
        double pos = (t - a.offset) / (b.offset - a.offset);
        alpha *= a.alpha + (b.alpha - a.alpha) * pos;
        U32 rgb = 0;
        for (unsigned shift : {0, 8, 16}) {
            double u = a.value >> shift & 255, v = b.value >> shift & 255;
            rgb |= unsigned(u + (v - u) * pos + .5) << shift;
        }
        return rgb;
    }
};
struct Canvas {
    Gradient gradients[64];
    unsigned gradient_count{};
    struct Clip {
        View name;
        Tag shape;
        double opacity = 1;
    };
    Clip clips[64];
    struct ColourMatrix {
        View name;
        double weights[20]{};
    };
    ColourMatrix matrices[16];
    unsigned matrix_count{}, applied_clips{};
    static bool next(View &text, Tag &tag) {
        text = trim(text);
        tag = {};
        return take(text, '<') && text.find('>') != View::npos && tag.parse(field(text, '>'));
    }
    static bool finish(View &text, const Tag &tag) {
        if (tag.single) return true;
        Tag close;
        return next(text, close) && close.end && close.name == tag.name;
    }
    bool definition(const Tag &t, View &text) {
        auto id = t.get("id");
        if (id.empty()) return false;
        if (t.name == "linearGradient") {
            if (gradient_count == 64) return false;
            auto &gradient = gradients[gradient_count++];
            gradient.tag = t;
            if (t.single) return !t.link().empty();
            while (true) {
                Tag stop;
                if (!next(text, stop)) return false;
                if (stop.end) return stop.name == t.name;
                if (stop.name != "stop" || !gradient.append(stop, sheet) || !finish(text, stop))
                    return false;
            }
        }
        Tag child;
        if (t.single || !next(text, child) || child.end) return false;
        if (t.name == "filter") {
            if (matrix_count == 16 || child.name != "feColorMatrix" ||
                child.get("type") != "matrix")
                return false;
            auto &matrix = matrices[matrix_count++];
            matrix.name = id;
            auto numbers = child.get("values");
            for (double &value : matrix.weights)
                if (!number(numbers, value)) return false;
            return trim(numbers).empty() && finish(text, child) && finish(text, t);
        }
        if (clip_count == 64) return false;
        auto &region = clips[clip_count++];
        region.name = id;
        if (t.name == "mask") {
            // Constant-colour rectangular masks may carry a colour matrix
            // that maps source alpha to luminance.
            Tag rect;
            if (child.name != "g" || child.single || !next(text, rect) || rect.name != "rect" ||
                !finish(text, rect) || !finish(text, child) || !finish(text, t))
                return false;
            auto filter = local_ref(child.styled("filter"));
            Style style;
            if (!style.apply(rect, sheet) || !style.ramp.empty()) return false;
            double rgba[4] = {double(style.fill >> 16 & 255) / 255,
                              double(style.fill >> 8 & 255) / 255, double(style.fill & 255) / 255,
                              style.fill ? style.opacity * style.fill_opacity : 0};
            if (!filter.empty()) {
                const ColourMatrix *matrix = nullptr;
                for (unsigned j = 0; j < matrix_count; ++j)
                    if (matrices[j].name == filter) matrix = matrices + j;
                if (!matrix) return false;
                double result[4]{};
                for (unsigned row = 0; row < 4; ++row) {
                    auto weights = matrix->weights + 5 * row;
                    double v = weights[4];
                    for (unsigned j = 0; j < 4; ++j) v += weights[j] * rgba[j];
                    result[row] = max(0., min(1., v));
                }
                __builtin_memcpy(rgba, result, sizeof result);
            }
            region.opacity = rgba[3] * (.2126 * rgba[0] + .7152 * rgba[1] + .0722 * rgba[2]);
            region.shape = rect;
            return true;
        }
        region.shape = child;
        return finish(text, child) && finish(text, t);
    }
    bool constrain(Style &style, View value) {
        if (value.empty() || value == "none") return true;
        auto name = local_ref(value);
        for (unsigned i = 0; i < clip_count; ++i)
            if (clips[i].name == name) {
                if (applied_clips == 64) return false;
                U64 bit = U64(1) << applied_clips++;
                const auto &shape = clips[i].shape;
                Style region;
                region.matrix = style.matrix;
                if (!region.apply(shape, sheet) || !draw(shape, region, bit)) return false;
                style.clips |= bit;
                style.opacity *= clips[i].opacity;
                return true;
            }
        return false;
    }
    unsigned clip_count{};
    Tag shapes[128];
    unsigned shape_count{};
    bool brush(const Style &style, const Geometry &g, Brush &out) const {
        auto ref = style.ramp;
        View transform, units;
        double x = 0, y = 0, x2 = 1, y2 = 0;
        bool ax = false, ay = false, bx = false, by = false;
        for (unsigned j = 0; j < gradient_count && !ref.empty(); ++j) {
            const Gradient *found = nullptr;
            for (unsigned i = 0; i < gradient_count; ++i)
                if (gradients[i].tag.get("id") == ref) {
                    found = gradients + i;
                    break;
                }
            if (!found) return false;
            auto &tag = found->tag;
            if (!out.colours && found->count) out.colours = found;
            if (transform.empty()) transform = tag.get("gradientTransform");
            if (units.empty()) units = tag.get("gradientUnits");
            auto get = [&](View name, bool &set, double &v, double extent) {
                if (set || tag.get(name).empty()) return true;
                set = true;
                return tag.dimension(name, v, units == "userSpaceOnUse" ? extent : 1);
            };
            if (!get("x1", ax, x, units_w) || !get("x2", bx, x2, units_w) ||
                !get("y1", ay, y, units_h) || !get("y2", by, y2, units_h))
                return false;
            ref = tag.link();
        }
        if (!ref.empty() || !out.colours || !g.count) return false;
        Matrix m = style.matrix;
        if (units != "userSpaceOnUse") {
            Point lo = g.edges[0].a, hi = lo;
            for (unsigned i = 0; i < g.count; ++i)
                for (auto p : {g.edges[i].a, g.edges[i].b}) {
                    lo = {min(lo.x, p.x), min(lo.y, p.y)};
                    hi = {max(hi.x, p.x), max(hi.y, p.y)};
                }
            m = {{hi.x - lo.x, 0}, {0, hi.y - lo.y}, lo};
        } else if (!bx)
            x2 = units_w;
        if (!m.transform(transform)) return false;
        double det = m.x.x * m.y.y - m.x.y * m.y.x;
        auto origin = m.map({x, y});
        Point d{x2 - x, y2 - y};
        double scale = det * (d.x * d.x + d.y * d.y);
        if (__builtin_fabs(scale) < 1e-18) {
            out.bias = 1;
            return true;
        }
        // Project through the inverse transform, preserving skewed gradients.
        out.step = {(m.y.y * d.x - m.x.y * d.y) / scale, (m.x.x * d.y - m.y.x * d.x) / scale};
        out.bias = -origin.x * out.step.x - origin.y * out.step.y;
        return out.step.bounded() && __builtin_fabs(out.bias) <= 1e12;
    }
    static constexpr unsigned max_width = 2 * Raster::max_w, max_height = 2 * Raster::max_h;
    U32 pixels[max_width * max_height];
    U64 inside[max_width * max_height]{};
    Byte ink[max_width * max_height];
    Edge edges[Geometry::limit];
    unsigned w{}, h{};
    double units_w{}, units_h{};
    Sheet sheet;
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
    bool draw(const Tag &tag, const Style &s, U64 clipping = 0) {
        Geometry g{edges, s.matrix};
        if (!g.build(tag, units_w, units_h) || !work(U64(h) * (w + g.count))) return false;
        Brush colour;
        if (!clipping && !s.ramp.empty() && !brush(s, g, colour)) return false;
        if (clipping || (s.fill && s.opacity))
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
                    if (!(s.even ? (winding & 1) : winding)) continue;
                    unsigned index = y * w + x;
                    if (clipping) {
                        inside[index] |= clipping;
                        continue;
                    }
                    if ((inside[index] & s.clips) != s.clips) continue;
                    double alpha = s.opacity * s.fill_opacity;
                    U32 value = colour.colours ? colour.sample(x, y, alpha) : s.fill;
                    blend(index, value, alpha);
                }
            }
        if (clipping || !s.stroke || !s.thickness || !s.opacity) return true;
        Brush outline;
        if (!s.stroke_ramp.empty()) {
            Style border = s;
            border.ramp = s.stroke_ramp;
            if (!brush(border, g, outline)) return false;
        }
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
            if (ink[i] && (inside[i] & s.clips) == s.clips) {
                double alpha = s.opacity * s.stroke_opacity;
                auto value = outline.colours ? outline.sample(i % w, i / w, alpha) : s.stroke;
                blend(i, value, alpha);
            }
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
                if (parent.element != "g" && parent.element != "svg" && parent.element != "defs")
                    return false;
                style = parent.style;
                if (t.name == "style") {
                    if (t.single) continue;
                    auto end = source.find("</style>");
                    if (end == View::npos || !sheet.read(trim(part(source, 0, end)))) return false;
                    source.remove_prefix(end + 8);
                    continue;
                }
                if (t.name == "linearGradient" || t.name == "clipPath" || t.name == "mask" ||
                    t.name == "filter") {
                    if (!definition(t, source)) return false;
                    continue;
                }
                if (t.name == "metadata" || t.name == "sodipodi:namedview" ||
                    t.name == "flowRoot") {
                    if (!t.single) {
                        Name ending("</");
                        ending.add(t.name).ch('>');
                        auto pos = source.find(ending.view());
                        if (pos == View::npos) return false;
                        source.remove_prefix(pos + ending.used);
                    }
                    continue;
                }
                if (t.name != "g" && t.name != "use" && !t.get("id").empty() && shape_count < 128)
                    shapes[shape_count++] = t;
                if (parent.element == "defs") {
                    if (!finish(source, t)) return false;
                    continue;
                }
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
            if (!work(sheet.used + 128 * sheet.count) || !style.apply(t, sheet)) return false;
            if (!constrain(style, t.styled("clip-path")) || !constrain(style, t.styled("mask")) ||
                (!t.styled("filter").empty() && t.styled("filter") != "none"))
                return false;
            if (depth && t.name != "g" && t.name != "defs") {
                const Tag *geometry = &t;
                if (t.name == "use") {
                    double x = 0, y = 0;
                    if (!t.dimension("x", x, units_w) || !t.dimension("y", y, units_h))
                        return false;
                    style.matrix.origin = style.matrix.map({x, y});
                    geometry = nullptr;
                    for (unsigned i = 0; i < shape_count; ++i)
                        if (shapes[i].get("id") == t.link()) {
                            geometry = &shapes[i];
                            break;
                        }
                    if (!geometry || !style.apply(*geometry, sheet)) return false;
                }
                if (!draw(*geometry, style)) return false;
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
