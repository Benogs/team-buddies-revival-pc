// settings.h - teambuddies.ini, shared by the game and the launcher (no other runtime dependencies).
#pragma once
#include "keys.h"
#include <string>

enum DisplayMode { DISPLAY_WINDOW = 0, DISPLAY_BORDERLESS, DISPLAY_FULLSCREEN };
enum AspectMode { ASPECT_4_3 = 0, ASPECT_16_9, ASPECT_STRETCH, ASPECT_WIDE, ASPECT_PIXELS, ASPECT_COUNT };
const int FRAME_RATE_MONITOR = -1;
const int SCALE_SCREEN = 0; // resolution_scale = screen
// anti-aliasing (hardware renderer): FXAA filters the picture; MSAA smooths polygon edges; SSAA also shades
// every sample, so textures are smoothed too
enum AntiAlias { AA_OFF = 0, AA_FXAA, AA_MSAA2, AA_MSAA4, AA_MSAA8, AA_SSAA2, AA_SSAA4, AA_SSAA8, AA_COUNT };
extern const char* const k_aa_names[AA_COUNT]; // ini values
inline int aa_samples(int m) {
    return m == AA_MSAA2 || m == AA_SSAA2 ? 2 : m == AA_MSAA4 || m == AA_SSAA4 ? 4 : m == AA_MSAA8 || m == AA_SSAA8 ? 8 : 1;
}
inline bool aa_per_sample(int m) { return m >= AA_SSAA2 && m <= AA_SSAA8; }
// texture filtering (hardware renderer): the original's nearest texels, bilinear blending, xBR, which redraws
// the pixel art's edges smooth at any size (letters, sprites, textures), or AI: xBR, and 2D art (sprites, the
// menus' pictures) redrawn at 4x by a small neural network on the CPU (ai_upscale.cpp)
enum TexFilter { TEX_NEAREST = 0, TEX_BILINEAR, TEX_XBR, TEX_AI, TEX_COUNT };
extern const char* const k_tex_filter_names[TEX_COUNT]; // ini values

// the keys and the controller button of each PlayStation button and fast-forward (key_* / pad_* in the ini)
struct Bindings {
    int key[BA_COUNT][BIND_KEYS]; // key_info() index, -1 = none
    int pad[BA_COUNT];            // PadInput, -1 = none
    int mouse[MI_COUNT];          // BindAction up to BA_FAST pressed by each mouse button, -1 = none (mouse_* in the ini)
    Bindings() { bind_defaults(key, pad); mouse_defaults(mouse); }
};

struct Settings {
    std::string disc;          // path to the .cue (or .bin)
    int renderer = 1;          // 0 = software, 1 = hardware (Direct3D 11)
    int scale = 3;             // internal resolution multiplier for the hardware renderer (1-8), or SCALE_SCREEN:
                               // the smallest that fills the picture on screen
    int window_w = 1280, window_h = 960;
    int display = DISPLAY_WINDOW;
    int fullscreen_w = 0, fullscreen_h = 0; // display = fullscreen: the screen's mode; 0 = the desktop's own
    bool vsync = true;
    bool show_fps = false;     // FPS counter in the window's top-left corner (Shift+F10)
    bool show_ping = true;     // online: the other players' ping in the window's top-right corner
    int frame_rate = 0;        // 0 = the game's own (30 in gameplay); 60..500 = in-between frames drawn up to that rate;
                               // FRAME_RATE_MONITOR = the monitor's refresh rate (hardware renderer)
    bool frame_low_latency = false; // with in-between frames: one vblank less behind (interp.cpp pick); ini only
    int anti_aliasing = AA_OFF;
    bool widescreen = false;   // GTE widescreen hack
    bool widescreen_2d = true; // with it: frames without 3D at 4:3, the HUD at its proper width (gpu.cpp)
    bool pgxp = true;          // steadier 3D: sub-pixel vertices, perspective-correct textures (gte.cpp, gpu.cpp)
    int aspect = ASPECT_4_3;   // 16:9 stretches; wide fills the window's shape; pixels = whole-number scaling
    bool bilinear = false;     // smooth output when upscaling the final image
    int texture_filter = TEX_NEAREST;
    bool hd_text = true;       // the game's letters drawn from smooth high-resolution reconstructions (hardware renderer)
    bool fmv_sharp = true;     // fmv_filter = sharp: movies deblocked and scaled with sharp edges (hardware renderer)
    int xbr_cache_mb = 64;     // video memory for textures xBR redrew, kept instead of redrawn every frame; 0 = off
    int ai_disk_cache_mb = -1;        // disk for pictures texture_filtering = ai redrew (aicache/): MB,
                                      // -1 = no limit, 0 = off
    bool ai_disk_cache_clear = false; // true: aicache/ emptied once at start (then saved as false)
    bool true_color = true;    // skip 15-bit dithering in the hardware renderer
    double cpu_cpi = 2.0;      // emulated CPU cycles per instruction (lower = faster CPU)
    int volume = 100;          // percent, up to 200: above 100 is louder than the original (peaks softened)
    bool smooth_sound = true;  // cubic instead of linear sample interpolation, for the speakers only (spu.cpp)
    bool multitap = false;     // emulate a multitap in port 1 (4 players)
    bool vibration = true;     // controller rumble
    bool analog_stick = true;  // the pad is a DualShock in analog mode: the left stick steers in any direction
    bool mouse = true;         // keyboard and mouse as a PC game has them (aim.cpp): in a battle the mouse turns the
                               // camera and aims, its buttons press bind.mouse; in the menus wheel and clicks
    int mouse_sensitivity = 100; // percent: at 100 a mouse count turns the camera by 1.25 of 4096 a circle
    bool camera_stick = true;  // a controller's right stick turns the camera; pushed, the buddy faces where it looks
    int camera_angle = 45;     // degrees, 15-85: how steeply the battle camera looks down (the game's: 45)
    bool camera_tilt_free = false; // the mouse and the right stick also tilt the camera up and down from there
    bool camera_invert_y = false;  // with camera_tilt_free: moving the mouse or stick up tilts the camera down
    bool skip_intro = true;    // press Start through the logo and intro movies at boot
    bool fast_loading = true;  // while the game reads the disc it runs unpaced (the loading screens go by quickly)
    bool check_updates = true; // the launcher looks for a newer release on GitHub when it opens
    std::string update_skip;   // a release's tag the launcher's update pop-up was told to skip ("v0.3.0")
    std::string notes_seen;    // the newest version whose patch notes the launcher's What's new pop-up showed
    long long play_seconds = 0; // time played, started from the launcher
    long long last_played = 0;  // when the last game ended (seconds since 1970), 0 never
    bool discord = true;       // Discord Rich Presence: what you're playing shows on your Discord profile
    int log_level = 1;
    int button_icons = 0;      // 0 = follow the input device, 1 = PlayStation, 2 = Xbox, 3 = keyboard
    int language = 0;          // the launcher's: 0 = follow the system, 1 = English, 2 = German
    std::string online_address;  // last host joined (F9 dialog)
    int online_port = 7845;
    // matchmaking server for Quick Match and room codes (host[:port], port 7847 by default; empty = none):
    // the project's public tbmatch (server/)
    std::string match_server = "185.128.227.91";
    Bindings bind;
};
extern Settings g_settings;
// The vsync in effect. macOS shows every window at the monitor's rate and MoltenVK has no mailbox: without vsync
// a present only runs out of drawables and stalls for a refresh or two (stutter), so there it is always on.
inline bool settings_vsync(const Settings& s) {
#ifdef __APPLE__
    (void)s;
    return true;
#else
    return s.vsync;
#endif
}
// unknown keys are ignored, missing keys keep their defaults, out-of-range values are clamped
void settings_load(const std::string& path);
bool settings_save(const std::string& path); // atomic: temp file + rename
// size of the picture inside a ww x wh window for the aspect settings; native_h = the game's own line count;
// online: "wide" stays 16:9 (the 3D view is fixed there)
void fit_picture(const Settings& s, int ww, int wh, int native_h, bool online, double& vw, double& vh);
// resolution_scale = screen: the smallest multiple of the original 320 x 240 that covers the picture in a ww x wh
// window (1920 x 1080 at 4:3: 1440 x 1080 -> 5x), 8x at most
int screen_scale(const Settings& s, int ww, int wh, bool online);
