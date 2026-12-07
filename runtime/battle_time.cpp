// battle_time.cpp - BATTLE SELECT's BATTLE LIMIT as a time of the players' choosing, 1 to 99 minutes.
//
// The game has three times there, SHORT, MEDIUM and LONG (the row's values 1-3), and for the battles other than
// Death Match three score limits after them (4-6). Its START turns a time into the battle's clock in ticks (SETTINGS
// +0x22; 5, 10 or 15 minutes at 30 ticks a second, 25 on the European disc), the battle counts it down in +0x20 and
// ends at 0 (SYS 80042868, once a tick), and the clock in the corner shows +0x20 (ENG 800A0958).
// Here the times are minutes: left and right on the row step a minute (MNU 800C9A84 / 800C9AE4, recomp.cpp patches),
// held they step on by themselves (800C9A6C, up to 1 or 99 and no further), the row shows "12:00" in place of SHORT
// (800C9EB4), and START sets the battle's ticks (800C9634). Both counts are s16, so a time over CAP ticks keeps the rest
// in this port's own count (CLOCK +8): while that is not used up the game's count stands still (the tick, an entry
// hook), and the clock shows both together (800A0CF8).
// Everything lives in emulated RAM and changes only with the players' buttons, so online every machine does the same.
#include "rec.h"
#include "region.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

const u32 SETTINGS = GA(0x8004B394u); // u32 +0x1C a story level (0 in a battle), s16 +0x20 the ticks left, +0x22 the battle's
                                      // ticks (-1: no time limit)
const u32 BS_TYPE = GAI(MNU, 0x800CD1D8u), BS_LIMIT = GAI(MNU, 0x800CF394u); // the battle (0 Death Match), BATTLE LIMIT
const u32 CLOCK = 0x8000D040u;  // the port's (free RAM): u16 +0 the minutes chosen (0: none yet), u32 +4 the battle's
                                // ticks (0: the game's own), u32 +8 the ticks beyond the game's count, +12 the row's words
                                // (8 bytes), u16 +20 the row's frames with left or right held, u16 +22 1 = this step is one
const int MIN_MINUTES = 1, MAX_MINUTES = 99;
const int HOLD_FIRST = 20, HOLD_EVERY = 5;   // held: the first step after so many of the row's frames (one a vblank),
const int HOLD_FAST = 100, HOLD_FAST_EVERY = 2; // then one every so many; held this long, faster
const u32 PAD_RIGHT_BIT = 0x20, PAD_LEFT_BIT = 0x80; // in the game's pad word: high half pressed now, low half held
const u32 CAP = 30000;          // the most ticks the game's count gets

u16 r16(u32 a) { u16 v; memcpy(&v, g_ram + (a & 0x1FFFFE), 2); return v; }
u32 r32(u32 a) { u32 v; memcpy(&v, g_ram + (a & 0x1FFFFC), 4); return v; }
void w16(u32 a, u16 v) { memcpy(g_ram + (a & 0x1FFFFE), &v, 2); }
void w32(u32 a, u32 v) { memcpy(g_ram + (a & 0x1FFFFC), &v, 4); }

u32 rate() { return g_rec_pal ? 25 : 30; } // the battle clock's ticks a second
bool is_time(s16 limit) { return limit >= 1 && limit <= 3; }

// the minutes the row shows: as chosen, else what the game's own value means (SHORT 5, MEDIUM 10, LONG 15)
int minutes() {
    const int m = r16(CLOCK);
    if (m >= MIN_MINUTES && m <= MAX_MINUTES) return m;
    const s16 limit = (s16)r16(BS_LIMIT);
    return is_time(limit) ? 5 * limit : 5;
}

// the game's own value goes with it (what it saves and opens BATTLE SELECT with): the nearest of its three
void set_minutes(int m) {
    w16(CLOCK, (u16)m);
    w16(BS_LIMIT, m <= 7 ? 1 : m <= 12 ? 2 : 3);
}

} // namespace

bool battle_time_step(int dir) {
    const s16 limit = (s16)r16(BS_LIMIT);
    const bool scores = (s16)r16(BS_TYPE) != 0; // the score limits after the times, as the game has them
    const bool held = r16(CLOCK + 22) != 0;
    w16(CLOCK + 22, 0);
    if (is_time(limit)) {
        int m = minutes() + dir;
        if (held) m = std::clamp(m, MIN_MINUTES, MAX_MINUTES);
        if (m > MAX_MINUTES) {
            if (scores) { w16(BS_LIMIT, 4); return true; }
            m = MIN_MINUTES;
        } else if (m < MIN_MINUTES) {
            if (scores) { w16(BS_LIMIT, 6); return true; }
            m = MAX_MINUTES;
        }
        set_minutes(m);
        return true;
    }
    if (scores && limit == 6 && dir > 0) { set_minutes(MIN_MINUTES); return true; }
    if (scores && limit == 4 && dir < 0) { set_minutes(MAX_MINUTES); return true; }
    return false; // between the score limits: the game's own step
}

int battle_time_hold(u32 pad) {
    const u32 pressed = pad >> 16, down = pad & 0xFFFF;
    const int dir = (down & PAD_RIGHT_BIT) ? 1 : (down & PAD_LEFT_BIT) ? -1 : 0;
    if (!dir || (pressed & (PAD_RIGHT_BIT | PAD_LEFT_BIT)) || !is_time((s16)r16(BS_LIMIT))) { w16(CLOCK + 20, 0); return 0; }
    const int n = r16(CLOCK + 20) + 1;
    w16(CLOCK + 20, (u16)std::min(n, 0x7FFF));
    if (n < HOLD_FIRST) return 0;
    if (n < HOLD_FAST ? (n - HOLD_FIRST) % HOLD_EVERY : (n - HOLD_FAST) % HOLD_FAST_EVERY) return 0;
    const int m = minutes();
    if ((dir > 0 && m >= MAX_MINUTES) || (dir < 0 && m <= MIN_MINUTES)) return 0; // at the end: it stays
    w16(CLOCK + 22, 1);
    return dir;
}

u32 battle_time_label(u32 text) {
    if (!is_time((s16)r16(BS_LIMIT))) return text;
    char b[8] = {};
    snprintf(b, sizeof b, "%d:00", minutes());
    memcpy(g_ram + ((CLOCK + 12) & 0x1FFFFF), b, sizeof b);
    return CLOCK + 12;
}

void battle_time_start() {
    if (!is_time((s16)r16(BS_LIMIT))) { w32(CLOCK + 4, 0); return; }
    const int m = minutes();
    const u32 ticks = (u32)m * 60 * rate();
    w16(CLOCK, (u16)m);
    w32(CLOCK + 4, ticks);
    w16(SETTINGS + 0x22, (u16)std::min(ticks, CAP));
}

void battle_time_begin() {
    const u32 ticks = r32(CLOCK + 4);
    const s16 limit = (s16)r16(SETTINGS + 0x22), left = (s16)r16(SETTINGS + 0x20);
    const bool ours = ticks > CAP && r32(SETTINGS + 0x1C) == 0 && limit == (s16)CAP && left == limit;
    w32(CLOCK + 8, ours ? ticks - CAP : 0);
}

bool battle_time_tick(CPU* c) {
    const u32 extra = r32(CLOCK + 8);
    if (!extra) return false;
    if ((s16)r16(SETTINGS + 0x20) <= 0) { w32(CLOCK + 8, 0); return false; }
    w32(CLOCK + 8, extra - 1);
    c->r[2] = 0; // not over
    return true;
}

u32 battle_time_shown(u32 ticks) {
    return (s32)ticks >= 0 ? ticks + r32(CLOCK + 8) : ticks;
}
