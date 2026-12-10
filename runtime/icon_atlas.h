// icon_atlas.h - the atlas of keyboard and Xbox button glyphs that replace the game's PlayStation prompts
// (icons.cpp): its layout, painted once at startup by icon_atlas_build (icon_atlas.cpp: GDI+ on Windows;
// sdl/icon_atlas_draw.cpp: drawn by hand in the SDL build) and kept by icon_atlas_common.cpp.
#pragma once
#include "psx.h"
#include <algorithm>
#include <cstring>
#include <vector>

const int ICON_CELL = 256, ICON_ROWS = 2; // row 0 = Xbox, row 1 = keyboard, one cell per IconId

// on-screen width/height of the game's sprite for each icon (32x16 texels in 640-wide modes = square; the L1 and R1
// tags are 32x10)
inline float icon_aspect(int id) {
    return id == ICON_START || id == ICON_SELECT ? 1.5f : id == ICON_L1 || id == ICON_R1 ? 1.6f : 1.0f;
}

// the keyboard row's key cap for an icon: the cap of the first key the ini puts on its button (nullptr: no key, the
// PlayStation prompt stays) and the em size it is drawn at in a w-wide cell (five letters as "ENTER" on Start)
inline const char* icon_key_cap(int id, float w, float& size) {
    static const int act[ICON_R1 + 1] = {BA_CROSS, BA_CIRCLE, BA_SQUARE, BA_TRIANGLE, BA_START, -1, BA_L1, BA_R1};
    if (id < 0 || id > ICON_R1 || act[id] < 0) return nullptr; // no Select prompt in icon_hashes.inc
    const int* k = g_settings.bind.key[act[id]];
    const int key = k[0] >= 0 ? k[0] : k[1];
    if (key < 0 || key >= KEY_COUNT) return nullptr;
    const char* t = key_info(key).cap;
    const size_t n = strlen(t);
    size = n <= 1 ? 150.0f : std::min(150.0f, 84.0f * 5 / n * w / 384);
    return t;
}

// the painted atlas: premultiplied BGRA, (ICON_COUNT * ICON_CELL) x (ICON_ROWS * ICON_CELL); has = which cells
// hold a glyph
void icon_atlas_set(std::vector<u32>&& pixels, const bool (&has)[ICON_ROWS][ICON_COUNT]);
