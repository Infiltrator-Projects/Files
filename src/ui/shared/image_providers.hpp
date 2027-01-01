// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>
#include <span>

namespace infiltrator::files::desk {
// Both calls run on a worker. Decoding is exclusively through Image v1.
bool image_candidate(const char *name, const char *type);
GdkPixbuf *decode_image(std::span<const guint8> bytes, int max_width, int max_height,
                        bool thumbnail, GCancellable *cancel, GError **error);
} // namespace infiltrator::files::desk
