// region.h - the release of the game the code was recompiled from (generated/rec_table.cpp, rec_addr.h).
//
// The runtime names the game's code and data by their addresses in the USA release (SLUS-00869). GA(a) is that
// address in the release being built: the same for the USA disc, moved for another one (recomp writes
// generated/rec_addr.h from recomp/region_*.inc, which tools/region/gen_region.py makes). An address missing there
// stops the build. GAI(img, a) is the same; img names the overlay for an address in the area the overlays share
// (MNU, GAME, ROT, MPLR from 800C1D4C), so that gen_region.py looks it up in the right one.
#pragma once
#include "rec_addr.h"

#define GA(a) (RecAddr<(a)>::value)
#define GAI(img, a) GA(a)

extern const char g_rec_boot[];   // the executable SYSTEM.CNF boots: "SLUS_008.69", "SCES_019.23"
extern const bool g_rec_pal;      // a PAL release: 50 Hz, 314 lines a frame
extern const char g_rec_serial[]; // "SLUS-00869", "SCES-01923" (the saves' folder)
extern const char g_rec_title[];  // "Team Buddies (USA)", "Team Buddies (Europe)"
