// ui.cpp - input routing, animation and the Material 3 widgets of the launcher, on the drawing primitives of a
// backend (ui_d2d.cpp: Direct2D on Windows; linux/ui_soft.cpp: software drawing on Linux).
#include "ui_backend.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace ui {
Input in;
float W = 0, H = 0;

static std::unordered_map<int, Rc> s_rects;
static bool s_animating, s_again;
static int s_active;            // widget the mouse went down on
static double s_dt = 1.0 / 60;
static std::unordered_map<int, float> s_anim;

struct Popup {
    bool open = false, drawing = false;
    bool fresh = false;             // opened in this frame: the press that opened it is not a press outside it
    int id = 0;
    Rc anchor;
    std::vector<std::wstring> items;
    int selected = -1;
    float scroll = -1;              // list offset when it is taller than the window (-1: place the choice in view)
    int result_id = 0, result = -1; // choice made, delivered to dropdown(id) on the next frame
} static s_pop;

void detail::frame_start(double dt, bool snap) {
    s_dt = dt;
    s_animating = s_again = false;
    if (!snap && s_pop.open && in.escape) s_pop.open = false;
}

bool detail::frame_finish() {
    if (in.released) s_active = 0;
    in.pressed = in.released = in.enter = in.escape = false;
    in.wheel = 0;
    return s_animating || s_again;
}

Rc last_rect(int id) { auto it = s_rects.find(id); return it == s_rects.end() ? Rc{} : it->second; }

void request_frame() { s_again = true; }

// ---------------------------------------------------------------- interaction
static bool s_modal, s_modal_drawing; // a dialog is up; its own widgets are being drawn

void set_modal(bool open) { s_modal = open; }
void modal_drawing(bool on) { s_modal_drawing = on; }

static bool blocked() { return (s_pop.open && !s_pop.drawing) || (s_modal && !s_modal_drawing); }

bool hovered(Rc r) { return !blocked() && r.in(in.mx, in.my); }

bool clicked(int id, Rc r) {
    s_rects[id] = r;
    if (blocked()) return false;
    if (in.pressed && r.in(in.mx, in.my)) s_active = id;
    return in.released && s_active == id && r.in(in.mx, in.my);
}

bool held(int id) { return s_active == id && in.down; }

float anim(int id, float target, float rate) {
    auto it = s_anim.find(id);
    if (it == s_anim.end()) { s_anim[id] = target; return target; }
    float& v = it->second;
    v += (target - v) * (float)(1.0 - std::exp(-rate * s_dt));
    if (std::fabs(target - v) < 0.002f) v = target;
    else s_animating = true;
    return v;
}

void state_layer(Rc r, int id, u32 on_color, float radius) {
    float a = held(id) ? 0.10f : hovered(r) ? 0.08f : 0.0f;
    if (a > 0) fill(r, col::alpha(on_color, a), radius);
}

static u32 lerp_color(u32 a, u32 b, float t) {
    auto ch = [&](int s) { return (u32)std::lround(((a >> s) & 255) + (((int)((b >> s) & 255) - (int)((a >> s) & 255)) * t)) << s; };
    return ch(24) | ch(16) | ch(8) | ch(0);
}

// ---------------------------------------------------------------- buttons
static bool button(int id, Rc r, const std::wstring& label, wchar_t glyph, bool enabled, u32 bg, u32 fg, u32 border,
                   bool big = false) {
    float rad = r.h / 2;
    if (!enabled) {
        if (bg) fill(r, col::alpha(col::on_surface, 0.12f), rad);
        if (border) stroke(r, col::alpha(col::on_surface, 0.12f), rad);
        fg = col::alpha(col::on_surface, 0.38f);
    } else {
        if (bg) fill(r, bg, rad);
        if (border) stroke(r, border, rad);
        state_layer(r, id, fg, rad);
    }
    const Font tf = big ? F_TITLE : F_LABEL;
    const float gs = big ? 22.0f : 18.0f; // the glyph's box
    float tw = text_width(label, tf), gw = glyph ? gs + 8 : 0;
    float x = r.x + (r.w - tw - gw) / 2;
    if (glyph) icon(glyph, {x, r.y, gs, r.h}, fg, big ? F_ICON_LARGE : F_ICON);
    text(label, {x + gw, r.y, tw + 2, r.h}, tf, fg);
    return enabled && clicked(id, r);
}

bool button_filled(int id, Rc r, const std::wstring& l, wchar_t g, bool e) { return button(id, r, l, g, e, col::primary, col::on_primary, 0); }
bool button_hero(int id, Rc r, const std::wstring& l, wchar_t g, bool e) {
    if (!e) return button(id, r, l, g, e, col::primary, col::on_primary, 0, true);
    // lit by its own green from below, brighter under the mouse; a light green to a deeper one, a sheen on top
    const float k = anim(id + 0x10000000, hovered(r) ? 1.0f : 0.0f, 14);
    glow(r.x + r.w / 2, r.y + r.h * 0.62f, r.w * (0.68f + 0.08f * k), r.h * (1.0f + 0.25f * k), col::alpha(col::primary, 0.26f + 0.2f * k));
    gradient(r, 0xFF5BE38C, 0xFF22C55E, r.h / 2, 20);
    gradient(r, col::alpha(0xFFFFFFFF, 0.12f), 0x00FFFFFF, r.h / 2, 90);
    return button(id, r, l, g, e, 0, col::on_primary, 0, true);
}
bool button_tonal(int id, Rc r, const std::wstring& l, wchar_t g, bool e) { return button(id, r, l, g, e, col::secondary_container, col::on_secondary_container, 0); }
bool button_tertiary(int id, Rc r, const std::wstring& l, wchar_t g, bool e) { return button(id, r, l, g, e, col::tertiary, col::on_tertiary, 0); }
bool button_outlined(int id, Rc r, const std::wstring& l, wchar_t g, bool e) { return button(id, r, l, g, e, 0, col::primary, col::outline); }
bool button_text(int id, Rc r, const std::wstring& l, wchar_t g, bool e) { return button(id, r, l, g, e, 0, col::primary, 0); }

bool icon_button(int id, Rc r, wchar_t glyph, u32 hover_bg) {
    bool h = hovered(r);
    if (hover_bg && h) fill(r, hover_bg, 0);
    else state_layer(r, id, col::on_surface, hover_bg ? 0 : std::min(r.w, r.h) / 2);
    icon(glyph, r, hover_bg && h ? 0xFFFFFFFF : col::on_surface_variant, F_ICON);
    return clicked(id, r);
}

// ---------------------------------------------------------------- switch
bool toggle(int id, Rc r, bool& v, bool enabled) {
    Rc t = {r.r() - 52, r.y + (r.h - 32) / 2, 52, 32};
    float k = anim(id, v ? 1.0f : 0.0f);
    float alpha = enabled ? 1.0f : 0.38f;
    u32 track = lerp_color(col::surface_highest, col::primary, k);
    fill(t, col::alpha(track, alpha), 16);
    if (k < 0.999f) stroke(t, col::alpha(col::outline, alpha * (1 - k)), 16, 2);
    bool press = enabled && held(id);
    float rad = press ? 14 : 8 + 4 * k;
    float cx = t.x + 16 + 20 * k, cy = t.y + 16;
    if (enabled && hovered(t)) circle(cx, cy, 20, col::alpha(v ? col::primary : col::on_surface, 0.08f));
    circle(cx, cy, rad, col::alpha(lerp_color(col::outline, col::on_primary, k), alpha));
    if (k > 0.5f) icon(ic::check, {cx - 8, cy - 8, 16, 16}, col::alpha(col::on_primary_container, alpha * (k - 0.5f) * 2), F_ICON);
    if (enabled && clicked(id, t.inset(-4, -4))) { v = !v; return true; }
    return false;
}

// ---------------------------------------------------------------- segmented buttons
static float seg_w(const std::wstring& s) { return text_width(s, F_LABEL) + 18 + 8 + 28; }

float segmented_width(const std::vector<std::wstring>& items) {
    float w = 0;
    for (auto& s : items) w += seg_w(s);
    return w;
}

bool segmented(int id, Rc r, const std::vector<std::wstring>& items, int& v, bool enabled) {
    float w = segmented_width(items);
    Rc box = {r.r() - w, r.y + (r.h - 40) / 2, w, 40};
    float alpha = enabled ? 1.0f : 0.38f;
    bool changed = false;
    float x = box.x;
    for (int i = 0; i < (int)items.size(); i++) {
        float sw = seg_w(items[i]);
        Rc s = {x, box.y, sw, 40};
        bool sel = i == v;
        // only the outer corners are round: clip a full pill to this segment
        push_clip(s);
        if (sel) fill(box, col::alpha(col::secondary_container, alpha), 20);
        pop_clip();
        if (enabled) {
            push_clip(s);
            float a = held(id * 32 + i) ? 0.10f : hovered(s) ? 0.08f : 0.0f;
            if (a > 0) fill(box, col::alpha(col::on_surface, a), 20);
            pop_clip();
        }
        u32 fg = col::alpha(sel ? col::on_secondary_container : col::on_surface, alpha);
        float tw = text_width(items[i], F_LABEL);
        float cx = s.x + (sw - tw - (sel ? 26 : 0)) / 2;
        if (sel) { icon(ic::check, {cx, s.y, 18, 40}, fg); cx += 26; }
        text(items[i], {cx, s.y, tw + 2, 40}, F_LABEL, fg);
        if (i > 0) line(x, box.y, x, box.b(), col::alpha(col::outline, alpha));
        if (enabled && clicked(id * 32 + i, s) && v != i) { v = i; changed = true; }
        x += sw;
    }
    stroke(box, col::alpha(col::outline, alpha), 20);
    return changed;
}

// ---------------------------------------------------------------- dropdown
bool popup_open() { return s_pop.open; }
void close_popup() { s_pop.open = false; }

bool dropdown(int id, Rc r, const std::vector<std::wstring>& items, int& v, bool enabled) {
    bool changed = false;
    if (s_pop.result_id == id) {
        if (s_pop.result >= 0 && s_pop.result < (int)items.size() && s_pop.result != v) { v = s_pop.result; changed = true; }
        s_pop.result_id = 0;
    }
    float alpha = enabled ? 1.0f : 0.38f;
    bool open = s_pop.open && s_pop.id == id;
    stroke(r, col::alpha(open ? col::primary : col::outline, alpha), 8, open ? 2.0f : 1.0f);
    if (enabled && !open) state_layer(r, id, col::on_surface, 8);
    std::wstring cur = v >= 0 && v < (int)items.size() ? items[v] : L"";
    text(cur, {r.x + 14, r.y, r.w - 48, r.h}, F_BODY, col::alpha(col::on_surface, alpha));
    float k = anim(id, open ? 1.0f : 0.0f, 22);
    // chevron flips while the menu is open
    Rc cv = {r.r() - 36, r.y, 24, r.h};
    if (k > 0.5f) icon(ic::chevron_up, cv, col::alpha(col::on_surface_variant, alpha));
    else icon(ic::chevron, cv, col::alpha(col::on_surface_variant, alpha));
    if (enabled && clicked(id, r)) {
        s_pop.open = s_pop.fresh = true;
        s_pop.id = id;
        s_pop.anchor = r;
        s_pop.items = items;
        s_pop.selected = v;
        s_pop.scroll = -1;
        request_frame();
    }
    return changed;
}

void popups() {
    if (!s_pop.open) return;
    s_pop.drawing = true;
    // a tap is press and release in one frame: the one that opened the menu neither picks the item that appears
    // under the pointer nor closes the menu again
    const bool fresh = s_pop.fresh;
    s_pop.fresh = false;
    const float ih = 40;
    float mw = s_pop.anchor.w;
    for (auto& s : s_pop.items) mw = std::max(mw, text_width(s, F_BODY) + 64);
    // a list taller than the window scrolls (wheel), opened with the current choice in view
    const float full = ih * s_pop.items.size() + 16, mh = std::min(full, H - 16), maxs = full - mh;
    Rc m = {s_pop.anchor.r() - mw, s_pop.anchor.b() + 4, mw, mh};
    if (m.b() > H - 8) m.y = s_pop.anchor.y - 4 - mh; // no room below: open upwards
    m.y = std::max(8.0f, m.y);
    if (s_pop.scroll < 0) s_pop.scroll = std::clamp(8 + ih * s_pop.selected + ih / 2 - mh / 2, 0.0f, maxs);
    if (maxs > 0 && m.in(in.mx, in.my)) s_pop.scroll = std::clamp(s_pop.scroll - in.wheel * ih * 2, 0.0f, maxs);
    if (!s_anim.count(0x7FFF0000 + s_pop.id)) s_anim[0x7FFF0000 + s_pop.id] = 0.0f;
    float k = anim(0x7FFF0000 + s_pop.id, 1.0f, 24); // grows in from the field
    // shadow (elevation 2), then the container
    fill({m.x, m.y + 2, m.w, m.h}, 0x40000000, 12);
    fill({m.x - 1, m.y + 1, m.w + 2, m.h + 3}, 0x26000000, 13);
    Rc grow = {m.x, m.y, m.w, m.h * (0.85f + 0.15f * k)};
    fill(grow, col::surface_container, 12);
    push_clip(grow);
    for (int i = 0; i < (int)s_pop.items.size(); i++) {
        Rc it = {m.x, m.y + 8 + ih * i - s_pop.scroll, m.w, ih};
        if (it.b() <= m.y || it.y >= m.b()) continue;
        bool sel = i == s_pop.selected;
        if (sel) fill(it, col::alpha(col::secondary_container, 1.0f), 0);
        state_layer(it, 0x7FFE0000 + i, col::on_surface, 0);
        if (sel) icon(ic::check, {it.x + 12, it.y, 20, ih}, col::on_secondary_container);
        text(s_pop.items[i], {it.x + 44, it.y, it.w - 56, ih}, F_BODY, sel ? col::on_secondary_container : col::on_surface);
        const float hy = std::max(it.y, m.y);
        if (!fresh && clicked(0x7FFE0000 + i, {it.x, hy, it.w, std::min(it.b(), m.b()) - hy})) { // only its visible part
            s_pop.result_id = s_pop.id;
            s_pop.result = i;
            s_pop.open = false;
            request_frame();
        }
    }
    pop_clip();
    if (maxs > 0) { // scroll position
        float th = std::max(32.0f, mh * mh / full), ty = m.y + (mh - th) * (s_pop.scroll / maxs);
        fill({m.r() - 6, ty + 4, 4, th - 8}, col::alpha(col::on_surface_variant, 0.38f), 2);
    }
    s_pop.drawing = false;
    // a press outside the menu closes it without reaching what is underneath
    if (s_pop.open && in.pressed && !fresh && !m.in(in.mx, in.my)) { s_pop.open = false; s_anim.erase(0x7FFF0000 + s_pop.id); request_frame(); }
    if (!s_pop.open) s_anim.erase(0x7FFF0000 + s_pop.id);
}

// ---------------------------------------------------------------- slider
bool slider(int id, Rc r, int& v, int lo, int hi, bool enabled) {
    float alpha = enabled ? 1.0f : 0.38f;
    float cy = r.y + r.h / 2;
    Rc hit = {r.x - 10, cy - 20, r.w + 20, 40};
    if (enabled) clicked(id, hit); // claims the drag on press
    bool changed = false;
    if (enabled && held(id)) {
        float t = std::clamp((in.mx - r.x) / r.w, 0.0f, 1.0f);
        int nv = lo + (int)std::lround(t * (hi - lo));
        if (nv != v) { v = nv; changed = true; }
    }
    float t = (float)(v - lo) / (hi - lo);
    float x = r.x + r.w * t;
    fill({r.x, cy - 2, r.w, 4}, col::alpha(col::secondary_container, alpha), 2);
    fill({r.x, cy - 2, x - r.x, 4}, col::alpha(col::primary, alpha), 2);
    if (enabled && (hovered(hit) || held(id))) circle(x, cy, 20, col::alpha(col::primary, held(id) ? 0.12f : 0.08f));
    circle(x, cy, 10, col::alpha(col::primary, alpha));
    return changed;
}
} // namespace ui
