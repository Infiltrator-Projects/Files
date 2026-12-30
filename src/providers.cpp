// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers.hpp"
#include "labels.hpp"
namespace files {
namespace {
constexpr View header = "Files providers 1\n";
constexpr auto filename = "providers-v1";
constexpr View codecs[] = {"",    "png", "bmp",  "jpeg", "mjpeg", "odf", "ooxml",
                           "pdf", "gif", "tiff", "pnm",  "tga",   "ico", "xpm",
                           "xbm", "ani", "icns", "qtif", "svg"};
constexpr View builtin_manifests[] = {
    "1:preview:png:png:png",     "1:preview:bmp:bmp:bmp",     "1:preview:jpg:jpg:jpeg",
    "1:preview:jpeg:jpeg:jpeg",  "1:preview:avi:avi:mjpeg",   "1:preview:odt:odt:odf",
    "1:preview:odp:odp:odf",     "1:preview:ods:ods:odf",     "1:preview:docx:docx:ooxml",
    "1:preview:pptx:pptx:ooxml", "1:preview:xlsx:xlsx:ooxml", "1:preview:pdf:pdf:pdf",
    "1:preview:gif:gif:gif",     "1:preview:tif:tif:tiff",    "1:preview:tiff:tiff:tiff",
    "1:preview:pnm:pnm:pnm",     "1:preview:ppm:ppm:pnm",     "1:preview:pgm:pgm:pnm",
    "1:preview:pbm:pbm:pnm",     "1:preview:tga:tga:tga",     "1:preview:ico:ico:ico",
    "1:preview:jpe:jpe:jpeg",    "1:preview:jfif:jfif:jpeg",  "1:preview:cur:cur:ico",
    "1:preview:xpm:xpm:xpm",     "1:preview:xbm:xbm:xbm",     "1:preview:ani:ani:ani",
    "1:preview:icns:icns:icns",  "1:preview:qtif:qtif:qtif",  "1:preview:qif:qif:qtif",
    "1:preview:svg:svg:svg",     "1:preview:svgz:svgz:svg"};
constexpr unsigned builtin_count = sizeof builtin_manifests / sizeof *builtin_manifests;
struct Provider {
    Text<33> id;
    Text<17> extension;
    Decoder decoder{};
    bool disabled{};
};
struct Registry {
    Provider entries[64];
    unsigned count{};
    long install(View manifest) {
        auto version = field(manifest, ':'), cap = field(manifest, ':'), id = field(manifest, ':'),
             suffix = field(manifest, ':');
        if (version != "1" || cap != "preview") return -EOPNOTSUPP;
        if (!id.size() || id.size() > 32 || suffix.empty() || suffix.size() > 16) return -EINVAL;
        for (auto value : {id, suffix})
            for (char c : value)
                if (!digit(c) && !(c >= 'a' && c <= 'z') && c != '-') return -EINVAL;
        Decoder decoder{};
        for (unsigned i = 1; i < sizeof codecs / sizeof *codecs; ++i)
            if (manifest == codecs[i]) decoder = Decoder(i);
        if (decoder == Decoder::None) return -EOPNOTSUPP;
        for (unsigned i = 0; i < count; ++i)
            if (entries[i].id.view() == id || entries[i].extension.view() == suffix) return -EEXIST;
        if (count == 64) return -E2BIG;
        entries[count++] = {Text<33>(id), Text<17>(suffix), decoder, false};
        return 0;
    }
    long load(RecordFile &file, bool edit) {
        count = 0;
        for (auto builtin : builtin_manifests)
            if (auto rc = install(builtin)) return rc;
        if (auto rc = file.read(filename, edit)) return rc;
        if (!file.found) return 0;
        View s = file.text;
        if (!s.starts_with(header) || !s.ends_with('\n') || s.size() >= 8192) return -EBADMSG;
        s.remove_prefix(header.size());
        while (!s.empty()) {
            auto row = field(s, '\n');
            if (row.starts_with("off:")) {
                bool seen = false;
                for (unsigned i = 0; i < count; ++i)
                    if (entries[i].id.view() == part(row, 4) && !entries[i].disabled)
                        seen = entries[i].disabled = true;
                if (!seen) return -EBADMSG;
            } else if (install(row))
                return -EBADMSG;
        }
        return 0;
    }
    void render(Text<8192> &out, bool list) {
        out.assign(header);
        for (unsigned i = 0; i < count; ++i) {
            auto &p = entries[i];
            if (list || i >= builtin_count)
                out.add("1:preview:")
                    .add(p.id)
                    .ch(':')
                    .add(p.extension)
                    .ch(':')
                    .add(codecs[unsigned(p.decoder)])
                    .ch('\n');
            if (p.disabled) out.add("off:").add(p.id).ch('\n');
        }
    }
};
constinit Registry active;
bool loaded;
} // namespace
void reload_providers() {
    RecordFile file;
    if (active.load(file, false)) active.count = 0;
    loaded = true;
}
Decoder preview_provider(View path) {
    auto dot = path.rfind('.');
    if (dot == path.npos || path.size() - dot > 17) return Decoder::None;
    Text<17> suffix;
    for (auto c : part(path, dot + 1)) suffix.ch(lower(c));
    if (!loaded) reload_providers();
    for (unsigned i = 0; i < active.count; ++i) {
        auto &p = active.entries[i];
        if (!p.disabled && p.extension.view() == suffix) return p.decoder;
    }
    return Decoder::None;
}
long providers(View action, View argument, Text<8192> &report) {
    Registry r;
    RecordFile file;
    auto list = action == "--providers";
    if (auto rc = r.load(file, !list)) return rc;
    if (!list) {
        if (action == "--provider-add") {
            if (auto rc = r.install(argument)) return rc;
        } else {
            unsigned i = 0;
            while (i < r.count && r.entries[i].id.view() != argument) ++i;
            if (i == r.count) return -ENOENT;
            if (action == "--provider-disable" || action == "--provider-enable")
                r.entries[i].disabled = action == "--provider-disable";
            else if (action == "--provider-remove" && i >= builtin_count)
                r.entries[i] = r.entries[--r.count];
            else
                return -EINVAL;
        }
        r.render(report, false);
        if (auto rc = file.save(filename, report)) return rc;
        loaded = false;
    }
    r.render(report, true);
    return report.good ? 0 : -E2BIG;
}
} // namespace files
