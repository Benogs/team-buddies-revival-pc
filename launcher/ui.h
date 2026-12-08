// ui.h - small immediate-mode UI for the launcher (Material 3 dark scheme). Drawing comes from a backend:
// ui_d2d.cpp (Direct2D/DirectWrite, Windows) or linux/ui_soft.cpp (software, Linux); the widgets are in ui.cpp.
// Every repaint redraws the whole window; widgets draw themselves and read the mouse in the same call.
#pragma once
#include <string>
#include <vector>

typedef unsigned int u32;

struct Rc {
    float x = 0, y = 0, w = 0, h = 0;
    bool in(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    Rc inset(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
    float r() const { return x + w; }
    float b() const { return y + h; }
};

// Material 3 color roles, 0xAARRGGBB: Benogs Edition, the dark scheme of Ben-Cards (ben-cards.de): a deep
// green-black background (#0E1612), cards #1A2420 / #1E2D25 and the Ben-Cards green #4ADE80. Primary is that
// green (what you press or have switched on), tertiary its darker shade (labels, news, the update card).
namespace col {
const u32 primary = 0xFF4ADE80, on_primary = 0xFF0E1612;
const u32 primary_container = 0xFF1B5E37, on_primary_container = 0xFFBBF7D0;
const u32 secondary_container = 0xFF24382D, on_secondary_container = 0xFFDCFCE7;
const u32 tertiary = 0xFF36C96A, on_tertiary = 0xFF0E1612;
const u32 tertiary_container = 0xFF173D27, on_tertiary_container = 0xFFDCFCE7;
const u32 surface = 0xFF0E1612, surface_lowest = 0xFF0A100D, surface_low = 0xFF111C15, surface_container = 0xFF1A2420;
const u32 surface_high = 0xFF1E2D25, surface_highest = 0xFF27382F;
const u32 on_surface = 0xFFFFFFFF, on_surface_variant = 0xFFA6B5AD, outline = 0xFF6B7C73, outline_variant = 0xFF2C3B33;
const u32 error = 0xFFFFB4AB, error_container = 0xFF93000A, on_error_container = 0xFFFFDAD6;
const u32 inverse_surface = 0xFFE7F5EC, inverse_on_surface = 0xFF1A2420, inverse_primary = 0xFF16A34A;
const u32 success = 0xFF4ADE80; // custom role: disc found and recognised
const u32 secondary = 0xFF86EFAC; // the focus ring (keyboard, controller)
inline u32 alpha(u32 c, float a) { return (c & 0xFFFFFF) | ((u32)(a * ((c >> 24) & 255)) << 24); }
} // namespace col

enum Font { F_BODY, F_BODY_SMALL, F_LABEL, F_LABEL_SMALL, F_TITLE, F_TITLE_LARGE, F_HEADLINE, F_DISPLAY, F_WORDMARK, F_ICON, F_ICON_LARGE, F_COUNT };
enum Align { A_LEFT, A_CENTER, A_RIGHT };

// icon glyphs (Segoe Fluent Icons on Windows 11, Segoe MDL2 Assets on Windows 10; Linux maps them to Material Symbols)
namespace ic {
const wchar_t play = 0xE768, settings = 0xE713, notes = 0xE8A5, disc = 0xE958, game = 0xE7FC, save = 0xE74E;
const wchar_t chevron = 0xE70D, check = 0xE73E, minimize = 0xE921, close = 0xE8BB, reset = 0xE72C, folder = 0xE8B7;
const wchar_t warning = 0xE7BA, keyboard = 0xE765, info = 0xE946, download = 0xE896, sync = 0xE895, chevron_up = 0xE70E;
} // namespace ic

namespace ui {
struct Input {
    float mx = -1, my = -1;   // mouse in DIPs
    bool down = false;        // left button held
    bool pressed = false;     // went down this frame
    bool released = false;    // went up this frame
    float wheel = 0;          // notches this frame
    bool enter = false, escape = false;
};
extern Input in;
extern float W, H;            // window size in DIPs

bool init(void* window);      // Windows: the HWND; Linux: the SDL_Window
void shutdown();
void on_resize();
void set_dpi(float dpi);
bool begin_frame();           // false if the device is gone (recreated on the next frame)
void end_frame();             // presents; schedules another frame while animations run
void request_frame();         // something changed mid-frame: draw again

// drawing
void fill(Rc r, u32 c, float radius = 0);
void stroke(Rc r, u32 c, float radius = 0, float width = 1);
void circle(float cx, float cy, float rad, u32 c);
void line(float x0, float y0, float x1, float y1, u32 c, float width = 1);
// from to to across r (angle 0: left to right, 90: top to bottom), in r's rounded shape
void gradient(Rc r, u32 from, u32 to, float radius = 0, float angle = 90);
// a soft light: c at (cx, cy), fading as (1 - d)^2 to nothing at the ellipse rx x ry
void glow(float cx, float cy, float rx, float ry, u32 c);
// a picture: w x h pixels 0xAARRGGBB with the colour premultiplied by alpha, scaled smoothly into r, faded by opacity
void image(const u32* px, int w, int h, Rc r, float opacity = 1);
float pixel_scale();          // the screen's pixels per DIP in the frame being drawn (a snapshot: 1.5)
void text(const std::wstring& s, Rc r, Font f, u32 c, Align a = A_LEFT, bool wrap = false);
void icon(wchar_t g, Rc r, u32 c, Font f = F_ICON);
float text_width(const std::wstring& s, Font f);
float text_height(const std::wstring& s, Font f, float width); // wrapped to width
void push_clip(Rc r);
void pop_clip();

// interaction (ids are any unique ints; a popup blocks everything else while open)
bool hovered(Rc r);
bool clicked(int id, Rc r);   // pressed and released over r
bool held(int id);            // pressed on id and still down
float anim(int id, float target, float rate = 16.0f); // eased value that follows target
void state_layer(Rc r, int id, u32 on_color, float radius); // M3 hover/press overlay

// widgets
bool button_filled(int id, Rc r, const std::wstring& label, wchar_t glyph = 0, bool enabled = true);
bool button_hero(int id, Rc r, const std::wstring& label, wchar_t glyph = 0, bool enabled = true); // larger: Play
bool button_tonal(int id, Rc r, const std::wstring& label, wchar_t glyph = 0, bool enabled = true);
bool button_tertiary(int id, Rc r, const std::wstring& label, wchar_t glyph = 0, bool enabled = true); // filled, on a tertiary container
bool button_outlined(int id, Rc r, const std::wstring& label, wchar_t glyph = 0, bool enabled = true);
bool button_text(int id, Rc r, const std::wstring& label, wchar_t glyph = 0, bool enabled = true);
bool icon_button(int id, Rc r, wchar_t glyph, u32 hover_bg = 0);
bool toggle(int id, Rc r, bool& v, bool enabled = true);                 // M3 switch, 52x32
bool segmented(int id, Rc r, const std::vector<std::wstring>& items, int& v, bool enabled = true);
bool dropdown(int id, Rc r, const std::vector<std::wstring>& items, int& v, bool enabled = true);
bool slider(int id, Rc r, int& v, int lo, int hi, bool enabled = true);
float segmented_width(const std::vector<std::wstring>& items);
void popups();                // call last: draws the open dropdown menu and handles its clicks
// a dialog is up (say so every frame, before drawing): no widget takes input but those drawn between
// modal_drawing(true) and modal_drawing(false)
void set_modal(bool open);
void modal_drawing(bool on);
bool popup_open();
void close_popup();

// test harness: draw frames into a PNG instead of the window (frame() runs begin/draw/end itself)
bool snapshot(const std::wstring& png, void (*frame)(), int frames = 1);
Rc last_rect(int id);         // where a widget was drawn in the previous frame
} // namespace ui
