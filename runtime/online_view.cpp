// online_view.cpp - online play: every machine shows only its own player's view, full screen.
//
// The game draws a match once per view. Its frame loop (f_ENG_800A0958) builds view 0 and sends it to the GPU, then
// view 1 and so on; what all players share (timer, messages) is built first in the last round and goes out with the
// last view. Two things turn that into one full-screen picture per machine:
//   1. The split layout is set to "one full-screen view" for the whole match. That is emulated state, so every
//      machine does the same write at the same point (before each step of the match loop, f_SYS_80039C64); the
//      game then creates all views full screen, on top of each other.
//   2. The port leaves out the primitives of the other players' views. Which primitives belong to a view is known
//      from where the game put them: the primitive buffer's write position before and after the view's two build
//      functions. This never touches emulated memory; the machines differ only in what they draw.
//   3. The radar is left out as well (radar_part), so nobody sees where the others are. Also drawing only.
//   4. Building views 3 and 4 takes no emulated time (view_build_begin): with them a step of the match took longer
//      than its 2 vblanks, so matches of 4 ran in slow motion. No event runs inside such a build; when it is done the
//      clock is put back. Every machine does this alike (part of the online protocol, netplay.cpp PROTO).
// Offline nothing changes: without a session the layout and the clock are left alone and no primitive is left out.
#include "psx.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

bool g_view_filter;
bool g_gpu_skip_draw;
extern u64 g_dbg_frames;

namespace {

const u32 CFG = 0x8004B394;       // match setup: u16 +0 views, u16 +2 human players, u32 +8 split layout (0 = full screen)
inline u32 links() { return g_six ? 0x8000B000u : 0x800BB37Cu; }   // per view 12 bytes: view, camera, player
const u32 DRAW_BUF = 0x80042F50;  // -> frame buffer record in use; its first word = where the next primitive goes
const u32 SCREEN_W = 0x80046B2C, SCREEN_H = 0x80046B2E; // u16 each
const u32 MAX_VIEWS = 6;   // four in the game; six with g_six (six.cpp)

struct Range { u32 lo, hi, view; };
Range s_range[16];  // primitives built since the last list that drew some of them
int s_ranges;
u32 s_open_lo, s_open_view;
const u32 FREE_VIEWS = 2;        // from this view on building one takes no time
const u64 FREE_MAX = 1000000;    // instructions; the longest builds take about 220000. One that waits for something
                                 // runs into this: then events go on and it costs its time
u64 s_open_at, s_open_next;      // clock and next event when the build began
bool s_free;                     // the open build takes no time
bool s_drawn;       // the list being sent holds primitives of these ranges
u32 s_local;        // view of this machine's player
u32 s_first;        // lowest primitive of a view in this list: what lies below was built before it, for everyone
int s_timer_from, s_timer_x; // where the shared match timer sits with 2+ players (y; -1 = where it belongs already)

// The radar (where every player is) stays hidden online: nobody can peek at the others. It is found by its
// background, then the markers drawn on it after that in the same list are left out too.
struct Box { int x0, y0, x1, y1; };
Box s_radar;
bool s_radar_on;

inline u32 rd32(u32 a) { u32 v; memcpy(&v, g_ram + (a & 0x1FFFFC), 4); return v; }
inline u32 rd16(u32 a) { u16 v; memcpy(&v, g_ram + (a & 0x1FFFFE), 2); return v; }

u32 prim_pos() { return rd32(rd32(DRAW_BUF)) & 0x1FFFFF; }

// One letter of a text line at height y: a 5-word packet (texture page + sprite), 24 bytes with its tag.
bool letter_at(u32 a, int y) {
    return a >= 0x18 && a < 0x1FFFE0 && rd32(a) >> 24 == 5 && rd32(a + 4) >> 24 == 0xE1 && rd32(a + 8) >> 26 == 0x19 &&
           (s16)(rd32(a + 12) >> 16) == y;
}

// Is the letter at a part of a button prompt ("press X to continue")? Those lines hold a button picture, 24 wide;
// the letters of one line lie next to each other in memory.
bool prompt_line(u32 a, int y) {
    for (int dir = -24; dir <= 24; dir += 48)
        for (u32 p = a, i = 0; i < 40 && letter_at(p, y); i++, p += dir)
            if ((rd32(p + 20) & 0xFFFF) == 24) return true;
    return false;
}

// The box of a quad's four vertices (w[i], w[i + step], ...); false if they are not the corners of an upright rectangle.
bool quad_box(const u32* w, int i, int step, Box& b) {
    int x[4], y[4];
    for (int k = 0; k < 4; k++) x[k] = (s16)w[i + k * step], y[k] = (s16)(w[i + k * step] >> 16);
    b = {x[0], y[0], x[0], y[0]};
    for (int k = 1; k < 4; k++) {
        b.x0 = x[k] < b.x0 ? x[k] : b.x0, b.x1 = x[k] > b.x1 ? x[k] : b.x1;
        b.y0 = y[k] < b.y0 ? y[k] : b.y0, b.y1 = y[k] > b.y1 ? y[k] : b.y1;
    }
    for (int k = 0; k < 4; k++)
        if ((x[k] != b.x0 && x[k] != b.x1) || (y[k] != b.y0 && y[k] != b.y1)) return false;
    return true;
}

bool on_radar(u32 xy, int m = 8) {
    const int x = (s16)xy, y = (s16)(xy >> 16);
    return x >= s_radar.x0 - m && x < s_radar.x1 + m && y >= s_radar.y0 - m && y < s_radar.y1 + m;
}

// The radar's marks come from one corner of the HUD texture (clut << 16 | v << 8 | u).
bool hud_uv(u32 cu) {
    const u32 u = cu & 0xFF, v = (cu >> 8) & 0xFF;
    return u >= 128 && u < 160 && v >= 112 && v < 128;
}

// Is the packet after the one at a a radar mark (texture page + sprite)?
bool mark_follows(u32 a) {
    const u32 nx = rd32(a) & 0x1FFFFC;
    return rd32(nx) >> 24 >= 5 && rd32(nx + 4) >> 24 == 0xE1 && ((rd32(nx + 8) >> 24) & ~2u) == 0x64 && hud_uv(rd32(nx + 16));
}

// Is this packet part of the radar? Its background: with 3-4 players one dark see-through rectangle (after a
// texture page) with the marks right after it, with 2 a grey circle in four 64x32 quarters. On it: small sprites
// from the HUD texture's corner (bases, players) and dots. Around the circle: the arrows to what lies outside it, whose
// tips are 76 x 38 from the middle of the 128 x 64 circle (ENG 80088E24).
bool radar_part(u32 addr, const u32* w, u32 n) {
    Box b;
    const bool bg = (n == 6 && w[0] >> 24 == 0xE1 && w[1] >> 24 == 0x2A && quad_box(w, 2, 1, b) && b.x1 - b.x0 >= 96 &&
                     b.x1 - b.x0 <= 160 && b.y1 - b.y0 >= 48 && b.y1 - b.y0 <= 80 && mark_follows(addr)) ||
                    (n == 9 && w[0] == 0x2E606060 && quad_box(w, 1, 2, b) && b.x1 - b.x0 == 64 && b.y1 - b.y0 == 32);
    if (bg) {
        if (!s_radar_on) s_radar = b, s_radar_on = true;
        s_radar = {b.x0 < s_radar.x0 ? b.x0 : s_radar.x0, b.y0 < s_radar.y0 ? b.y0 : s_radar.y0,
                   b.x1 > s_radar.x1 ? b.x1 : s_radar.x1, b.y1 > s_radar.y1 ? b.y1 : s_radar.y1};
        return true;
    }
    if (!s_radar_on) return false;
    const u32 o = w[0] >> 24 == 0xE1 ? 1 : 0; // a texture page first
    if (n <= o) return false;
    const u32 cmd = (w[o] >> 24) & ~2u;           // see-through or not
    if (cmd == 0x64 && n - o >= 4)                // sprite, any size
        return on_radar(w[o + 1]) && hud_uv(w[o + 2]) && (w[o + 3] & 0xFFFF) <= 16 && (w[o + 3] >> 16) <= 8;
    if (cmd == 0x74 && n - o >= 3) return on_radar(w[o + 1]) && hud_uv(w[o + 2]); // 8x8 sprite
    if (o) return false;
    if (cmd == 0x60 && n >= 3) return on_radar(w[1]) && (w[2] & 0xFFFF) <= 8 && (w[2] >> 16) <= 4; // dot
    if (cmd == 0x68 && n >= 2) return on_radar(w[1]);                                                // 1x1 dot
    if (cmd == 0x20 && n == 4) return on_radar(w[1], 13) && on_radar(w[2], 13) && on_radar(w[3], 13); // arrow
    return false;
}

// test harness: TB_STEP_LOG=1 logs, every 300 vblanks of a match, its steps (150 = full speed) and the longest build
// of each view in instructions
u64 s_cost_max[MAX_VIEWS];
bool step_log() {
    static const bool on = getenv("TB_STEP_LOG") != nullptr;
    return on;
}
void log_step() {
    static u64 from;
    static u32 steps;
    if (g_dbg_frames < from || g_dbg_frames - from > 400) from = g_dbg_frames, steps = 0; // another match
    if (g_dbg_frames - from >= 300) {
        plog("match: %u steps in %u vblanks, %u views, longest builds %u %u %u %u\n", steps, (u32)(g_dbg_frames - from),
             rd16(CFG), (u32)s_cost_max[0], (u32)s_cost_max[1], (u32)s_cost_max[2], (u32)s_cost_max[3]);
        memset(s_cost_max, 0, sizeof s_cost_max);
        from = g_dbg_frames, steps = 0;
    }
    steps++;
}

} // namespace

void view_match_step() {
    if (step_log()) log_step();
    // six players without a session (six.cpp's test harness): one view on screen as online
    const bool test = g_six && six_match_step() && !netplay_active();
    if (netplay_active() || netplay_ghosts() || test) {
        if (rd32(CFG + 8) != 0) { u32 zero = 0; memcpy(g_ram + ((CFG + 8) & 0x1FFFFC), &zero, 4); }
        g_view_filter = true;
    } else if (g_view_filter && (rd32(CFG + 8) != 0 || rd16(CFG) < 2)) {
        // a session that ended in mid-match keeps the full-screen picture until that match is over
        g_view_filter = false;
        s_ranges = 0;
    }
    // also after a session that ended in mid-match: this machine keeps its own team until the menus
    s_local = test ? six_view() : (u32)netplay_local_slot();
}

void view_build_begin(u32 view) {
    s_open_lo = prim_pos();
    s_open_view = MAX_VIEWS;
    const u32 n = rd16(CFG);
    for (u32 i = 0; i < n && i < MAX_VIEWS; i++)
        if (rd32(links() + 12 * i) == view) s_open_view = i;
    s_open_at = g_cycles;
    s_open_next = g_next_event;
    s_free = s_open_view >= FREE_VIEWS && s_open_view < MAX_VIEWS;
    if (s_free) g_next_event = g_cycles + FREE_MAX;
}

void view_build_end() {
    const u64 cost = g_cycles - s_open_at;
    if (s_open_view < MAX_VIEWS) s_cost_max[s_open_view] = std::max(s_cost_max[s_open_view], cost);
    if (s_free && cost < FREE_MAX) {
        g_cycles = s_open_at;
        g_next_event = std::min(s_open_next, g_next_event); // what the build scheduled may come first
    } else if (s_free) {
        static bool told;
        if (!told) plog("view %u: a build took %llu instructions, its time counts\n", s_open_view, (unsigned long long)cost);
        told = true;
    }
    s_free = false;
    const u32 hi = prim_pos();
    if (s_open_view >= MAX_VIEWS || hi <= s_open_lo) return;
    if (s_ranges && s_range[s_ranges - 1].view == s_open_view && s_range[s_ranges - 1].hi == s_open_lo) {
        s_range[s_ranges - 1].hi = hi; // scene and HUD of one view, built back to back
        return;
    }
    if (s_ranges == (int)(sizeof s_range / sizeof s_range[0])) s_ranges = 0; // lists that never went out
    s_range[s_ranges++] = {s_open_lo, hi, s_open_view};
}

bool view_list_begin() {
    s_drawn = false;
    s_radar_on = false;
    if (!g_view_filter || !s_ranges) return false;
    // only when the views really lie on top of each other, and this machine's player has one
    const u32 n = rd16(CFG);
    bool same = n >= 2 && n <= MAX_VIEWS && s_local < n;
    const u32 v0 = rd32(links());
    for (u32 i = 1; same && i < n; i++) {
        const u32 v = rd32(links() + 12 * i);
        same = rd32(v) == rd32(v0) && rd32(v + 4) == rd32(v0 + 4);
    }
    if (!same) { s_ranges = 0; return false; }
    s_first = 0x200000;
    for (int i = 0; i < s_ranges; i++) s_first = s_range[i].lo < s_first ? s_range[i].lo : s_first;
    // the timer: top centre with one player, moved down to the split line with more
    const int h = (int)rd16(SCREEN_H), players = (int)rd16(CFG + 2);
    s_timer_from = players == 2 ? h / 2 - 9 : players >= 3 ? h / 2 - 47 : -1;
    s_timer_x = (int)rd16(SCREEN_W) / 2 - 16;
    return true;
}

bool view_packet(u32 addr, u32* w, u32 n) {
    for (int i = 0; i < s_ranges; i++)
        if (addr >= s_range[i].lo && addr < s_range[i].hi) {
            s_drawn = true;
            return s_range[i].view != s_local || radar_part(addr, w, n);
        }
    if (radar_part(addr, w, n)) return true;
    // shared, built before the view: put the timer's digits (variable-size sprites) back at the top
    if (addr < s_first && s_timer_from >= 0 && n >= 4 && (w[0] >> 24) == 0x64) {
        const int x = (s16)w[1], y = (s16)(w[1] >> 16);
        if (y == s_timer_from && x >= s_timer_x && x < s_timer_x + 64) w[1] = (w[1] & 0xFFFF) | 20u << 16;
    }
    // the results' button prompt is on the split line too, where "you win" is now: put it below that
    if (addr < s_first && s_timer_from >= 0 && n >= 5 && (w[0] >> 24) == 0xE1 && (w[1] >> 26) == 0x19) {
        const int y = (int)rd16(SCREEN_H) / 2 - 6;
        if ((s16)(w[2] >> 16) == y && prompt_line(addr, y)) w[2] = (w[2] & 0xFFFF) | (u32)(y + 34) << 16;
    }
    return false;
}

void view_list_end() {
    if (s_drawn) s_ranges = 0;
}

// soft reset (an online session starting or ending): the new run starts with nothing filtered
void online_view_reset() {
    g_view_filter = false;
    g_gpu_skip_draw = false;
    s_ranges = 0;
    s_open_lo = s_open_view = 0;
    s_free = false;
    s_drawn = false;
    s_local = s_first = 0;
    s_timer_from = s_timer_x = 0;
    s_radar = Box{};
    s_radar_on = false;
}
