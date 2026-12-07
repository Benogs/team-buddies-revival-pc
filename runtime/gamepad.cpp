// gamepad.cpp - controllers through SDL3: Xbox/XInput, DualShock 4, DualSense, Switch Pro and other
// SDL-known pads, with hot-plugging, rumble and the controller family (for the button prompts).
#include <SDL3/SDL.h>
#include "psx.h"
#include "platform_common.h"
#include <cstdlib>
#include <cstring>

static bool s_ok = false;
bool g_pad_fast;
struct Pad {
    SDL_Gamepad* g;   // null: the slot of a controller that was unplugged, kept for it
    SDL_GUID guid;    // its model: the same controller plugged in again gets its old slot back
    u16 prev;         // buttons of the poll before
    u8 rumble[2];     // what its motors were last told
    Uint64 rumble_at; // and when
};
// slot = player order. An unplugged controller leaves its slot empty, so the players after it keep theirs; one
// plugged in takes the first empty slot of the same model, else the first empty one, else a new one at the end.
static std::vector<Pad> s_pads;

bool gamepad_init() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); // same as XInput: read even without focus
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        plog("gamepad: SDL3 init failed (%s), keyboard only\n", SDL_GetError());
        return false;
    }
    s_ok = true;
    return true;
}

void gamepad_shutdown() {
    for (const Pad& p : s_pads) if (p.g) SDL_CloseGamepad(p.g);
    s_pads.clear();
    if (s_ok) SDL_Quit();
    s_ok = false;
}

static InputDevice family_of(SDL_Gamepad* g) {
    switch (SDL_GetGamepadType(g)) {
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return DEV_PLAYSTATION;
    default: return DEV_XBOX; // Xbox and everything else: positional A/B/X/Y glyphs
    }
}

// hot-plugging; the SDL3 platform layer passes these on from its own event loop (the queue has window events too)
void gamepad_event(const SDL_Event& e) {
    if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
        // a hidden test run (TB_HIDDEN) leaves real controllers alone: SDL reads them without focus, so the player's
        // pad, busy in another game meanwhile, would drive the test; only TB_PADS=1 lets them in (0 or empty: still out)
        static const bool pads = [] { const char* p = getenv("TB_PADS"); return p && strcmp(p, "1") == 0; }();
        if (hidden_run() && !pads) {
            static bool told = false;
            if (!told) plog("gamepad: hidden test run, controllers ignored (TB_PADS=1 reads them)\n");
            told = true;
            return;
        }
        if (SDL_Gamepad* g = SDL_OpenGamepad(e.gdevice.which)) {
            const SDL_GUID guid = SDL_GetGamepadGUIDForID(e.gdevice.which);
            size_t at = s_pads.size(), same = s_pads.size();
            for (size_t i = s_pads.size(); i-- > 0;)
                if (!s_pads[i].g) {
                    at = i;
                    if (!memcmp(&s_pads[i].guid, &guid, sizeof guid)) same = i;
                }
            if (same < s_pads.size()) at = same;
            const Pad pad{g, guid, 0, {0, 0}, 0};
            if (at < s_pads.size()) s_pads[at] = pad;
            else s_pads.push_back(pad);
            const char* name = SDL_GetGamepadName(g);
            plog("gamepad: connected %s (player %zu)\n", name ? name : "?", at + 1);
        }
    } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
        for (size_t i = 0; i < s_pads.size(); i++)
            if (s_pads[i].g && SDL_GetGamepadID(s_pads[i].g) == e.gdevice.which) {
                plog("gamepad: player %zu disconnected\n", i + 1);
                SDL_CloseGamepad(s_pads[i].g);
                s_pads[i].g = nullptr; // the slot waits for it; empty slots at the end go
                while (!s_pads.empty() && !s_pads.back().g) s_pads.pop_back();
                break;
            }
    }
}

bool g_gamepad_events_external; // set by the SDL3 platform layer

static void handle_events() {
    if (g_gamepad_events_external) return;
    SDL_Event e;
    while (SDL_PollEvent(&e)) gamepad_event(e);
}

// Fills g_pads[first..] from the connected controllers; returns the family of a controller that was
// used this frame (new button press or stick push), or -1.
int gamepad_poll(int first) {
    if (!s_ok) return -1;
    handle_events();
    int used = -1;
    bool fast = false;
    for (size_t i = 0; i < s_pads.size() && first + (int)i < 4; i++) {
        Pad& pad = s_pads[i];
        SDL_Gamepad* g = pad.g;
        if (!g) continue; // unplugged: that player has no controller, the others keep theirs
        PadState& p = g_pads[first + i];
        // each PlayStation button from the controller button the ini gives it (pad_*; the triggers count when
        // pressed past a quarter)
        u16 b = 0;
        for (int a = 0; a <= BA_FAST; a++) {
            const int s = g_settings.bind.pad[a];
            const bool on = s >= 0 && s < PI_BUTTONS ? SDL_GetGamepadButton(g, (SDL_GamepadButton)s)
                          : s == PI_LEFT_TRIGGER ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000
                          : s == PI_RIGHT_TRIGGER ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000 : false;
            if (!on) continue;
            if (a == BA_FAST) fast = true;
            else b |= bind_bit(a);
        }
        int lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
        int rx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX), ry = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY);
        // digital pad: the left stick doubles as the d-pad; in analog mode the game reads the stick itself
        const int dz = 12000;
        u16 stick = 0;
        if (lx < -dz) stick |= PAD_LEFT;
        if (lx > dz) stick |= PAD_RIGHT;
        if (ly < -dz) stick |= PAD_UP;
        if (ly > dz) stick |= PAD_DOWN;
        if (((b | stick) & ~pad.prev) != 0) used = family_of(g);
        pad.prev = b | stick;
        p.connected = true;
        p.buttons |= g_settings.analog_stick ? b : (u16)(b | stick);
        p.lx = (u8)((lx >> 8) + 128);
        p.ly = (u8)((ly >> 8) + 128);
        p.rx = (u8)((rx >> 8) + 128);
        p.ry = (u8)((ry >> 8) + 128);
        // DualShock rumble -> controller motors (big = low frequency); refreshed before SDL's duration runs out
        // online, this machine's first controller belongs to its own player slot
        const PadState& mp = (first + i == 0) ? g_pads[netplay_local_slot()] : p;
        const u8 big = g_settings.vibration ? mp.motor_big : 0, small = g_settings.vibration ? mp.motor_small : 0;
        Uint64 now = SDL_GetTicks();
        if (big != pad.rumble[0] || small != pad.rumble[1] || ((big || small) && now - pad.rumble_at > 400)) {
            SDL_RumbleGamepad(g, (Uint16)(big * 257), (Uint16)(small * 257), 1000);
            pad.rumble[0] = big;
            pad.rumble[1] = small;
            pad.rumble_at = now;
        }
    }
    g_pad_fast = fast;
    return used;
}

// family of the first connected controller, -1 = none (initial button prompts)
int gamepad_first_family() {
    if (!s_ok) return -1;
    handle_events();
    for (const Pad& p : s_pads) if (p.g) return family_of(p.g);
    return -1;
}
