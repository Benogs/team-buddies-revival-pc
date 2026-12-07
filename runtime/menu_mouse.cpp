// menu_mouse.cpp - point and click in the game's menus (setting mouse).
//
// The menus (the MNU overlay) draw every word with one function, FN_TEXT (font, x, y, text; flags, rgb), and every
// picture with FN_SPRITE (sprite, depth, x, y; rgb, 0, 0, centred). Recompiler hooks at both functions' entry and
// return (recomp.cpp) report each call here with the primitives it added to the frame's list, so the port knows where
// every word and picture of the frame is on the screen. From that, at the end of each frame (DrawOTag), it finds what
// the mouse can point at:
//   - button lines ("X SELECT", "triangle BACK", "START CONTINUE"): a button's picture (sprites 246, 249, 252) and the
//     word after it; a click presses that button
//   - rows with arrows (OPTIONS, CONTROL, BATTLE SELECT): two arrow pictures on one line (254 left, 255 right; 256
//     and 257 lit, on the selected row) and the words on that line. Arrows pointing out change the row's value: a
//     click on one presses left or right. Arrows pointing in are decoration: the row is a command, like a list's word
//   - lists of words (SINGLE, the ONLINE screen): the word drawn selected (flag 16) and the words like it above and
//     below it (same x, same alignment, evenly spaced)
//   - HOME's five boxes (online_menu.cpp knows them, ONLINE is the port's)
//   - the European disc's language screen at the start (its own code, LNG, draws its pictures with a function like
//     FN_SPRITE, hooked the same way): its two arrows, picture 2 left and 3 right; a click on one presses left or
//     right, anywhere else X
//   - the pause menu in a battle (CONTINUE, CAMERA, MAP, OPTIONS, EXIT GAME and the pages behind them): the battle
//     draws its words with SYS 80041504 (font, x, y, text; 0, 256, selected), hooked the same way while the battle
//     is paused; they make a list of words as above. On its SOUND SETUP page each row's volume bar is part of the
//     row: held on a bar, the left button sets that volume where the cursor is (left or right held until it is)
// Pointing at another row, word or box selects it, as in a PC game: the port presses up or down (on HOME also left
// or right) until the game has selected it, looking at each new frame what the press did (a list may wrap, or end).
// A click then picks it (X); on a row that has values a click only selects. Everything goes through player 1's pad,
// as if pressed, so online every machine sees the same. Where none of this is on the screen (the results, TEAM
// SELECT) a click is X, as before; in a movie (the logos, the intro) it is Start, which skips it.
// TB_MOUSE="frame=x,y;frame=x,y,down" (test harness): the cursor in the game's screen pixels (or "frame=wx,y": the
// window's) and the left button, on the frames of TB_INPUT; TB_MENU_LOG=1 (or all, every frame) logs the frame's words and pictures.
#include "rec.h"
#include "region.h"
#include "psx.h"
#include "platform_common.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

bool aim_menu_mouse();   // aim.cpp: the menus take the mouse (setting mouse, the window has the focus, not typing)
bool aim_menu_left();    // aim.cpp: the left button is held in the menus
bool aim_pause_menu();   // aim.cpp: a battle is paused (its pause menu is up)

namespace {

const u32 DRAW_BUF = GA(0x80042F50u); // -> frame buffer record in use; its first word = where the next primitive goes
const u32 RA_PORT = GA(0x8001C204u);  // the port's own calls to the two functions (online_menu.cpp) come from DrawOTag
const u32 F_CENTRED = 2, F_SELECTED = 16;
const u32 SPR_CROSS = 246, SPR_TRIANGLE = 249, SPR_START = 252;
const u32 SPR_LEFT = 254, SPR_RIGHT = 255, SPR_LEFT_LIT = 256, SPR_RIGHT_LIT = 257;
const int HOME_W = 192, HOME_H = 80;
const int HOLD = 3, GAP = 2;     // polls a press is held, then released, before the port looks again
const int WAIT_MAX = 30;         // polls to wait for a press to show in the menus (online it comes a few frames later)

u32 r32(u32 a) { u32 v; memcpy(&v, g_ram + (a & 0x1FFFFC), 4); return v; }
u8 r8(u32 a) { return g_ram[a & 0x1FFFFF]; }
u16 r16(u32 a) { u16 v; memcpy(&v, g_ram + (a & 0x1FFFFE), 2); return v; }

// the pause menu: its page, and SOUND SETUP's volume bars (the USA code draws them at ENG 800AD600, from x 366 on the rows' lines:
// 25 pixels for every 410 of 0-2048; holding left or right moves the selected row's volume by 16 a frame)
const u32 PAUSE_PAGE = GA(0x800BC2A4u);
const u32 VOLUMES = GA(0x8004A9C4u);  // +0x5E effects, +0x5C music, +0x60 speech
const u32 PAGE_SOUND = 5;
const int BAR_X = 366, BAR_W = 125, BAR_H = 7, VOL_MAX = 2048;
const int BAR_Y[3] = {111, 123, 135};
const u32 BAR_VOL[3] = {0x5E, 0x5C, 0x60};
bool ram_ptr(u32 a) { return (a >> 24) == 0x80 && (a & 0x1FFFFF) < 0x200000 - 4; }
u32 prim_pos() { const u32 rec = r32(DRAW_BUF); return ram_ptr(rec) ? r32(rec) & 0x1FFFFF : 0; }

struct Item {
    bool text, lng;      // lng: a picture of the language screen
    u32 ra, flags, what; // what: the text's address, or the sprite's number
    int x, y;            // as called
    int x0, y0, x1, y1;  // the primitives' box (x1, y1 past the end); x0 >= x1: none
};
std::vector<Item> s_cur, s_last; // this frame's, the last frame's
int s_depth[4];          // the words, the pictures, the language screen's pictures, the pause menu's words
u32 s_start[4];
Item s_open[4];

// the box of the primitives the game wrote from `from` to `to` (one packet after the other)
void prim_box(u32 from, u32 to, Item& it) {
    it.x0 = it.y0 = 1 << 20;
    it.x1 = it.y1 = -(1 << 20);
    auto pt = [&](u32 w, int dw = 0, int dh = 0) {
        const int x = (s32)(w << 21) >> 21, y = (s32)((w >> 16) << 21) >> 21;
        it.x0 = std::min(it.x0, x);
        it.y0 = std::min(it.y0, y);
        it.x1 = std::max(it.x1, x + std::max(dw, 1));
        it.y1 = std::max(it.y1, y + std::max(dh, 1));
    };
    for (int guard = 0; from < to && guard < 4096; guard++) {
        const u32 tag = r32(0x80000000u | from), len = tag >> 24;
        u32 p = from + 4;
        const u32 end = from + 4 + len * 4;
        while (p < end) {
            const u32 w0 = r32(0x80000000u | p), op = w0 >> 24;
            auto w = [&](int i) { return r32(0x80000000u | (p + 4 * i)); };
            int size = 1;
            if (op >= 0x20 && op < 0x40) { // polygons: colour (gouraud: per vertex), vertex, uv (textured) per vertex
                const bool tex = op & 4, quad = op & 8, gour = op & 0x10;
                int i = 1;
                for (int v = 0; v < (quad ? 4 : 3); v++) {
                    if (gour && v) i++;
                    pt(w(i++));
                    if (tex) i++;
                }
                size = i;
            } else if (op >= 0x60 && op < 0x80) { // rectangles: colour, xy (, uv), (size)
                const bool tex = op & 4;
                const int sz = (op >> 3) & 3; // 0 variable, 1 1x1, 2 8x8, 3 16x16
                int dw = 1, dh = 1;
                if (sz == 0) { const u32 wh = w(tex ? 3 : 2); dw = wh & 0xFFFF; dh = wh >> 16; }
                else if (sz == 2) dw = dh = 8;
                else if (sz == 3) dw = dh = 16;
                pt(w(1), dw, dh);
                size = 2 + (tex ? 1 : 0) + (sz == 0 ? 1 : 0);
            } else if (op == 0 || (op >= 0xE1 && op <= 0xE6)) {
                size = 1;
            } else {
                break; // lines and the rest: not in the menus' words and pictures
            }
            p += 4 * size;
        }
        from = end;
    }
}

// ---------------------------------------------------------------- what the mouse can point at
struct Rect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool in(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
    int cx() const { return (x0 + x1) / 2; }
    int cy() const { return (y0 + y1) / 2; }
    bool same(const Rect& o) const { return std::abs(x0 - o.x0) <= 4 && std::abs(y0 - o.y0) <= 4 && std::abs(x1 - o.x1) <= 4 && std::abs(y1 - o.y1) <= 4; }
};
Rect box(const Item& i) { return {i.x0, i.y0, i.x1, i.y1}; }
Rect unite(const Rect& a, const Rect& b) { return {std::min(a.x0, b.x0), std::min(a.y0, b.y0), std::max(a.x1, b.x1), std::max(a.y1, b.y1)}; }
Rect grow(const Rect& a, int dx, int dy) { return {a.x0 - dx, a.y0 - dy, a.x1 + dx, a.y1 + dy}; }

struct Target { Rect r; bool selected, value; }; // value: a row whose arrows change it (a click only selects it)
struct Arrow { Rect r; int target; u16 dir; };
struct Hint { Rect r; u16 button; };
struct Slider { Rect r; int target; u32 vol; }; // a volume bar (the pause's SOUND SETUP), of that row
struct Spots {
    std::vector<Target> targets;
    std::vector<Arrow> arrows;
    std::vector<Hint> hints;
    std::vector<Slider> sliders;
    bool home = false;     // HOME: the boxes are in a grid (left and right too)
    int selected = -1;
    bool any() const { return !targets.empty() || !arrows.empty() || !hints.empty(); }
};
Spots s_spots;

bool is_arrow(const Item& i) { return !i.text && i.what >= SPR_LEFT && i.what <= SPR_RIGHT_LIT; }

void build_spots() {
    Spots sp;
    // with the ONLINE screen up only the port's words count: HOME runs under it, its words are left out of the picture
    const bool port_only = online_menu_screen_open();
    std::vector<const Item*> it;
    for (const Item& i : s_last) if (i.x0 < i.x1 && (!port_only || i.ra == RA_PORT)) it.push_back(&i);
    std::vector<bool> used(it.size());

    // the language screen's arrows
    for (size_t k = 0; k < it.size(); k++)
        if (it[k]->lng && (it[k]->what == 2 || it[k]->what == 3)) {
            sp.arrows.push_back({grow(box(*it[k]), 8, 8), -1, (u16)(it[k]->what == 2 ? PAD_LEFT : PAD_RIGHT)});
            used[k] = true;
        } else if (it[k]->lng) used[k] = true;

    // button lines: the button's picture and the word right after it, under or beside it
    for (size_t k = 0; k < it.size(); k++) {
        if (used[k]) continue;
        const Item& a = *it[k];
        const u16 b = a.text ? 0 : a.what == SPR_CROSS ? PAD_CROSS : a.what == SPR_TRIANGLE ? PAD_TRIANGLE : a.what == SPR_START ? PAD_START : 0;
        if (!b) continue;
        Rect r = box(a);
        used[k] = true;
        if (k + 1 < it.size() && it[k + 1]->text) {
            const Rect t = box(*it[k + 1]);
            if (t.y0 >= r.y0 - 4 && t.y0 <= r.y1 + 8 && t.x1 >= r.x0 - 40 && t.x0 <= r.x1 + 40) { r = unite(r, t); used[k + 1] = true; }
        }
        sp.hints.push_back({grow(r, 2, 2), b});
    }

    // rows with arrows: the arrows of one line, a left and a right place
    std::vector<std::vector<size_t>> lines;
    for (size_t k = 0; k < it.size(); k++) {
        if (used[k] || !is_arrow(*it[k])) continue;
        bool put = false;
        for (auto& l : lines)
            if (std::abs(it[l[0]]->y0 - it[k]->y0) <= 3) {
                // a second pair on the same line (BATTLE SELECT's BATTLE TOYS beside BATTLE TYPE): its own row
                int places = 0;
                for (size_t m : l) if (std::abs(it[m]->x0 - it[k]->x0) > 2) places++;
                bool known = false;
                for (size_t m : l) if (std::abs(it[m]->x0 - it[k]->x0) <= 2) known = true;
                if (!known && places >= 2) {
                    // the line has its two places: a new place left of its left one or right of its right one starts another row
                    int lo = 1 << 20, hi = -(1 << 20);
                    for (size_t m : l) { lo = std::min(lo, it[m]->x0); hi = std::max(hi, it[m]->x0); }
                    if (it[k]->x0 < lo || it[k]->x0 > hi) continue;
                }
                l.push_back(k);
                put = true;
                break;
            }
        if (!put) lines.push_back({k});
    }
    for (auto& l : lines) {
        int lo = 1 << 20, hi = -(1 << 20);
        for (size_t m : l) { lo = std::min(lo, it[m]->x0); hi = std::max(hi, it[m]->x0); }
        if (hi - lo <= 2) continue; // one place only: not a row
        Rect lr{1 << 20, 1 << 20, -(1 << 20), -(1 << 20)}, rr = lr;
        bool lit = false, out = false, any_left_unlit = false, left_lit_out = false;
        for (size_t m : l) {
            const Item& a = *it[m];
            const bool left = std::abs(a.x0 - lo) <= 2;
            (left ? lr : rr) = unite(left ? lr : rr, box(a));
            if (a.what == SPR_LEFT_LIT || a.what == SPR_RIGHT_LIT) lit = true;
            if (left && (a.what == SPR_LEFT || a.what == SPR_RIGHT)) { any_left_unlit = true; out = a.what == SPR_LEFT; }
            if (left && a.what == SPR_LEFT_LIT) left_lit_out = true;
            used[m] = true;
        }
        if (!any_left_unlit) out = left_lit_out;
        Rect row = unite(lr, rr);
        sp.targets.push_back({row, lit, out});
        if (out) {
            const int t = (int)sp.targets.size() - 1;
            sp.arrows.push_back({grow(lr, 4, 4), t, PAD_LEFT});
            sp.arrows.push_back({grow(rr, 4, 4), t, PAD_RIGHT});
        }
    }
    // the rows take the words and pictures of their line: between their arrows, or beside them (OPTIONS' SFX)
    const size_t nrows = sp.targets.size();
    for (size_t k = 0; k < it.size(); k++) {
        if (used[k]) continue;
        const Rect b = box(*it[k]);
        int best = -1;
        for (size_t t = 0; t < nrows; t++) {
            const Rect& r = sp.targets[t].r;
            if (b.cy() < r.y0 - 2 || b.cy() > r.y1 + 2) continue;
            if (b.cx() >= r.x0 && b.cx() < r.x1) { best = (int)t; break; } // between this row's arrows
            if (b.x0 > r.x1 + 32 || b.x1 < r.x0 - 32) continue; // far off (the screen's picture, top left)
            bool other = false; // between another row's arrows on the line: that one's
            for (size_t u = 0; u < nrows; u++)
                if (u != t && b.cy() >= sp.targets[u].r.y0 - 2 && b.cy() <= sp.targets[u].r.y1 + 2 &&
                    b.cx() >= sp.targets[u].r.x0 && b.cx() < sp.targets[u].r.x1) other = true;
            if (!other && best < 0) best = (int)t;
        }
        if (best < 0) continue;
        Target& t = sp.targets[best];
        t.r = unite(t.r, b);
        if (it[k]->text && (it[k]->flags & F_SELECTED)) t.selected = true;
        used[k] = true;
    }
    for (size_t t = 0; t < nrows; t++) sp.targets[t].r = grow(sp.targets[t].r, 0, 4);

    // a list of words: the selected one, and those like it above and below, evenly spaced
    for (size_t k = 0; k < it.size() && sp.targets.size() == nrows; k++) {
        const Item& s = *it[k];
        if (used[k] || !s.text || !(s.flags & F_SELECTED)) continue;
        std::vector<size_t> like;
        for (size_t m = 0; m < it.size(); m++) {
            const Item& o = *it[m];
            if (used[m] || !o.text || o.x != s.x || (o.flags & F_CENTRED) != (s.flags & F_CENTRED)) continue;
            if (std::abs((o.y1 - o.y0) - (s.y1 - s.y0)) > 5) continue;
            like.push_back(m);
        }
        std::sort(like.begin(), like.end(), [&](size_t a, size_t b) { return it[a]->y < it[b]->y; });
        const int at = (int)(std::find(like.begin(), like.end(), k) - like.begin());
        int step = 1 << 20;
        for (size_t i = 1; i < like.size(); i++) step = std::min(step, it[like[i]]->y - it[like[i - 1]]->y);
        int a = at, b = at;
        if (like.size() > 1 && step > 0) {
            while (a > 0 && it[like[a]]->y - it[like[a - 1]]->y <= step * 3 / 2) a--;
            while (b + 1 < (int)like.size() && it[like[b + 1]]->y - it[like[b]]->y <= step * 3 / 2) b++;
        }
        const int h = s.y1 - s.y0, pad = like.size() > 1 && step < (1 << 20) ? std::max(2, (step - h + 4) / 2) : 4;
        for (int i = a; i <= b; i++) {
            sp.targets.push_back({grow(box(*it[like[i]]), 12, pad), like[i] == k, false});
            used[like[i]] = true;
        }
    }

    // the pause's SOUND SETUP: each row takes its volume bar, right of its words (a click on the words only selects)
    if (aim_pause_menu() && r32(PAUSE_PAGE) == PAGE_SOUND)
        for (int b = 0; b < 3; b++) {
            const Rect bar{BAR_X - 4, BAR_Y[b] - 3, BAR_X + BAR_W + 6, BAR_Y[b] + BAR_H + 3};
            int best = -1;
            for (size_t t = 0; t < sp.targets.size(); t++)
                if (best < 0 || std::abs(sp.targets[t].r.cy() - bar.cy()) < std::abs(sp.targets[best].r.cy() - bar.cy())) best = (int)t;
            if (best < 0 || std::abs(sp.targets[best].r.cy() - bar.cy()) > 6) continue;
            sp.targets[best].r = unite(sp.targets[best].r, bar);
            sp.targets[best].value = true;
            sp.sliders.push_back({bar, best, BAR_VOL[b]});
        }

    // HOME: its boxes, a grid
    int xy[10];
    const int sel = port_only ? -1 : online_home(xy);
    if (sel >= 0) {
        sp.targets.clear();
        sp.arrows.clear();
        sp.home = true;
        for (int i = 0; i < 5; i++) sp.targets.push_back({{xy[2 * i], xy[2 * i + 1], xy[2 * i] + HOME_W, xy[2 * i + 1] + HOME_H}, i == sel, false});
    }
    for (size_t t = 0; t < sp.targets.size(); t++) if (sp.targets[t].selected && sp.selected < 0) sp.selected = (int)t;
    s_spots = std::move(sp);
}

// ---------------------------------------------------------------- the log (TB_MENU_LOG)
int s_log = -1; // 0 off, 1 changes, 2 every frame
std::string s_logged;

bool log_on() {
    if (s_log < 0) {
        const char* e = getenv("TB_MENU_LOG");
        s_log = !e ? 0 : !strcmp(e, "all") ? 2 : 1;
    }
    return s_log > 0;
}

void log_frame() {
    if (!log_on()) return;
    std::string o;
    char b[256];
    for (const Item& it : s_last) {
        std::string t;
        if (it.text)
            for (u32 a = it.what, n = 0; n < 40; a++, n++) {
                const u8 ch = r8(a);
                if (!ch) break;
                t += ch >= 32 && ch < 127 ? (char)ch : '?';
            }
        snprintf(b, sizeof b, "  %s ra=%08X fl=%02X %s%s @%d,%d box %d,%d-%d,%d\n", it.text ? "T" : it.lng ? "L" : "S", it.ra, it.flags,
                 it.text ? "" : "#", it.text ? t.c_str() : std::to_string(it.what).c_str(), it.x, it.y, it.x0, it.y0, it.x1,
                 it.y1);
        o += b;
    }
    const Spots& sp = s_spots;
    for (const Hint& h : sp.hints) { snprintf(b, sizeof b, "  = hint %04X %d,%d-%d,%d\n", h.button, h.r.x0, h.r.y0, h.r.x1, h.r.y1); o += b; }
    for (size_t t = 0; t < sp.targets.size(); t++) {
        const Target& g = sp.targets[t];
        snprintf(b, sizeof b, "  = target %zu %d,%d-%d,%d%s%s\n", t, g.r.x0, g.r.y0, g.r.x1, g.r.y1, g.selected ? " selected" : "", g.value ? " value" : "");
        o += b;
    }
    for (const Arrow& a : sp.arrows) { snprintf(b, sizeof b, "  = arrow %04X of %d %d,%d-%d,%d\n", a.dir, a.target, a.r.x0, a.r.y0, a.r.x1, a.r.y1); o += b; }
    for (const Slider& s : sp.sliders) { snprintf(b, sizeof b, "  = slider of %d +%02X %d,%d-%d,%d\n", s.target, s.vol, s.r.x0, s.r.y0, s.r.x1, s.r.y1); o += b; }
    if (o == s_logged && s_log < 2) return;
    s_logged = o;
    const DisplayInfo d = gpu_display();
    plog("menu frame %llu (screen %dx%d):\n%s", (unsigned long long)gpu_flips(), d.w, d.h, o.c_str());
}

// ---------------------------------------------------------------- the frame's calls
void open(CPU* c, int k) {
    if (s_depth[k]++) return; // the selected word draws itself again inside (its shadow)
    Item& it = s_open[k];
    it.text = k == 0 || k == 3;
    it.lng = k == 2;
    it.ra = c->r[31];
    if (k == 0) { it.what = c->r[7]; it.x = (s16)c->r[5]; it.y = (s16)c->r[6]; it.flags = r32(c->r[29] + 16); }
    else if (k == 3) { it.what = c->r[7]; it.x = (s16)c->r[5]; it.y = (s16)c->r[6]; it.flags = r32(c->r[29] + 24) ? F_SELECTED : 0; }
    else { it.what = c->r[4]; it.x = (s16)c->r[6]; it.y = (s16)c->r[7]; it.flags = r32(c->r[29] + 28); }
    s_start[k] = prim_pos();
}

void close(int k) {
    if (s_depth[k] <= 0) { s_depth[k] = 0; return; }
    if (--s_depth[k]) return;
    Item it = s_open[k];
    const u32 now = prim_pos();
    if (s_start[k] && now > s_start[k] && now - s_start[k] < 0x10000) prim_box(s_start[k], now, it);
    else { it.x0 = it.y0 = 0; it.x1 = it.y1 = 0; }
    s_cur.push_back(it);
}

// ---------------------------------------------------------------- the mouse
struct Nav {
    bool on = false;
    float x = 0, y = 0;   // the point it goes to (what is there is selected when the game draws it selected)
    u16 dir = 0, then = 0; // the press that moves, the press once there (0: none)
    int budget = 0;
    bool pressed = false, reversed = false;
    Rect last;            // the selection before the last press
};
Nav s_nav;
u16 s_button;             // the press being made
int s_hold, s_gap, s_wait;
u64 s_wait_flip;
float s_mx = -1, s_my = -1;
bool s_left_was;
bool s_click, s_click_on;  // a click not handled yet (a press was being made), on the picture or not
float s_cx, s_cy;         // where it was
int s_hover = -1;         // the target the cursor was over at the last poll
int s_drag = -1;          // the volume bar being set (Spots::sliders), -1 none
bool s_drag_held;         // the button is still held on it: the volume follows the cursor
float s_drag_x;           // where the volume goes, in the screen's x

void press(u16 b) {
    s_button = b;
    s_hold = HOLD;
    if (log_on()) plog("menu mouse: press %04X (frame %llu%s)\n", b, (unsigned long long)gpu_flips(), movie_showing() ? ", a movie" : "");
}

int target_at(float x, float y) {
    for (size_t t = 0; t < s_spots.targets.size(); t++) if (s_spots.targets[t].r.in(x, y)) return (int)t;
    return -1;
}

void go(float x, float y, u16 then) {
    s_nav = Nav();
    s_nav.on = true;
    s_nav.x = x;
    s_nav.y = y;
    s_nav.then = then;
    s_nav.budget = (int)s_spots.targets.size() + 2;
}

void nav_step() {
    const Spots& sp = s_spots;
    const int t = target_at(s_nav.x, s_nav.y);
    if (t < 0 || sp.selected < 0) { s_nav.on = false; return; }
    if (sp.targets[t].selected) {
        s_nav.on = false;
        if (s_nav.then) press(s_nav.then);
        return;
    }
    const Rect& cur = sp.targets[sp.selected].r, &to = sp.targets[t].r;
    if (s_nav.pressed && cur.same(s_nav.last)) { // the press moved nothing: the list ends there
        if (s_nav.reversed || sp.home) { s_nav.on = false; return; }
        s_nav.reversed = true;
        s_nav.dir = s_nav.dir == PAD_UP ? PAD_DOWN : PAD_UP;
    }
    if (--s_nav.budget < 0) { s_nav.on = false; return; }
    if (sp.home) { // a grid: towards it, up or down first
        const int dx = to.cx() - cur.cx(), dy = to.cy() - cur.cy();
        s_nav.dir = std::abs(dy) > HOME_H / 2 ? (dy < 0 ? PAD_UP : PAD_DOWN) : (dx < 0 ? PAD_LEFT : PAD_RIGHT);
    } else if (!s_nav.pressed) {
        s_nav.dir = to.cy() < cur.cy() ? PAD_UP : PAD_DOWN; // then on in that direction (a list may wrap)
    }
    s_nav.last = cur;
    s_nav.pressed = true;
    press(s_nav.dir);
}

// TB_MOUSE: the test harness's cursor and left button
struct Step { int frame; float x, y; bool down, window; }; // window: x, y in the window's pixels ("w" before x)
std::vector<Step> s_script;
int s_scripted = -1;

bool scripted(int frame, float& x, float& y, bool& down) {
    if (s_scripted < 0) {
        s_scripted = 0;
        if (const char* e = getenv("TB_MOUSE")) {
            s_scripted = 1;
            for (const char* p = e; *p;) {
                Step s = {0, 0, 0, false, false};
                int d = 0, n = 0;
                if (sscanf(p, "%d=w%f,%f,%d", &s.frame, &s.x, &s.y, &d) >= 3) {
                    s.window = true;
                    n = sscanf(p, "%d=w%f,%f,%d", &s.frame, &s.x, &s.y, &d);
                } else {
                    n = sscanf(p, "%d=%f,%f,%d", &s.frame, &s.x, &s.y, &d);
                }
                if (n >= 3) { s.down = n == 4 && d; s_script.push_back(s); }
                p = strchr(p, ';');
                if (!p) break;
                p++;
            }
        }
    }
    if (!s_scripted) return false;
    const Step* cur = nullptr;
    for (const Step& s : s_script) if (frame >= s.frame) cur = &s;
    x = cur ? cur->x : -1;
    y = cur ? cur->y : -1;
    if (cur && cur->window && !window_to_picture((int)cur->x, (int)cur->y, x, y)) x = y = -1;
    down = cur && cur->down;
    return true;
}

} // namespace

void menu_mouse_text(CPU* c) { open(c, 0); }
void menu_mouse_text_end(CPU*) { close(0); }
void menu_mouse_sprite(CPU* c) { open(c, 1); }
void menu_mouse_sprite_end(CPU*) { close(1); }
void menu_mouse_lng(CPU* c) { open(c, 2); }
void menu_mouse_lng_end(CPU*) { close(2); }
void menu_mouse_ptext(CPU* c) { if (aim_pause_menu()) open(c, 3); } // the battle's other words (not paused): none
void menu_mouse_ptext_end(CPU*) { close(3); }

// DrawOTag of the flip: the frame's words and pictures are complete
void menu_mouse_frame() {
    s_last.swap(s_cur);
    s_cur.clear();
    s_depth[0] = s_depth[1] = s_depth[2] = s_depth[3] = 0;
    build_spots();
    log_frame();
}

// poll_input, after the scripted test input: player 1's pad gets the presses the mouse makes
void menu_mouse_input(PadState& p0, int frame) {
    float mx = -1, my = -1;
    bool left = false;
    const bool test = scripted(frame, mx, my, left);
    const bool active = test || aim_menu_mouse();
    if (!active) {
        s_nav.on = false;
        s_hold = s_gap = s_wait = 0;
        s_hover = -1;
        s_drag = -1;
        s_left_was = s_click = false;
        s_mx = s_my = -1;
        return;
    }
    const bool on = test ? mx >= 0 : mouse_on_picture(mx, my);
    if (!test) left = aim_menu_left();
    if (left && !s_left_was) { s_click = true; s_click_on = on; s_cx = mx; s_cy = my; } // kept while a press is made
    s_left_was = left;
    if (p0.buttons && s_nav.on) s_nav.on = false; // a key or button pressed: the player moves the selection
    if (p0.buttons) s_drag = -1;
    if (s_drag >= 0) {
        if (left && on) s_drag_x = mx;
        if (!left) s_drag_held = false;
    }

    auto hold = [&] { // a press: held, then released, then the menus show what it did
        p0.buttons |= s_button;
        if (--s_hold == 0) { s_gap = GAP; s_wait = WAIT_MAX; s_wait_flip = gpu_flips(); }
    };
    if (s_hold > 0) { hold(); return; }
    if (s_gap > 0) { s_gap--; return; }
    const Spots& sp = s_spots;
    if (s_wait > 0) {
        // two frames of the menus at least; going somewhere, until the selection moved (online the press reaches the
        // game a few frames later), or for WAIT_MAX polls (it did not move: the list ends there)
        const bool drawn = gpu_flips() >= s_wait_flip + 2;
        const bool moved_sel = sp.selected >= 0 && !sp.targets[sp.selected].r.same(s_nav.last);
        if (--s_wait > 0 && (!drawn || (s_nav.on && s_nav.pressed && !moved_sel))) return;
        s_wait = 0;
    }

    const bool moved = on && (std::fabs(mx - s_mx) >= 1 || std::fabs(my - s_my) >= 1);
    if (on) { s_mx = mx; s_my = my; }
    if (s_click) {
        s_click = false;
        s_nav.on = false;
        const float x = s_cx, y = s_cy;
        bool done = false;
        const bool here = s_click_on; // off the picture (the black beside it): on nothing
        if (movie_showing()) { press(PAD_START); done = true; } // skips it, as Start does on a pad
        for (size_t k = 0; k < sp.sliders.size(); k++)
            if (here && !done && sp.selected >= 0 && sp.sliders[k].r.in(x, y)) {
                s_drag = (int)k;
                s_drag_held = true;
                s_drag_x = x;
                if (!sp.targets[sp.sliders[k].target].selected) go(x, y, 0); // its row first
                done = true;
            }
        for (const Hint& h : sp.hints)
            if (here && !done && h.r.in(x, y)) { press(h.button); done = true; }
        for (const Arrow& a : sp.arrows)
            if (here && !done && a.r.in(x, y)) {
                if (sp.selected < 0 || sp.targets[a.target].selected) press(a.dir);
                else go(x, y, a.dir);
                done = true;
            }
        const int t = !here || done || sp.selected < 0 ? -1 : target_at(x, y);
        if (t >= 0) {
            const u16 then = sp.targets[t].value ? 0 : PAD_CROSS;
            if (!sp.targets[t].selected) go(x, y, then);
            else if (then) press(then);
            done = true;
        }
        // nothing there, or nothing on the frame to move a selection to (the language screen beside its arrows, the
        // results, TEAM SELECT): a click is X, as on a pad
        if (!done && sp.selected < 0) press(PAD_CROSS);
    } else if (moved && sp.selected >= 0 && s_drag < 0) { // pointing at another row, word or box selects it
        const int t = target_at(mx, my);
        if (t >= 0 && t != s_hover && !sp.targets[t].selected) go(mx, my, 0);
        s_hover = t;
    }
    // a volume bar: once its row is selected, left or right held until the volume is where the cursor is (a click
    // sets it there, a drag follows the cursor)
    if (s_drag >= 0 && !s_nav.on && s_hold == 0) {
        if (s_drag >= (int)sp.sliders.size()) {
            s_drag = -1; // the page went
        } else if (!sp.targets[sp.sliders[s_drag].target].selected) {
            if (!s_drag_held) s_drag = -1; // the row could not be selected
        } else {
            const int want = std::clamp((int)std::lround((s_drag_x - BAR_X) * 410.0f / 25.0f), 0, VOL_MAX);
            const int now = (s16)r16(VOLUMES + sp.sliders[s_drag].vol);
            if (now < want - 8) p0.buttons |= PAD_RIGHT;
            else if (now > want + 8) p0.buttons |= PAD_LEFT;
            else if (!s_drag_held) s_drag = -1;
        }
    }
    if (s_nav.on && s_hold == 0) nav_step();
    if (s_hold > 0) hold(); // the press starts now
}
