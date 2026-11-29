// fourfords.inc - Four Fords, the design of the generated battle level (level_gen: level_gen(k_fourfords_design,
// <entry 219>, <entry reader>, ...)). Our own data. The text after "quarter:" is the map's north-east quarter.
static const char k_fourfords_design[] = R"design(# Four Fords: the first level built from our own data (phase 3; dressed in phase 6). Donor (art, models, base
# compound): Quarry, 219; rocks and pines from The Running Lamb, 251.
# The map is 4-fold symmetric: this is the north-east quarter, turned 3 times. Row 0 = the north edge, the last
# column = the east edge, the bottom-left corner = the middle of the map. A character = 2 x 2 cells (1024 units).
#   #  rock (level 3)       2  plateau (level 2)     1  meadow (level 1)     .  ground (level 0)
#   ~  shallow water (type 3, walkable)              m  ford: dry red earth at water height
#   s  sand track (ground)  S  sand track (meadow)   f  flower bed (ground)  F  flower bed (meadow)
#   t  fruit tree (ground)  T  fruit tree (meadow)   p  pine (ground)        P  pine (meadow)
#   r  boulder (ground)     R  boulder (meadow)      k  boulder (plateau)
#   B  base pad centre (the donor's house and flag pole go around it; that area must stay flat ground)
#   x  crate zone 0 (on the plateau)   y  crate zone 1   z  crate zone 2   g  goal point (all on ground)
# One level up or down is a walkable bank; two or more is a cliff (no unit goes there).
# Layout: the two streams (west and south edges) meet at the flowered hill in the middle; each has a dry ford, and
# straight sand tracks run from the base to both fords and up to the orchard terrace in the north-east corner (a
# knoll on it). A rock lookout stands in the east, climbable from its north and south shoulders; a meadow ledge runs
# between it and the rim (pines and fruit trees on it); a small flowered mound sits by the west stream. Nothing that
# units can reach touches the rim, not even at a corner (mkmap.py checks it). Plateau tops are green (Quarry's own
# -768 look is blue: it reads as water). The base's house and flag pole stand about 3.5 characters north-east of the
# pad (the donor's offsets), so that area stays open ground.
quarter:
~###############
~ff.p..11111####
~f.p...1T1T11###
~.y...sSS12T111#
~r.p..s..1T111P#
m.....s.....11P#
mssss.s.....221#
~1T.s.s.....##1#
~F1.s.s.....##1#
~...........221#
~.g..B......11T#
~.....s.....p11#
1FF1ffs...tt...#
2221..s.....z.p#
2221.rsssss.r..#
x221~~~~~mm~~~~~
)design";
