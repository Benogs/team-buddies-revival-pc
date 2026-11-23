#pragma once
#include <SDL3/SDL.h>

// Puts the app icon (runtime/app.ico, the one the Windows .exe files carry) on an SDL window. On macOS this is
// also the Dock icon. Returns false, with SDL_GetError() set, when the platform has no window icons.
bool tb_set_app_icon(SDL_Window* window);
