// aim.cpp - keyboard and mouse the way a PC game has them (setting mouse), and the camera on a controller's right
// stick (camera_stick).
//
// In a battle the mouse turns the camera and the player's buddy faces where the camera looks; a controller's right
// stick does the same. The camera keys (the arrows) turn it too, and set its height: how steeply it looks down
// (camera_angle, kept; the game's is 45 degrees). With camera_tilt = free the mouse and the stick tilt it as well. The game has none of it: its camera turns only in
// 45 degree steps (Select) and a buddy faces where it walks. In the menus the cursor stays free: pointing selects
// and a left click picks (menu_mouse.cpp), the wheel moves through the items, a right click goes back (triangle), and
// the camera keys move like the d-pad. Esc goes back in the menus and pauses a battle offline (Start); online, where a pause stops
// everyone, it lets go of the mouse.
//
// Online every machine must move the same cameras at the same moment, so the camera travels in the pads like every
// other input. The local side writes it into the right stick, which Team Buddies never reads (aim_input):
//   rx  0x80 + v: the camera turns by v units of 4096 a circle this frame; past 64 a step of v is 8 units
//       (568 at most a frame)
//   ry  bit 0: the player's buddy faces where the camera looks (the mouse steers, or the stick is pushed)
//       bits 1-7: 0x40 + t: the camera's tilt from the game's angle, t * 8 units (towards above), every frame anew
//   (the stick's resting 0x80, 0x80 is: no turn, the game's angle, no aim)
// Every machine then applies what the pads hold (the same on all of them, netplay_sync): each frame the turn and the
// tilt (aim_frame), and each step of a buddy its facing, right after the game has turned it towards where it walks
// (aim_unit, a recompiler call hook). Locking a target (R1) leaves the facing to the game.
//
// The game's memory (USA addresses; region.h moves them for another release):
//   8004B394 u16 the battle's views; 800BB37C per view 12 bytes: view, camera, player (six.cpp: 8000B000)
//   camera, 120 bytes: +0x08 s16 its pitch as drawn, +0x0A s16 its yaw as drawn, +0x10 s32 its distance from what
//     it looks at, +0x14 s32 its yaw (0-4095), +0x1C s32 its height above it (negative: up), +0x20, +0x24, +0x2C
//     the distance, yaw and height it moves to (4480, steps * 512, -4480: 45 degrees from above), +0x3C its Select
//     steps, +0x40 what it looks at. Every step the camera's update (ENG 8009FB00) sets +0x24 to +0x3C times 512 and
//     moves +0x10, +0x14 and +0x1C part of the way to +0x20, +0x24 and +0x2C. Recompiler patches add the turn and
//     the tilt a player has made where it reads those (aim_camera_target, aim_camera_tilt). They are kept per view
//     in RAM the game never uses (8000D000: TURNS, then TILTS, s32 each; six.cpp's RAM ends at 8000CE80) and
//     cleared when a battle sets its cameras up (ENG 8009F6B4, aim_cameras_reset). Their math is integers only.
//     8000D030 LIFT: a low camera shows more of the map, and the game's primitive buffer has no end check
//     (draw_buffer.cpp). When the last frame used much of it, every camera goes up by LIFT units (never above the
//     game's 45 degrees), and back down slowly once frames use less. LIFT (and 8000D034, the battle's frames so
//     far) is emulated state like the tilts: every machine of a session computes the same.
//   player, 316 bytes: +0 the unit it controls, +14 u16 its pad (port * 4 + multitap slot)
//   unit, 932 bytes: +0x12 s16 where it faces (0: where a camera of yaw 0 looks, 1024: to its right)
//   800BDF8C u32 the battle's state: 2 paused
// WASD then walk relative to the camera as before: forward, back, and sideways while the buddy keeps facing ahead.
#include "rec.h"
#include "region.h"
#include "psx.h"
#include "platform_common.h"
#include "settings.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

extern u64 g_dbg_frames;

namespace {

const u32 CFG = GA(0x8004B394u);
const u32 BATTLE_STATE = GA(0x800BDF8Cu);
const u32 PAUSE_PAGE = GA(0x800BC2A4u); // the pause menu's page: 0 its first (CONTINUE ... EXIT GAME)
const u32 TURNS = 0x8000D000u;   // per view: the turn its player added to the camera's yaw, 0-4095
const u32 TILTS = 0x8000D018u;   // per view: the tilt its player added to the camera's angle from above
const u32 LIFT = 0x8000D030u;    // what the draw buffer adds to every tilt (towards above, units)
const u32 LIFT_FRAMES = 0x8000D034u; // frames since the battle set its cameras up (the lift waits for LIFT_WAIT of them)
const u32 LIFT_WAIT = 8;         // until then the game's second record can still hold where the buffers were set up
// the lift: the share of the draw buffer the last frame used (in 1/20) and how fast every camera goes up or back down
const u32 LIFT_HIGH = 15, LIFT_UP = 11, LIFT_DOWN = 8;   // past 75%: fast up; past 55%: up; below 40%: back down
const s32 LIFT_FAST = 32, LIFT_STEP = 8, LIFT_BACK = 1, LIFT_MAX = 512; // units a frame (32: 2.8 degrees); at most 45 degrees
inline u32 links() { return g_six ? 0x8000B000u : GA(0x800BB37Cu); }
const u32 MAX_VIEWS = 6;
const int TURN_FINE = 64, TURN_STEP = 8;   // the rx code: 1 unit a step up to 64, then 8
const int TILT_UNIT = 8;                   // the ry code's tilt: 8 units a step (0.7 degrees)
const int TILT_MIN = 171, TILT_MAX = 967;  // the camera's angle from above: 15 to 85 degrees
const int GAME_ANGLE = 512;                // the game's: 45 degrees
const double MOUSE_UNITS = 1.25;           // camera units a mouse count at mouse_sensitivity 100
const double KEY_TURN = 36, KEY_TILT = 8;  // camera units a frame while a camera key is held (about 160 and 35
                                           // degrees a second)

// the battle: a step of its loop came within the last frames (view_match_step's call site, cpu.cpp)
u64 s_step_frame;
bool s_stepped;
bool in_battle() { return s_stepped && g_dbg_frames - s_step_frame <= 4; }
bool paused() { return s_stepped && mem_read32(BATTLE_STATE) == 2; }

// the mouse, as the platform layer reports it (this machine only)
int s_dx, s_dy;            // counts since the last frame
bool s_held[MI_COUNT];     // buttons held in a battle (MI_LEFT..MI_FORWARD)
bool s_menu_held[MI_COUNT]; // buttons held in the menus
bool s_swallow[MI_COUNT];  // the click that brought the window to the front: it presses nothing
bool s_released;           // online, Esc let go of the mouse; a click in the window takes it again
bool s_captured;           // the game holds the mouse (cursor hidden, kept in the window)
bool s_menu;               // the menus take the mouse: wheel and clicks
bool s_focus_seen;         // the window had the focus at the last frame
bool s_escape;             // Esc was pressed since the last frame
bool s_told_offline, s_told_online; // the notice about the mouse was shown
double s_rest[4];          // the part of each pad's turn its code could not carry yet
double s_tilt[4];          // each pad's tilt from the angle set, in units (towards above; camera_tilt = free)
double s_angle;            // the angle set, in units (camera_angle, which the camera keys change)
int s_angle_seen = -1;     // camera_angle when s_angle was taken from it

// taps: a pad button pressed for 3 frames, then 3 released, so that the game sees each press (the wheel, Esc)
u16 s_taps[8];
int s_tap_count, s_tap_frames;
void tap(u16 bits) {
    if (bits && s_tap_count < 8) s_taps[s_tap_count++] = bits;
}

int decode(int v, int fine, int step) {
    const int a = std::abs(v);
    const int u = a <= fine ? a : fine + (a - fine) * step;
    return v < 0 ? -u : u;
}
int encode(double u, int fine, int step, int most) {
    const double a = std::fabs(u);
    int v = a <= fine ? (int)std::lround(a) : fine + (int)std::lround((a - fine) / step);
    v = std::min(v, most);
    return u < 0 ? -v : v;
}
int decode_turn(u8 rx) { return decode((int)rx - 0x80, TURN_FINE, TURN_STEP); }
s32 decode_tilt(u8 ry) { return ((s32)(ry >> 1) - 0x40) * TILT_UNIT; }
bool decode_aim(u8 ry) { return ry & 1; }

// a controller's stick across one axis: units this frame, 0 inside the dead zone, up to 48 (about 210 degrees a
// second at the game's 50 or 60 frames)
const double STICK_DEAD = 24.0;
double stick_turn(u8 x) {
    const double d = (double)x - 128.0;
    if (std::fabs(d) <= STICK_DEAD) return 0;
    const double t = std::min(1.0, (std::fabs(d) - STICK_DEAD) / (127.0 - STICK_DEAD));
    return (d < 0 ? -1 : 1) * t * t * 48.0;
}
bool stick_pushed(u8 x) { return std::fabs((double)x - 128.0) > STICK_DEAD; }

// sine and cosine times 4096 of an angle (4096 a circle), from integers only so that every machine gets the same
// (Bhaskara's formula, within 0.2 percent)
s32 isin(s32 a) {
    a &= 0xFFF;
    const bool neg = a >= 2048;
    if (neg) a -= 2048;
    const s64 p = (s64)a * (2048 - a);
    const s32 v = (s32)((65536 * p) / (20971520 - 4 * p));
    return neg ? -v : v;
}
s32 icos(s32 a) { return isin(a + 1024); }
// the angle from above of a camera at distance d and height u (both positive), 0-1024
s32 elevation(s32 d, s32 u) {
    s32 lo = 0, hi = 1024;
    while (lo < hi) {
        const s32 mid = (lo + hi + 1) / 2;
        if ((s64)isin(mid) * d <= (s64)icos(mid) * u) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}
// (d, u) turned by t towards above
void rotate(s32 d, s32 u, s32 t, s32& d2, s32& u2) {
    const s64 c = icos(t), s = isin(t);
    d2 = (s32)(((s64)d * c - (s64)u * s + 2048) >> 12);
    u2 = (s32)(((s64)d * s + (s64)u * c + 2048) >> 12);
}
// a tilt kept within the angles allowed from the camera's own (0 always is)
s32 tilt_clamp(s32 t, s32 d, s32 u) {
    const s32 e = elevation(d, u);
    return std::clamp(t, std::min(TILT_MIN - e, 0), std::max(TILT_MAX - e, 0));
}

// g_pads index of the game's pad number (port * 4 + multitap slot), as sio.cpp's player()
int pad_of(u32 slot) {
    const u32 port = slot / 4, tap_slot = slot % 4;
    if (port > 1) return -1;
    const bool mtap = g_settings.multitap && (port == 0 || g_six);
    if (!mtap && tap_slot) return -1;
    return mtap ? (int)(port * 4 + tap_slot) : (int)port;
}

bool ram_ptr(u32 a) { return a >= 0x80000000u && a < 0x80200000u; }

// a player's tilt with the draw buffer's lift: up by it, but not above the game's angle (0) unless the player's is
s32 lifted(s32 tilt, s32 lift) { return std::min(tilt + lift, std::max(tilt, 0)); }
bool s_lift_told; // the log has the first lift of this battle

struct View { u32 view, camera, player; int pad; };
int views(View (&out)[MAX_VIEWS]) {
    const u32 n = std::min<u32>(mem_read16(CFG), g_six ? 6 : 4);
    int k = 0;
    for (u32 v = 0; v < n && v < MAX_VIEWS; v++) {
        const u32 cam = mem_read32(links() + v * 12 + 4), pl = mem_read32(links() + v * 12 + 8);
        if (!ram_ptr(cam) || !ram_ptr(pl)) continue;
        const int pad = pad_of(mem_read16(pl + 14));
        if (pad < 0) continue;
        out[k++] = {v, cam, pl, pad};
    }
    return k;
}
// the view a camera belongs to, -1: none
int view_of(u32 camera) {
    const u32 n = std::min<u32>(mem_read16(CFG), MAX_VIEWS);
    for (u32 v = 0; v < n; v++)
        if (mem_read32(links() + v * 12 + 4) == camera) return (int)v;
    return -1;
}

void capture(bool on) {
    if (on == s_captured) return;
    s_captured = on;
    for (bool& h : s_held) h = false;
    plat_mouse_capture(on);
    if (!on) return;
    bool& told = netplay_active() ? s_told_online : s_told_offline;
    if (told) return;
    told = true;
    notice_show(netplay_active() ? "The mouse turns the camera and aims, the arrows set its height\n"
                                   "Esc lets go of the mouse, a click in the window takes it again"
                                 : "The mouse turns the camera and aims, the arrows set its height\nEsc pauses the game",
                6);
}

} // namespace

// ---------------------------------------------------------------- the platform layers
void aim_mouse_move(int dx, int dy) {
    if (!s_captured) return;
    s_dx += dx;
    s_dy += dy;
}
void aim_mouse_button(int m, bool down) {
    if (m < 0 || m > MI_FORWARD) return;
    if (down && !s_focus_seen) { s_swallow[m] = true; return; } // the click that brought the window up
    if (!down && s_swallow[m]) { s_swallow[m] = false; return; }
    if (s_captured) { s_held[m] = down; return; }
    if (down) s_released = false; // a battle: the click takes the mouse again, and presses nothing
    if (s_menu || !down) s_menu_held[m] = s_menu && down;
}
void aim_mouse_wheel(int notches) {
    for (int i = 0; i < std::abs(notches); i++) {
        if (s_captured) tap(bind_bit(g_settings.bind.mouse[notches > 0 ? MI_WHEEL_UP : MI_WHEEL_DOWN]));
        else if (s_menu) tap(notches > 0 ? PAD_UP : PAD_DOWN);
    }
}
void aim_mouse_escape() { s_escape = true; }
bool aim_menu_mouse() { return s_menu; }
bool aim_menu_left() { return s_menu && s_menu_held[MI_LEFT]; }
bool aim_mouse_captured() { return s_captured; }
bool aim_pause_menu() { return in_battle() && paused(); }

// ---------------------------------------------------------------- this machine's pads (poll_input)
void aim_input() {
    // the pause menu counts as the menus here: the cursor is free, the wheel and clicks pick
    const bool battle = in_battle() && !paused(), focus = plat_focused(), typing = online_menu_typing();
    s_focus_seen = focus;
    PadState& p0 = g_pads[0];

    // Esc: back in the menus, a pause offline (Start; again to go on), online it lets go of the mouse
    if (s_escape) {
        s_escape = false;
        if (typing || !focus) {
        } else if (paused()) {
            tap(mem_read32(PAUSE_PAGE) ? PAD_TRIANGLE : PAD_START); // a page behind the first: back to it
        } else if (battle) {
            if (!netplay_active()) tap(PAD_START);
            else if (s_captured) s_released = true;
        } else {
            tap(movie_showing() ? PAD_START : PAD_TRIANGLE); // a movie (the logos, the intro): skipped, as with Start
        }
    }
    capture(g_settings.mouse && battle && focus && !s_released && !typing && !hidden_run());
    s_menu = g_settings.mouse && !battle && focus && !typing && !hidden_run();
    if (!s_menu) for (bool& h : s_menu_held) h = false;
    if (!battle) s_released = false;

    if (s_captured) {
        for (int m = MI_LEFT; m <= MI_FORWARD; m++)
            if (s_held[m]) p0.buttons |= bind_bit(g_settings.bind.mouse[m]);
    } else if (s_menu) {
        // the left click: menu_mouse.cpp (it picks what it is on, elsewhere it is X; in a movie Start). The right
        // one goes back, in a movie (the logos, the intro) it skips it as Start does on a pad
        if (s_menu_held[MI_RIGHT] || s_menu_held[MI_BACK]) p0.buttons |= movie_showing() ? PAD_START : PAD_TRIANGLE;
    }
    if (s_tap_frames == 0 && s_tap_count) s_tap_frames = 6;
    if (s_tap_frames > 0) {
        if (s_tap_frames > 3 && focus) p0.buttons |= s_taps[0];
        if (--s_tap_frames == 0) {
            for (int i = 1; i < s_tap_count; i++) s_taps[i - 1] = s_taps[i];
            s_tap_count--;
        }
    }
    // the camera keys: in a battle below, in the menus the d-pad
    const bool keys = focus && !typing;
    auto held = [&](int a) { return keys && bind_key_held(a); };
    if (!battle) {
        static const u16 dpad[4] = {PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT};
        for (int a = BA_CAM_UP; a <= BA_CAM_RIGHT; a++) if (held(a)) p0.buttons |= dpad[a - BA_CAM_UP];
    }
    // the LANGUAGE screen of the European release takes only X: Enter (Start) picks there too
    if (!battle && (p0.buttons & PAD_START) && rec_loaded_overlays().find("LNG") != std::string::npos)
        p0.buttons = (u16)((p0.buttons & ~PAD_START) | PAD_CROSS);

    // the turn, the tilt and the aim, in the right stick: player 1 the mouse and the first controller, 2-4 their
    // controllers
    // the angle set (the camera keys move it, and camera_angle with it); free: the mouse and the sticks tilt from
    // there, until the battle ends (a pause keeps it)
    if (g_settings.camera_angle != s_angle_seen) {
        s_angle_seen = g_settings.camera_angle;
        s_angle = s_angle_seen * 4096.0 / 360.0;
    }
    if (battle && held(BA_CAM_UP) != held(BA_CAM_DOWN)) {
        s_angle = std::clamp(s_angle + (held(BA_CAM_UP) ? KEY_TILT : -KEY_TILT), (double)TILT_MIN, (double)TILT_MAX);
        g_settings.camera_angle = s_angle_seen = (int)std::lround(s_angle * 360.0 / 4096.0);
    }
    const double key_turn = battle && held(BA_CAM_LEFT) != held(BA_CAM_RIGHT) ? (held(BA_CAM_LEFT) ? -KEY_TURN : KEY_TURN) : 0;
    const double invert = g_settings.camera_invert_y ? -1.0 : 1.0;
    const double angle = s_angle - GAME_ANGLE;
    const bool free_tilt = g_settings.camera_tilt_free;
    for (int i = 0; i < 4; i++) {
        PadState& p = g_pads[i];
        double turn = 0, tilt = 0;
        bool aim = false;
        if (battle && p.connected && g_settings.camera_stick) {
            turn = stick_turn(p.rx);
            if (free_tilt) tilt = stick_turn(p.ry) * 0.6 * invert;
            aim = stick_pushed(p.rx) || stick_pushed(p.ry);
        }
        if (i == 0) turn += key_turn;
        if (i == 0 && s_captured) {
            const double k = MOUSE_UNITS * g_settings.mouse_sensitivity / 100.0;
            turn += s_dx * k;
            if (free_tilt) tilt += s_dy * k * invert;
            aim = true;
        }
        if (!battle) s_rest[i] = 0;
        if ((!battle && !paused()) || !free_tilt) s_tilt[i] = 0;
        s_tilt[i] = std::clamp(s_tilt[i] + tilt, TILT_MIN - s_angle, TILT_MAX - s_angle);
        turn += s_rest[i];
        const int v = encode(turn, TURN_FINE, TURN_STEP, 127);
        s_rest[i] = std::clamp(turn - decode(v, TURN_FINE, TURN_STEP), -600.0, 600.0);
        const int t = std::clamp((int)std::lround((angle + s_tilt[i]) / TILT_UNIT), -0x40, 0x3F);
        p.rx = (u8)(0x80 + v);
        p.ry = (u8)(((0x40 + t) << 1) | (aim ? 1 : 0));
    }
    s_dx = s_dy = 0;
}

// ---------------------------------------------------------------- every machine alike
void aim_reset() { s_stepped = false; s_step_frame = 0; }
void aim_match_step() { s_stepped = true; s_step_frame = g_dbg_frames; }

// after netplay_sync: every player's camera turns by what its pad says this frame and tilts to the angle it says,
// at once (its yaw, distance and height) and for good (what the camera's update adds to where it moves to)
void aim_frame() {
    if (!in_battle()) return;
    // the draw buffer: a frame that used much of it lifts every camera, until frames use less (draw_buffer.cpp)
    u32 used, room;
    prims_last_use(used, room);
    // test harness, TB_LIFT_TEST=n: the room taken as an n-th of it (the lift then comes into play)
    static const u32 room_div = hidden_run() && getenv("TB_LIFT_TEST") ? std::max(1, atoi(getenv("TB_LIFT_TEST"))) : 1;
    room /= room_div;
    s32 lift = (s32)mem_read32(LIFT);
    const u32 frames = mem_read32(LIFT_FRAMES);
    if (frames < LIFT_WAIT) mem_write32(LIFT_FRAMES, frames + 1);
    if (room && frames >= LIFT_WAIT) {
        const u32 part = (u32)((u64)used * 20 / room);
        if (part >= LIFT_HIGH) lift += LIFT_FAST;
        else if (part >= LIFT_UP) lift += LIFT_STEP;
        else if (part < LIFT_DOWN && lift > 0) lift -= LIFT_BACK;
        lift = std::clamp(lift, (s32)0, LIFT_MAX);
        if (lift != (s32)mem_read32(LIFT)) mem_write32(LIFT, (u32)lift);
        if (lift && !s_lift_told) {
            s_lift_told = true;
            plog("draw buffer: a frame used %u of %u bytes, the cameras go up a little (frame %llu)\n", used, room,
                 (unsigned long long)g_dbg_frames);
        }
    }
    View v[MAX_VIEWS];
    const int n = views(v);
    for (int i = 0; i < n; i++) {
        const PadState& p = g_pads[v[i].pad];
        const u32 cam = v[i].camera;
        if (const int d = decode_turn(p.rx)) {
            const u32 turn = TURNS + v[i].view * 4;
            mem_write32(turn, (mem_read32(turn) + (u32)d) & 0xFFFu);
            mem_write32(cam + 0x14, (mem_read32(cam + 0x14) + (u32)d) & 0xFFFu);
        }
        const u32 at = TILTS + v[i].view * 4;
        const s32 old = (s32)mem_read32(at), want = lifted(decode_tilt(p.ry), lift);
        if (want != old) {
            mem_write32(at, (u32)want);
            const s32 td = (s32)mem_read32(cam + 0x20), tu = -(s32)mem_read32(cam + 0x2C);
            const s32 cd = (s32)mem_read32(cam + 0x10), cu = -(s32)mem_read32(cam + 0x1C);
            if (td <= 0 || tu <= 0 || cd <= 0 || cu <= 0) continue;
            const s32 step = tilt_clamp(want, td, tu) - tilt_clamp(old, td, tu);
            if (!step) continue;
            s32 d2, u2;
            rotate(cd, cu, step, d2, u2);
            mem_write32(cam + 0x10, (u32)d2);
            mem_write32(cam + 0x1C, (u32)-u2);
        }
    }
}

u32 aim_camera_target(u32 camera, u32 yaw) {
    const int v = view_of(camera);
    if (v < 0) return yaw;
    const u32 t = mem_read32(TURNS + v * 4);
    return t ? (yaw + t) & 0xFFFu : yaw;
}

// the distance (which 0) or height (1) a camera moves to, with its player's tilt; value: what the game read
u32 aim_camera_tilt(u32 camera, int which, u32 value) {
    const int v = view_of(camera);
    if (v < 0) return value;
    const s32 t = (s32)mem_read32(TILTS + v * 4);
    if (!t) return value;
    const s32 d = (s32)mem_read32(camera + 0x20), u = -(s32)mem_read32(camera + 0x2C);
    if (d <= 0 || u <= 0) return value;
    s32 d2, u2;
    rotate(d, u, tilt_clamp(t, d, u), d2, u2);
    return which ? (u32)-u2 : (u32)d2;
}

void aim_cameras_reset() {
    for (u32 v = 0; v < MAX_VIEWS; v++) {
        mem_write32(TURNS + v * 4, 0);
        mem_write32(TILTS + v * 4, 0);
    }
    mem_write32(LIFT, 0);
    mem_write32(LIFT_FRAMES, 0);
    s_lift_told = false;
    prims_battle();
}

// a unit's step, after the game turned it (ENG 80053F6C's call, s1 = the unit): a player's buddy faces where its
// camera looks while its pad asks for it, unless it locks a target
void aim_unit(CPU* c) {
    if (!in_battle()) return;
    const u32 unit = c->r[17];
    View v[MAX_VIEWS];
    const int n = views(v);
    for (int i = 0; i < n; i++) {
        if (mem_read32(v[i].player) != unit) continue;
        const PadState& p = g_pads[v[i].pad];
        if (decode_aim(p.ry) && !(p.buttons & PAD_R1)) mem_write16(unit + 0x12, (u16)(mem_read32(v[i].camera + 0x14) & 0xFFF));
        return;
    }
}
