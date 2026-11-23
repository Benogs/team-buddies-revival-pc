// The app icon on the SDL windows of the game and the launcher: the Dock and the app switcher on macOS, the title
// bar and the task switcher on Linux. Windows already takes it from the .exe's resource.
// The source is the largest PNG image of runtime/app.ico, built in as app_icon.inc; after app.ico changes, write
// the .inc again with tools/make_icon.ps1 -IncOnly.
#include "app_icon.h"

#include <cstddef>
#include <cstdint>

#include "app_icon.inc"

bool tb_set_app_icon(SDL_Window* window) {
    const unsigned char* d = k_app_ico;
    const size_t n = sizeof k_app_ico;
    auto u16 = [d](size_t o) { return (uint32_t)d[o] | (uint32_t)d[o + 1] << 8; };
    auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
    if (!window || n < 6 || u16(2) != 1) return SDL_SetError("app icon: not an .ico");
    // 16-byte entries after the 6-byte header: width (0 = 256) at +0, byte size at +8, offset at +12
    size_t off = 0, size = 0;
    uint32_t best = 0;
    for (size_t i = 0, count = u16(4); i < count && 6 + 16 * (i + 1) <= n; i++) {
        const size_t e = 6 + 16 * i;
        const uint32_t w = d[e] ? d[e] : 256, sz = u32(e + 8), at = u32(e + 12);
        if (at > n || sz > n - at || sz < 8 || d[at] != 0x89) continue; // PNG images only (all of ours are)
        if (w > best) best = w, off = at, size = sz;
    }
    if (!best) return SDL_SetError("app icon: no PNG image in the .ico");
    SDL_IOStream* io = SDL_IOFromConstMem(d + off, size);
    SDL_Surface* icon = io ? SDL_LoadPNG_IO(io, true) : nullptr;
    if (!icon) return false;
    const bool ok = SDL_SetWindowIcon(window, icon);
    SDL_DestroySurface(icon);
    return ok;
}
