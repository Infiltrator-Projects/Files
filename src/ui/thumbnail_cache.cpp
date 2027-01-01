// SPDX-License-Identifier: GPL-3.0-or-later
#include "thumbnail_cache.hpp"
#include "shared/desktop.hpp"
#include "shared/image_providers.hpp"

#include <algorithm>
#include <gdk-pixbuf/gdk-pixbuf.h>

#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace infiltrator::files {
namespace {
constexpr goffset kMaximumImageBytes = 32 * 1024 * 1024;
constexpr goffset kMaximumRemoteImageBytes = 8 * 1024 * 1024;
constexpr std::size_t kMaximumCachedTextures = 128;
constexpr std::size_t kMaximumOutstandingDecodes = 4;

void release_weak(GWeakRef *reference)
{
    g_weak_ref_clear(reference);
    delete reference;
}
} // namespace

struct ThumbnailCache::Job {
    std::weak_ptr<State> state;
    std::string key;
    std::string name;
    std::string type;
    GFile *file;
    int pixel_size;
    bool remote;
    ~Job() { g_clear_object(&file); }
};

struct ThumbnailCache::State {
    bool remote_enabled{true};
    std::size_t running{};
    std::deque<std::unique_ptr<Job>> pending;
    std::unordered_map<std::string, GdkTexture *> ready;
    std::unordered_set<std::string> failed;
    std::unordered_map<std::string, std::vector<GWeakRef *>> waiters;
    std::deque<std::string> order;
    ~State()
    {
        for (auto &[key, texture] : ready) {
            (void)key;
            g_object_unref(texture);
        }
        for (auto &[key, references] : waiters) {
            (void)key;
            for (GWeakRef *ref : references) release_weak(ref);
        }
    }
};

ThumbnailCache::ThumbnailCache() : state_(std::make_shared<State>()) {}
ThumbnailCache::~ThumbnailCache() = default;

void ThumbnailCache::set_remote_enabled(bool enabled) noexcept
{
    state_->remote_enabled = enabled;
}

void ThumbnailCache::unbind(GtkImage *image)
{
    if (!image) return;
    auto *object = G_OBJECT(image);
    const auto *key = static_cast<const char *>(g_object_get_data(object, "ifm-thumb-key"));
    if (!key) return;
    auto waiting = state_->waiters.find(key);
    if (waiting != state_->waiters.end()) {
        auto &references = waiting->second;
        std::erase_if(references, [object](GWeakRef *ref) {
            auto *target = static_cast<GObject *>(g_weak_ref_get(ref));
            const bool stale = !target || target == object;
            if (target) g_object_unref(target);
            if (stale) release_weak(ref);
            return stale;
        });
        // A running job can be shared again if the row is rebound before it finishes.
        if (references.empty() && std::erase_if(state_->pending,
                [key](const auto &job) { return job->key == key; }) != 0)
            state_->waiters.erase(waiting);
    }
    g_object_set_data(object, "ifm-thumb-key", nullptr);
}

void ThumbnailCache::bind(GtkImage *image, GFileInfo *info, GFile *parent,
                          const int pixel_size)
{
    if (image == nullptr) return;
    unbind(image);
    if (info == nullptr || parent == nullptr || pixel_size <= 0 ||
        (!state_->remote_enabled && !g_file_is_native(parent)) ||
        g_file_info_get_file_type(info) != G_FILE_TYPE_REGULAR ||
        g_file_info_get_size(info) < 0 ||
        g_file_info_get_size(info) >
            (g_file_is_native(parent) ? kMaximumImageBytes : kMaximumRemoteImageBytes))
        return;
    const char *type = g_file_info_get_content_type(info);
    const char *name = g_file_info_get_name(info);
    if (name == nullptr || *name == '\0') return;
    const bool known_image = type && g_str_has_prefix(type, "image/");
    if (!known_image && !g_strrstr(name, ".")) return;
    GFile *child = g_file_get_child(parent, name);
    char *uri = g_file_get_uri(child);
    if (uri == nullptr) { g_object_unref(child); return; }
    const std::string key = std::string(uri) + ":" +
        std::to_string(g_file_info_get_attribute_uint64(
            info, G_FILE_ATTRIBUTE_TIME_MODIFIED)) + ":" +
        std::to_string(g_file_info_get_attribute_uint32(
            info, G_FILE_ATTRIBUTE_TIME_MODIFIED_NSEC)) + ":" +
        std::to_string(g_file_info_get_size(info)) + ":" +
        (g_file_info_get_attribute_string(info, G_FILE_ATTRIBUTE_ETAG_VALUE) != nullptr
            ? g_file_info_get_attribute_string(info, G_FILE_ATTRIBUTE_ETAG_VALUE) : "") + ":" +
        std::to_string(pixel_size);
    g_free(uri);
    g_object_set_data_full(G_OBJECT(image), "ifm-thumb-key",
                           g_strdup(key.c_str()), g_free);
    if (const auto found = state_->ready.find(key); found != state_->ready.end()) {
        gtk_image_set_from_paintable(image, GDK_PAINTABLE(found->second));
        g_object_unref(child);
        return;
    }
    if (state_->failed.contains(key)) {
        g_object_unref(child);
        return;
    }
    auto [waiting, first] = state_->waiters.try_emplace(key);
    auto *weak = new GWeakRef;
    g_weak_ref_init(weak, G_OBJECT(image));
    waiting->second.push_back(weak);
    if (!first) {
        g_object_unref(child);
        return;
    }
    state_->pending.emplace_back(new Job{state_, key, name, type ? type : "", child,
                                         pixel_size, !g_file_is_native(child)});
    pump(state_);
}

void ThumbnailCache::pump(const std::shared_ptr<State> &state)
{
    while (state->running < kMaximumOutstandingDecodes && !state->pending.empty()) {
        auto job = std::move(state->pending.front());
        state->pending.pop_front();
        auto waiting = state->waiters.find(job->key);
        if (waiting == state->waiters.end()) continue;
        if (job->remote && !state->remote_enabled) {
            for (auto *ref : waiting->second) release_weak(ref);
            state->waiters.erase(waiting);
            continue;
        }
        ++state->running;
        GTask *task = g_task_new(nullptr, nullptr, &ThumbnailCache::finished, nullptr);
        g_task_set_task_data(task, job.release(), [](gpointer p) { delete static_cast<Job *>(p); });
        g_task_run_in_thread(task, &ThumbnailCache::worker);
        g_object_unref(task);
    }
}

void ThumbnailCache::worker(GTask *task, gpointer, gpointer task_data, GCancellable *)
{
    const auto *job = static_cast<Job *>(task_data);
    // A new plugin can advertise extensions unknown to the desktop MIME database.
    // Check them before reading any data, including from network locations.
    if (!desk::image_candidate(job->name.c_str(), job->type.c_str())) {
        g_task_return_pointer(task, nullptr, nullptr);
        return;
    }
    GError *error = nullptr;
    GdkPixbuf *pixels = nullptr;
    const auto limit = static_cast<std::size_t>(
        job->remote ? kMaximumRemoteImageBytes : kMaximumImageBytes);
    GFileInputStream *stream = g_file_read(job->file, nullptr, &error);
    if (stream != nullptr) {
        std::vector<guint8> bytes;
        guint8 buffer[65536];
        while (bytes.size() <= limit) {
            const gssize count = g_input_stream_read(G_INPUT_STREAM(stream), buffer,
                std::min(sizeof(buffer), limit + 1 - bytes.size()), nullptr, &error);
            if (count <= 0) break;
            bytes.insert(bytes.end(), buffer, buffer + count);
        }
        g_input_stream_close(G_INPUT_STREAM(stream), nullptr, nullptr);
        g_object_unref(stream);
        if (!error && bytes.size() <= limit)
            pixels = desk::decode_image(bytes, job->pixel_size, job->pixel_size, true, nullptr, &error);
    }
    if (pixels == nullptr) {
        if (error == nullptr)
            error = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, "Image decode failed");
        g_task_return_error(task, error);
    } else {
        g_task_return_pointer(task, pixels, g_object_unref);
    }
}
void ThumbnailCache::finished(GObject *, GAsyncResult *result, gpointer)
{
    GTask *task = G_TASK(result);
    const auto *job = static_cast<Job *>(g_task_get_task_data(task));
    if (job == nullptr) return;
    auto state = job->state.lock();
    if (!state) return; // The window was closed while the worker was reading.
    --state->running;
    // Always release the slot, including unreadable files and recycled rows.
    pump(state);
    auto waiting = state->waiters.extract(job->key);
    if (waiting.empty()) return;
    if (job->remote && !state->remote_enabled) {
        for (auto *ref : waiting.mapped()) release_weak(ref);
        return;
    }
    GError *error = nullptr;
    auto *pixels = static_cast<GdkPixbuf *>(g_task_propagate_pointer(task, &error));
    GdkTexture *texture = desk::texture(pixels, job->pixel_size, job->pixel_size);
    if (pixels != nullptr) g_object_unref(pixels);
    if (texture != nullptr) {
        state->ready[job->key] = texture;
        state->order.push_back(job->key);
        while (state->order.size() > kMaximumCachedTextures) {
            const std::string evicted = state->order.front();
            state->order.pop_front();
            auto old = state->ready.find(evicted);
            if (old != state->ready.end()) {
                g_object_unref(old->second);
                state->ready.erase(old);
            }
        }
    } else if (error != nullptr) {
        state->failed.insert(job->key);
        if (state->failed.size() > kMaximumCachedTextures)
            state->failed.clear();
    }
    g_clear_error(&error);
    for (GWeakRef *ref : waiting.mapped()) {
        GObject *object = static_cast<GObject *>(g_weak_ref_get(ref));
        if (object != nullptr) {
            const char *still = static_cast<const char *>(
                g_object_get_data(object, "ifm-thumb-key"));
            if (texture != nullptr && g_strcmp0(still, job->key.c_str()) == 0) {
                gtk_image_set_from_paintable(GTK_IMAGE(object), GDK_PAINTABLE(texture));
            }
            g_object_unref(object);
        }
        release_weak(ref);
    }
}
} // namespace infiltrator::files
