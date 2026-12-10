// coop.cpp - the story for two, online: in a session of two players the second one steers buddies of the first
// player's team. Player 1 picks SINGLE on HOME (online_menu.cpp: the flow stops there for two) and plays the story
// as always, with the host's memory cards; in its levels both play, each machine showing its own player's view full
// screen (online_view.cpp, as in a battle). Everything here follows from emulated memory and the session alone, so
// every machine does the same (netplay.cpp PROTO 20). Offline nothing changes.
//
// The game binds players to teams by number: player n steers the first unit of team n (ENG 8006E444, the level's
// units), and a player may only switch to units of a team whose owner (+52) is n (ENG 8009DEC0, the switch). A story
// level with two players would make team 2 the second player's, against the first. With g_coop on (a story level,
// set at the match setup, ENG 800A1FD4) the setup makes two views and two human players as two-player battles have
// them, and the recompiled code (recomp.cpp: k_patches) changes so:
//   8006E444  the level's units: only player 1 is bound (team 1's first unit); team 2 stays the computer's
//   8009DEC0  the switch: player 2 may take units of team 1; neither player takes the other's unit (+612 set);
//             with no unit a player gets the first free unit of team 1; player 2 does not become the team's
//             leader (+28: the first player's unit stays the one the team's buddies follow)
// The first steps of a co-op battle: player 2 asks for a unit (the switch's request, +16). If team 1 has none free,
// a crate with a buddy opens next to the first player's buddy, once, so both have one from the start. Later, when
// player 2's buddy dies, the switch gives player 2 the next free one, or none until there is one.
//   player, 316 bytes: +0 the unit it steers, +12 u16 its view, +14 u16 its pad (port * 4 + multitap slot),
//                      +16 a switch is asked for, +20 steps until the next switch
//   team, 228 bytes: +28 its leader (the unit a player steers), +52 the player it belongs to, +56 its units
//                    (6 places), +88 the first place in its list, +92 -> the next place of each (u16, FFFF: end)
//   unit, 932 bytes: +264 flags (0x300: not to be switched to), +612 -> the player steering it, +792 -> its team
//
// The match runner's return (SYS 80039C64) makes the game one player's again for the menus.
// Test harness (hidden runs, no session): TB_COOP=1 plays the story's levels for two on one machine, on a split screen
// (TB_COOP_SPLIT=1..3, player 2's pad: TB_INPUT2); TB_COOP_CRATES=n opens n more crates with buddies at the start.
#include "rec.h"
#include "region.h"
#include "psx.h"
#include "platform_common.h"
#include "settings.h"
#include <cstdlib>
#include <cstring>

extern u64 g_dbg_frames;

bool g_coop; // this match is a co-op story level (from its setup until the next)

namespace {

const u32 CFG = GA(0x8004B394u);   // u16 +0 views, +2 human players, +6 level, u32 +8 split, +20 training, +28 the story
const u32 PLAYERS = GA(0x800BA764u), PLAYER_SIZE = 316;
const u32 TEAMS = GA(0x800BAC58u);
const u32 ITEMS = GA(0x800BC328u), ITEM_LIST = GA(0x800BC32Cu);   // the level's kinds of crates: 24 bytes each, +4 3: a buddy
const u32 OPEN_CRATE = GA(0x800704B4u);   // (item, unit, unit + 8): a crate of that kind opens next to the unit
const u32 P2 = PLAYERS + PLAYER_SIZE;

bool test_on() { static const bool v = getenv("TB_COOP") && *getenv("TB_COOP") == '1'; return v; }

u32 s_steps;      // steps of this co-op battle so far
bool s_crate;     // the extra buddy's crate is open
u32 s_last_unit;  // player 2's unit at the last step (for the log)

bool ram(u32 a) { return a >= 0x80000000u && a < 0x80200000u; }

// calls f for each unit in a team's list, until it returns true; returns that unit (0: none)
template <class F> u32 each_unit(u32 team, F f) {
    const u32 next = mem_read32(team + 92);
    u32 idx = mem_read32(team + 88);
    for (int n = 0; idx < 6 && n < 8; n++) {
        const u32 u = mem_read32(team + 56 + idx * 4);
        if (ram(u) && f(u)) return u;
        if (!ram(next | 0x80000000u)) break;   // kept as a physical address
        idx = mem_read16(next + idx * 2);
    }
    return 0;
}

// the first unit of a team that no other player steers and the switch may take; 0: none
u32 free_unit(u32 team, u32 player) {
    return each_unit(team, [&](u32 u) {
        const u32 who = mem_read32(u + 612);
        return (who == 0 || who == player) && !(mem_read32(u + 264) & 0x300u);
    });
}

// the unit after u in its team's list, from the end back to the first (as ENG 80076B78); u if it is not in it
u32 next_unit(u32 team, u32 u) {
    const u32 next = mem_read32(team + 92) | 0x80000000u, first = mem_read32(team + 88);
    u32 idx = first;
    for (int n = 0; idx < 6 && n < 8; n++) {
        if (mem_read32(team + 56 + idx * 4) == u) {
            u32 k = ram(next) ? mem_read16(next + idx * 2) : 0xFFFFu;
            if (k >= 6) k = first;
            return k < 6 ? mem_read32(team + 56 + k * 4) : u;
        }
        if (!ram(next)) break;
        idx = mem_read16(next + idx * 2);
    }
    return u;
}

u32 units_in(u32 team) {
    u32 n = 0;
    each_unit(team, [&](u32) { n++; return false; });
    return n;
}

// a crate with a buddy opens next to the first player's buddy (the game's own, as a crate stack opens one)
void open_crate(CPU* c) {
    const u32 leader = mem_read32(PLAYERS), items = mem_read32(ITEMS), item = mem_read32(ITEM_LIST) | 0x80000000u; // kept as a physical address
    if (!ram(leader) || !ram(item)) { plog("coop: no crate (leader %08X, crates %08X)\n", leader, item); return; }
    u32 k = 0;
    while (k < items && mem_read32(item + k * 24 + 4) != 3) k++;
    RecFn open = rec_lookup(OPEN_CRATE);
    if (k == items || !open) { plog("coop: no crate with a buddy in this level\n"); return; }
    const CPU keep = *c;
    c->r[4] = item + k * 24; c->r[5] = leader; c->r[6] = leader + 8;
    c->r[29] -= 64;
    open(c);
    *c = keep;
    plog("coop: a crate with a buddy for player 2 (frame %llu)\n", (unsigned long long)g_dbg_frames);
}

} // namespace

// soft reset (a session starting or ending), and every match's setup
void coop_reset() {
    g_coop = false;
    s_steps = 0;
    s_crate = false;
    s_last_unit = 0;
}

// ENG 800A1FD4, the match's setup: a story level for one becomes one for two (in a session of two players)
void coop_setup(CPU*) {
    coop_reset();
    int players = 0;
    while (players < 6 && g_pads[players].connected) players++;
    const bool online = netplay_active() && !g_six && players == 2;
    if (!online && !(hidden_run() && test_on() && !netplay_active())) return;
    if (mem_read16(CFG + 2) != 1 || mem_read32(CFG + 28) == 0 || mem_read32(CFG + 20) != 0) return;
    static const u32 split = getenv("TB_COOP_SPLIT") ? (u32)atoi(getenv("TB_COOP_SPLIT")) : 1;
    mem_write16(CFG, 2);
    mem_write16(CFG + 2, 2);
    // online every machine shows its own player's view, full screen (online_view.cpp): the views are made that way
    mem_write32(CFG + 8, online ? 0u : split >= 1 && split <= 3 ? split : 1);
    mem_write16(P2 + 14, g_settings.multitap ? 1 : 4);   // player 2's pad: the second port, or the multitap's slot B
    g_coop = true;
    plog("coop: story level %u for two players\n", mem_read16(CFG + 6));
}

// SYS 80039C64 returns, the match is over: the menus are one player's again (the setup makes the next level one for
// two again)
void coop_match_end(CPU*) {
    if (!g_coop) return;
    g_coop = false;
    mem_write16(CFG, 1);
    mem_write16(CFG + 2, 1);
    mem_write32(CFG + 8, 0);
    mem_write16(P2 + 14, 0);
    plog("coop: the level is over, one player again (frame %llu)\n", (unsigned long long)g_dbg_frames);
}

// ENG 8006E444, the level's units: how many teams' first units are players' (the views, the humans)
u32 coop_one(u32 n) { return g_coop ? 1u : n; }

// ENG 8009DEC0, the switch of player pl (its struct): unit u's flags & 0x300 (v; the switch skips a unit with any),
// or 1 when another player steers it
u32 coop_taken(u32 v, u32 u, u32 pl) {
    if (v || !g_coop || !ram(u)) return v;
    const u32 who = mem_read32(u + 612);
    return who == 0 || who == pl ? 0u : 1u;
}
// ... with no unit: the game's pick (the first unit of the player's team), in co-op the first free unit of team 1
u32 coop_first(u32 v, u32 idx) { return g_coop ? free_unit(TEAMS, PLAYERS + idx * PLAYER_SIZE) : v; }
// ... the player the unit's team belongs to (the switch goes on if it is this one): team 1's are player 2's too
u32 coop_owner(u32 owner, u32 idx) { return g_coop && idx == 1 && owner == 0 ? idx : owner; }
// ENG 8009DB9C, a player's unit (dying) dies: the game gives the player the next unit of its team (v); in co-op the next
// one that the other player does not steer. dying: none, the player waits for one (coop_step)
u32 coop_next(u32 v, u32 dying, u32 idx) {
    if (!g_coop || !ram(dying)) return v;
    const u32 player = PLAYERS + idx * PLAYER_SIZE, team = mem_read32(dying + 792);
    u32 u = v;
    for (int n = 0; n < 8 && ram(u) && u != dying; n++) {
        const u32 who = mem_read32(u + 612);
        if (who == 0 || who == player) return u;
        u = ram(team) ? next_unit(team, u) : dying;
    }
    return dying;
}
// ... and whether the unit becomes its team's leader
bool coop_leads(u32 idx) { return !g_coop || idx == 0; }

// a step of the match loop
void coop_step(CPU* c) {
    if (!g_coop) return;
    s_steps++;
    const u32 u = mem_read32(P2), u1 = mem_read32(PLAYERS);
    static u32 s_last_u1;
    if ((u != s_last_unit || u1 != s_last_u1) && g_settings.log_level >= 2) { // log_level 2: who steers which unit
        s_last_unit = u;
        s_last_u1 = u1;
        plog("coop: player 1 steers %08X (+612 %08X), player 2 %08X (+612 %08X); team 1 has %u units (frame %llu)\n", u1,
             ram(u1) ? mem_read32(u1 + 612) : 0, u, ram(u) ? mem_read32(u + 612) : 0, units_in(TEAMS),
             (unsigned long long)g_dbg_frames);
    }
    if (s_steps < 4) return;   // the level's own first steps
    // the extra buddy: once, at the start, when team 1 has none for player 2
    if (!s_crate && s_steps < 400 && !(ram(u) && mem_read32(u + 612) == P2) && !free_unit(TEAMS, P2)) {
        s_crate = true;
        open_crate(c);
    }
    // test harness, TB_COOP_CRATES=n: n more crates with buddies at the start (switching between buddies)
    static const u32 more = hidden_run() && getenv("TB_COOP_CRATES") ? (u32)atoi(getenv("TB_COOP_CRATES")) : 0;
    if (s_steps >= 20 && s_steps < 20 + more * 20 && s_steps % 20 == 0) open_crate(c);
    // a player without a unit (the start, or its buddy died with none free then) asks the switch for a free one
    for (u32 i = 0; i < 2; i++) {
        const u32 p = PLAYERS + i * PLAYER_SIZE, pu = mem_read32(p);
        if (ram(pu) && mem_read32(pu + 612) == p) continue;
        if (!free_unit(TEAMS, p) || mem_read32(p + 16) || mem_read32(p + 20)) continue;
        if (pu) mem_write32(p, 0);   // a unit that is not this player's (any more): the switch then picks a free one
        mem_write32(p + 16, 1);      // the switch's request
    }
}
