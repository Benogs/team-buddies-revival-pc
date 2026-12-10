// draw_buffer.cpp - the game's primitive buffer: one of twice the size for every frame.
//
// The game builds a frame's primitives (polygons, sprites, its draw packets) in a heap block PRIMS of two buffers (SYS
// 8003C9CC: 2 x size, in a match 2 x 0x238C0) and never checks the end. On the PlayStation one frame is built while
// the GPU draws the other's. The original's fixed camera never filled a buffer; a lower camera angle shows more of
// the map (aim.cpp, camera_angle), and a frame that built more than a buffer holds wrote over what the heap put
// behind PRIMS: the level's models (blocks MODELREF). The next frames then drew a model through a garbage pointer
// (ENG 80096BB0 read from unmapped memory, then the scratchpad stack ran over) and the picture froze.
//
// Here the GPU has drawn a frame's list when DrawOTag returns (sched.cpp: the DMA runs at once), so the second
// buffer is free: every frame starts at the first (recomp.cpp, the patch of SYS 8003BE9C) and has both, twice the
// room. Should a frame still use much of that (online every machine builds every player's view, full screen), the
// cameras go up a little (aim.cpp: aim_frame, from prims_last_use) until frames use less again. prims_check (DrawOTag,
// the frame's list linked) logs a frame that still went over, and with TB_PRIM_PEAK=1 every new peak (test harness).
#include "psx.h"
#include "region.h"
#include <cstdlib>
#include <cstring>

extern u64 g_dbg_frames;

namespace {

const u32 DRAW_BUF = GA(0x80042F50u);   // -> the frame's record: +0 the next free primitive
const u32 PRIM_BASE = GA(0x80042F54u);  // the block's start: every frame's first primitive
const u32 PRIM_SIZE = GA(0x80046B50u);  // the size of one of the game's two buffers

inline u32 rd32(u32 a) { u32 v; memcpy(&v, g_ram + (a & 0x1FFFFC), 4); return v; }

u32 s_peak;           // the most a frame built since the buffers were set up
u32 s_room_seen;      // the room they were set up with (other room: a new peak)
int s_over_logged;

} // namespace

// the bytes the frame being built used so far, and the room it has (0, 0: no buffers)
void prims_use(u32& used, u32& room) {
    used = room = 0;
    const u32 base = rd32(PRIM_BASE) & 0x1FFFFF, size = rd32(PRIM_SIZE), rec = rd32(DRAW_BUF);
    if (!size || size > 0x100000 || (rec & 0x1FFFFF) == 0) return;
    const u32 next = rd32(rec) & 0x1FFFFF;
    if (next < base || next - base > 0x200000) return;
    used = next - base;
    room = 2 * size;
}

// the last frame the game finished: the record it is not building in now (the two follow PRIM_SIZE, 124 bytes apart)
void prims_last_use(u32& used, u32& room) {
    used = room = 0;
    const u32 base = rd32(PRIM_BASE) & 0x1FFFFF, size = rd32(PRIM_SIZE), cur = rd32(DRAW_BUF) & 0x1FFFFF;
    const u32 rec0 = (PRIM_SIZE + 4) & 0x1FFFFF, rec1 = rec0 + 124;
    if (!size || size > 0x100000 || (cur != rec0 && cur != rec1)) return;
    const u32 next = rd32(cur == rec0 ? rec1 : rec0) & 0x1FFFFF;
    if (next < base || next - base > 4 * size) return;
    used = next - base;
    room = 2 * size;
}

// a battle sets its cameras up (aim_cameras_reset): its peak starts anew (the loading before it can leave the second
// record where the game set the buffers up, a buffer's size in)
void prims_battle() { s_peak = 0; }

void prims_check() {
    u32 used, room;
    prims_use(used, room);
    if (!room) return;
    if (room != s_room_seen) { s_room_seen = room; s_peak = 0; }
    if (used > s_peak) {
        s_peak = used;
        static const bool peaks = getenv("TB_PRIM_PEAK") != nullptr;
        if (peaks) plog("draw buffer: peak %u of %u bytes (frame %llu)\n", used, room, (unsigned long long)g_dbg_frames);
    }
    if (used > room && s_over_logged < 10) {
        s_over_logged++;
        plog("draw buffer: frame %llu built %u bytes, %u more than there is room for\n", (unsigned long long)g_dbg_frames,
             used, used - room);
    }
}
