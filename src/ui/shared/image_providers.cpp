// SPDX-License-Identifier: GPL-3.0-or-later
#include "image_providers.hpp"
#include "file_providers_v1.h"
#include <infiltratr/graphics.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace infiltrator::files::desk {
namespace {
struct Providers {
    struct Module {
        std::shared_ptr<void> library;
        const InfiltratrImageProviderV1 *api;
    };
    std::vector<Module> modules;
    std::unordered_set<std::string> suffixes;

    Providers()
    {
        namespace fs = std::filesystem;
        // Exactly the same directory and Image v1 entry point as Image Viewer.
        constexpr auto directory = "/System/Resources/DataTypes/Images";
        std::error_code error;
        std::vector<fs::path> paths;
        for (fs::directory_iterator it(directory, error), end;
             !error && it != end; it.increment(error)) {
            std::error_code ec;
            if (it->path().extension() == ".so" && it->is_regular_file(ec))
                paths.push_back(it->path());
        }
        std::sort(paths.begin(), paths.end());
        for (const auto &path : paths) {
            auto *handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
            if (handle == nullptr) continue;
            std::shared_ptr<void> library(handle, dlclose);
            const auto entry = reinterpret_cast<InfiltratrImageProviderEntryV1>(
                dlsym(handle, INFILTRATR_IMAGE_PROVIDER_SYMBOL));
            const auto *api = entry != nullptr ? entry() : nullptr;
            if (!infiltratr_image_provider_v1_valid(api)) continue;
            modules.push_back({std::move(library), api});
            std::string list(api->extensions);
            for (char &c : list)
                c = (c == ',' || c == ';' || c == '|') ? ' ' : g_ascii_tolower(c);
            std::istringstream words(list);
            for (std::string suffix; words >> suffix;) {
                suffix.erase(0, suffix.find_first_not_of("*."));
                if (!suffix.empty()) suffixes.insert(suffix);
            }
        }
    }
};

const Providers &providers()
{
    static const Providers installed;
    return installed;
}

struct Input {
    std::span<const guint8> bytes;
    GCancellable *cancel;

    static int32_t read(void *context, uint64_t offset, void *destination, size_t count)
    {
        const auto &input = *static_cast<Input *>(context);
        if (input.cancel && g_cancellable_is_cancelled(input.cancel))
            return INFILTRATR_FILE_CANCELLED;
        if (offset > input.bytes.size() || count > input.bytes.size() - offset)
            return INFILTRATR_FILE_LIMIT;
        if (count != 0) {
            if (destination == nullptr) return INFILTRATR_FILE_INVALID;
            std::memcpy(destination, input.bytes.data() + offset, count);
        }
        return INFILTRATR_FILE_OK;
    }
};
} // namespace

bool image_candidate(const char *name, const char *type)
{
    if (type && g_str_has_prefix(type, "image/")) return true;
    const auto *dot = name ? std::strrchr(name, '.') : nullptr;
    if (!dot || !dot[1]) return false;
    std::string suffix(dot + 1);
    for (auto &c : suffix) c = g_ascii_tolower(c);
    return providers().suffixes.contains(suffix);
}

GdkPixbuf *decode_image(std::span<const guint8> bytes, int max_width, int max_height,
                        bool thumbnail, GCancellable *cancel, GError **error)
{
    Input input{bytes, cancel};
    const InfiltratrFileSourceV1 source{&input, bytes.size(), Input::read, nullptr};
    const char *matched = nullptr;
    for (const auto &module : providers().modules) {
        if (cancel && g_cancellable_set_error_if_cancelled(cancel, error)) return nullptr;
        const auto *api = module.api;
        if (api->probe(&source) != INFILTRATR_FILE_OK) continue;
        matched = api->name;
        void *handle = nullptr;
        InfiltratrImageInfoV1 info{};
        const auto status = api->open(&source, &handle, &info);
        std::unique_ptr<void, InfiltratrFileCloseV1> reader(handle, api->close);
        if (status != INFILTRATR_FILE_OK || !reader) continue;
        auto [w, h] = info.size;
        if ((w == 0) != (h == 0)) continue;
        if (!w) w = h = 1024; // Scalable picture without intrinsic dimensions.
        const double factor = std::min({1.0, static_cast<double>(max_width) / w,
                                        static_cast<double>(max_height) / h});
        const int width = std::max(1, static_cast<int>(w * factor + 0.5));
        const int height = std::max(1, static_cast<int>(h * factor + 0.5));
        const auto columns = static_cast<std::size_t>(width);
        const auto rows = static_cast<std::size_t>(height);
        std::vector<uint32_t> argb(columns * rows);
        InfiltratrSurface surface{columns, rows, argb.size(), argb.data()};
        if (cancel && g_cancellable_set_error_if_cancelled(cancel, error)) return nullptr;
        if (!(thumbnail && api->thumbnail &&
              api->thumbnail(handle, &surface) == INFILTRATR_FILE_OK) &&
            api->render(handle, &surface) != INFILTRATR_FILE_OK) continue;
        // GTK receives the completed pixels only. The module owns all format decoding.
        auto *pixels = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, width, height);
        if (!pixels) break;
        auto *base = gdk_pixbuf_get_pixels(pixels);
        const auto stride = static_cast<std::size_t>(gdk_pixbuf_get_rowstride(pixels));
        for (std::size_t y = 0; y < rows; ++y) {
            auto *p = base + y * stride;
            for (std::size_t x = 0; x < columns; ++x) {
                const auto colour = argb[y * columns + x];
                *p++ = static_cast<guint8>(colour >> 16);
                *p++ = static_cast<guint8>(colour >> 8);
                *p++ = static_cast<guint8>(colour);
                *p++ = static_cast<guint8>(colour >> 24);
            }
        }
        return pixels;
    }
    if (matched)
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s could not read this picture.", matched);
    else
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "No installed image plugin recognises this file.");
    return nullptr;
}
} // namespace infiltrator::files::desk
