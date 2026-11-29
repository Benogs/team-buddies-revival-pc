// level_gen.h - a battle level (the BIND of a BUDDIES.DAT level entry) built from a design text and a donor level,
// and its name in the menu.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

// The largest level file the game reads in place of Quarry's (entry 219): Quarry's size word in the DAT index.
const u32 LEVEL_GEN_LIMIT = 327192;

// design: the design text (fourfords.inc: a quarter of the map, turned 3 times); donor: the donor level's DAT entry
// (art, models, base compound, cell looks; Four Fords: entry 219); entry(n, out): DAT entry n's bytes, for the models
// imported from other levels (Four Fords: entry 251), false = not there. Pure: no file or disc access.
// Returns false with err set on bad or truncated input, a design that breaks a rule, or a level over LEVEL_GEN_LIMIT.
bool level_gen(const char* design, const std::vector<u8>& donor, bool (*entry)(u32 n, std::vector<u8>& out),
               std::vector<u8>& out, std::string& err);

// The map's name in BATTLE SELECT (Four Fords: "FOUR" over "FORDS"), from the letters of the game's own labels:
// vram = 1024 x 512 u16; sprites = the menu's sprite records 21, 23 and 29 (u16 CLUT, texture page, mode, u, v, w,
// h; their labels hold the letters, 23 is the base). out: 16 u16 CLUT (PSX 15-bit, 0 = transparent), then 48 rows of
// 36 u16 (144 4-bit texels). Integers only: the same texels on every machine. False with err set when the labels are
// not in VRAM.
bool level_label(const u16* vram, const u16 (*sprites)[7], std::vector<u16>& out, std::string& err);

// Four Fords' loading picture (the game shows Quarry's, which has Quarry's name in it): the map from above, north
// up, drawn from level (the built level, a BIND: its ground TIM and the .PND cells and heights) without the base
// pads, and FOUR over FORDS in the game's letters, from quarry, flog, doggie = BUDDIES.DAT entries 367, 375 and 380
// (the loading pictures of Quarrelsome Quarry, Flog Raw and Hot Doggie, 640 x 480 16-bit TIMs): O U R S from
// Quarry's name, F from Flog Raw's, D from Hot Doggie's. out: 640 x 480 u16, PSX 15-bit. Integers only. False with
// err set when the level or a picture is not the one expected.
bool level_loading(const std::vector<u8>& level, const std::vector<u8>& quarry, const std::vector<u8>& flog,
                   const std::vector<u8>& doggie, std::vector<u16>& out, std::string& err);
