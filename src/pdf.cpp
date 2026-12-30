// SPDX-License-Identifier: GPL-3.0-or-later
#include "images.hpp"

namespace files {
namespace {
// Read the first page's own /Thumb through the classic cross-reference table.
// Never search arbitrary streams for a picture or render page instructions.
bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || !c; }
bool delimiter(char c) { return space(c) || View("()<>[]{}/%").find(c) != View::npos; }
struct Reader {
    View data;
    void skip() {
        while (!data.empty()) {
            if (space(data.front())) {
                data.remove_prefix(1);
            } else if (data.front() == '%') {
                data = part(data, data.find_first_of("\r\n"));
            } else
                break;
        }
    }
    View token() {
        skip();
        if (data.empty()) return {};
        size_t n = 1;
        char c = data.front();
        if (c == '(') {
            unsigned depth = 1;
            while (n < data.size() && depth) {
                char x = data[n++];
                if (x == '\\')
                    ++n;
                else if (x == '(')
                    ++depth;
                else if (x == ')')
                    --depth;
            }
            if (depth || n > data.size()) return {};
        } else if (c == '<' && !data.starts_with("<<")) {
            n = data.find('>');
            if (n == View::npos) return {};
            ++n;
        } else if (data.starts_with("<<") || data.starts_with(">>"))
            n = 2;
        else if (c == '/' || !delimiter(c)) {
            while (n < data.size() && !delimiter(data[n])) ++n;
        }
        View result = part(data, 0, n);
        data.remove_prefix(n);
        return result;
    }
    bool number(U64 &n) { return parse(token(), n); }
    bool reference(U64 &id) { return number(id) && id && token() == "0" && token() == "R"; }
    bool value(unsigned depth = 0) {
        if (depth > 12) return false;
        View name = token();
        if (name.empty() || name == ">>" || name == "]") return false;
        if (name == "<<" || name == "[") {
            View end = name == "<<" ? ">>" : "]";
            for (unsigned i = 0; i < 32768; ++i) {
                skip();
                if (data.starts_with(end)) {
                    data.remove_prefix(end.size());
                    return true;
                }
                if (!value(depth + 1)) return false;
            }
            return false;
        }
        U64 id{};
        if (parse(name, id)) {
            Reader look = *this;
            if (look.token() == "0" && look.token() == "R") *this = look;
        }
        return true;
    }
};

struct Dictionary {
    struct Item {
        View name, value;
    };
    Item entries[64];
    unsigned count{};
    View get(View name) const {
        for (unsigned i = 0; i < count; ++i)
            if (entries[i].name == name) return entries[i].value;
        return {};
    }
    bool read(Reader &r) {
        count = 0;
        if (r.token() != "<<") return false;
        for (;;) {
            auto name = r.token();
            if (name == ">>") return true;
            if (count == 64 || !name.starts_with('/') || name.find('#') != View::npos ||
                !get(name).empty())
                return false;
            r.skip();
            View before = r.data;
            if (!r.value()) return false;
            entries[count++] = {name, part(before, 0, before.size() - r.data.size())};
        }
    }
};

struct Document {
    View file, table;
    U64 size{}, boundary{};
    bool object(U64 id, Reader &out) const {
        if (!id || id >= size) return false;
        auto entry = part(table, id * 20, 20);
        U64 offset{}, actual{};
        if (entry.size() != 20 || part(entry, 10, 8) != " 00000 n" ||
            !parse(part(entry, 0, 10), offset) || offset >= boundary)
            return false;
        out.data = part(file, offset, boundary - offset);
        return out.number(actual) && actual == id && out.token() == "0" && out.token() == "obj";
    }
    bool first_thumbnail(Reader &image, Dictionary &dict) {
        if (!file.starts_with("%PDF-1.")) return false;
        auto at = file.rfind("startxref");
        if (at == View::npos) return false;
        Reader end{part(file, at + 9)};
        if (!end.number(boundary) || boundary >= at) return false;
        while (!end.data.empty() && space(end.data.front())) end.data.remove_prefix(1);
        while (!end.data.empty() && space(end.data.back())) end.data.remove_suffix(1);
        if (end.data != "%%EOF") return false;
        Reader r{part(file, boundary, at - boundary)};
        if (r.token() != "xref" || r.token() != "0" || !r.number(size) || size < 4 || size > 65536)
            return false;
        r.skip();
        if (r.data.size() < 20 * size) return false;
        table = part(r.data, 0, 20 * size);
        r.data.remove_prefix(20 * size);
        U64 declared{}, id{};
        if (r.token() != "trailer" || !dict.read(r) || !parse(dict.get("/Size"), declared) ||
            declared != size || !dict.get("/Encrypt").empty() || !dict.get("/Prev").empty() ||
            !dict.get("/XRefStm").empty() || !Reader{dict.get("/Root")}.reference(id) ||
            !object(id, r) || !dict.read(r) || dict.get("/Type") != "/Catalog" ||
            !Reader{dict.get("/Pages")}.reference(id))
            return false;
        for (unsigned depth = 0; depth < 16; ++depth) {
            if (!object(id, r) || !dict.read(r) || r.token() != "endobj") return false;
            if (dict.get("/Type") == "/Page" && depth)
                return Reader{dict.get("/Thumb")}.reference(id) && object(id, image) &&
                       dict.read(image);
            if (dict.get("/Type") != "/Pages") return false;
            Reader kids{dict.get("/Kids")};
            if (kids.token() != "[" || !kids.reference(id)) return false;
        }
        return false;
    }
};
} // namespace
bool pdf_thumbnail(os::Map &bytes, Raster &out) {
    Document doc{View(reinterpret_cast<const char *>(bytes.p), bytes.size), {}};
    Reader stream{};
    Dictionary dict{};
    if (!doc.first_thumbnail(stream, dict) || dict.get("/Subtype") != "/Image" ||
        dict.get("/BitsPerComponent") != "8" || !dict.get("/DecodeParms").empty() ||
        !dict.get("/Decode").empty() || !dict.get("/F").empty() || !dict.get("/SMask").empty() ||
        !dict.get("/Mask").empty() || stream.token() != "stream")
        return false;
    if (stream.data.starts_with('\r')) stream.data.remove_prefix(1);
    if (!stream.data.starts_with('\n')) return false;
    stream.data.remove_prefix(1);
    U64 width{}, height{}, length{};
    if (!parse(dict.get("/Width"), width) || !parse(dict.get("/Height"), height) || !width ||
        !height || width > 4096 || height > 4096 || width * height > 1048576)
        return false;
    if (!parse(dict.get("/Length"), length)) {
        U64 id{};
        Reader r{};
        if (!Reader{dict.get("/Length")}.reference(id) || !doc.object(id, r) || !r.number(length) ||
            r.token() != "endobj")
            return false;
    }
    if (!length || length > stream.data.size()) return false;
    auto p = reinterpret_cast<const Byte *>(stream.data.data());
    stream.data.remove_prefix(length);
    if (stream.token() != "endstream" || stream.token() != "endobj") return false;
    auto colour = dict.get("/ColorSpace"), filter = dict.get("/Filter");
    if (colour != "/DeviceRGB" && colour != "/DeviceGray") return false;
    if (filter == "/DCTDecode") return jpeg_thumbnail(p, length, out);
    unsigned components = colour == "/DeviceGray" ? 1 : 3;
    size_t total = width * height * components;
    os::Map unpacked;
    if (filter == "/FlateDecode") {
        if (!unpacked.get(total) || !inflate_zlib(p, length, unpacked.p, total)) return false;
        p = unpacked.p;
    } else if (!filter.empty() || total != length)
        return false;
    out.width = unsigned(min(U64(Raster::max_w), max(U64(1), width * Raster::max_h / height)));
    out.height = unsigned(min(U64(Raster::max_h), max(U64(1), height * Raster::max_w / width)));
    for (unsigned y = 0; y < out.height; ++y)
        for (unsigned x = 0; x < out.width; ++x) {
            auto row = (2 * y + 1) * height / (2 * out.height),
                 column = (2 * x + 1) * width / (2 * out.width);
            auto rgb = p + (row * width + column) * components;
            out.pixels[y * out.width + x] = components == 1
                                                ? rgb[0] * 0x010101u
                                                : (U32(rgb[0]) << 16) | (U32(rgb[1]) << 8) | rgb[2];
        }
    return true;
}
} // namespace files
