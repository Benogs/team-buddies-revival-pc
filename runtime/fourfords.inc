// fourfords.inc - Four Fords, the design of the generated battle level (level_gen: level_gen(k_fourfords_design,
// <entry 219>, <entry reader>, ...)). Our own data. The text after "map:" is the whole map, north first. Then its
// name and the camera of its loading picture (level_loading: words, LevelView eye, at, focal).
static const char k_fourfords_design[] = R"design(# Four Fords: the first level built from our own data (phase 3; dressed in phase 6). Donor (art, models, base
# compound): Quarry, 219; rocks and pines from The Running Lamb, 251.
# The whole map: row 0 = the north edge, the last column = the east edge. It is the same after a half turn (the
# north and south halves differ from the west and east ones). A character = 2 x 2 cells (1024 units).
#   #  rock (level 3)       2  plateau (level 2)     1  meadow (level 1)     .  ground (level 0)
#   ~  shallow water (type 3, walkable)              m  ford: dry red earth at water height
#   s  sand track (ground)  S  sand track (meadow)   f  flower bed (ground)  F  flower bed (meadow)
#   t  fruit tree (ground)  T  fruit tree (meadow)   p  pine (ground)        P  pine (meadow)
#   r  boulder (ground)     R  boulder (meadow)      k  boulder (plateau)
#   o  rock with a tunnel mouth on its face toward the ground next to it
#   B  base pad centre (the donor's house and flag pole go around it; that area must stay flat ground)
#   x  crate zone 0 (on the plateau)   y  crate zone 1   z  crate zone 2   g  goal point (all on ground)
#   Y  crate zone 1 on a ford          Z  crate zone 2 on a ford (crates drop on its flat bed)
# One level up or down is a walkable bank; two or more is a cliff (no unit goes there).
# Tunnels: the lookout's face toward the base (o) leads to the lookout in the opposite corner, an X across the map.
# Layout: two streams cross the map and meet at the flowered hill in the middle (pines on its edges, crates on top);
# each stream has a dry ford on both sides of the hill, with crates dropping on its bed. The north and south
# fords sit in a pond; a short channel runs near the west and east fords. From each base, straight sand tracks run
# to the two nearest fords and up to the orchard terrace in its corner (a knoll on it). A rock lookout stands beside
# each terrace, climbable from its two shoulders; a meadow ledge runs between it and the rim (pines and fruit trees
# on it); a small flowered mound sits by the stream. Nothing that
# units can reach touches the rim, not even at a corner (mkmap.py checks it). Plateau tops are green (Quarry's own
# -768 look is blue: it reads as water). The base's house and flag pole stand about 3.5 characters north-east of the
# pad (the donor's offsets), so that area stays open ground.
map:
###############~~###############
###1PP1111T1.p.~~ff.p..11111####
###1112##211...~~f.p.z.1T1T11###
##11112oo21p.zr~~.y..zsSS12T111#
#11T1.......t~~~~~~p..s..1T111P#
#1T2T.......t~smYs~...s.....11P#
#1111.........sZmssss.s.....221#
#1TS..........s~~1T.s.s.....o#1#
#11S..........s~~F1.s.s.....o#1#
#..ssssss..ssss~~...........221#
#.yy......B.f.r~~.g..B......11T#
#p....sss...f..~~.....s.....p11#
#.p.p.s..~..k11PPFFkffs...tt...#
#f.y..sT1~g.Fx2222x1..s.....z.p#
#ff.r.s1F~..F2222221.rsssss.r..#
~~~~~Ym~~~~~P22xx22P~~~~~Ym~~~~~
~~~~~mZ~~~~~P22xx22P~~~~~mZ~~~~~
#..r.sssssr.1222222F..~F1s.r.ff#
#p.z.....s..1x2222xF.g~1Ts..y.f#
#...tt...sffkFFPP11k..~..s.p.p.#
#11p.....s.....~~..f...sss....p#
#T11......B..g.~~r.f.B......yy.#
#122...........~~ssss..ssssss..#
#1#o.....s.s.1F~~s..........S11#
#1#o.....s.s.T1~~s..........ST1#
#122.....s.ssssmZs.........1111#
#P11.....s...~sYms~t.......T2T1#
#P111T1..s..p~~~~~~t.......1T11#
#111T21SSsz..y.~~rz.p12oo21111##
###11T1T1.z.p.f~~...112##2111###
####11111..p.ff~~.p.1T1111PP1###
###############~~###############
)design";
static const char* const k_fourfords_name[2] = {"FOUR", "FORDS"};
static const LevelView k_fourfords_view = {{3040, 6435, 1081}, {0, -512, 7600}, 879};   // over the north ford
