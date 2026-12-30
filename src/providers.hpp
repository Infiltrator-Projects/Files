// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "base.hpp"
namespace files {
// Wire ABI v1 is data only. A provider can offer a new suffix to an existing
// sandboxed preview decoder. It cannot supply code, paths or storage actions.
enum class Decoder : Byte {
    None,
    Png,
    Bitmap,
    Jpeg,
    Motion,
    OpenDocument,
    Office,
    Pdf,
    Gif,
    Tiff,
    Pnm,
    Tga,
    Icon,
    Xpm,
    Xbm,
    Ani,
    Icns,
    Qtif,
    Svg
};
Decoder preview_provider(View path);
void reload_providers();
long providers(View action, View argument, Text<8192> &report);
} // namespace files
