// buddies.h - the game's own buddies on the launcher's Play page: the 3D model the game shows on its memory card
// screen (BUDDIES.DAT: BUDDY.LOD with its texture BUDDIEX.TIM, whose palettes are the nine team colours) and the
// game's crate (UNICRATE.TIM), read from the player's disc image when the launcher has one, drawn in software
// (lit, smoothed, with soft shadows on the ground) into a picture the window shows. Nothing of the game is in the
// launcher itself: without a disc there are no buddies.
#pragma once
#include "ui.h"
#include <cstdint>
#include <string>
#include <vector>

namespace buddies {
// the teams, as the palettes of BUDDIEX.TIM have them
enum Team { BLUE, BROWN, GREEN, GREY, ORANGE, PINK, PURPLE, RED, YELLOW, TEAMS };

// Reads the model and the crate from a disc image: bin = its data track file, start = where the image starts in
// that file (a one-file build's disc is inside the launcher). Slow on a slow drive: run it on a worker. Its result
// waits until take() (any thread may call load, take is the window's thread). false with err set: no buddies.
bool load(const std::wstring& bin, uint64_t start, std::string& err);
bool take();     // the window's thread: puts a model load() read in place; true if there was one
bool ready();    // a model is in place
void drop();     // none any more (the disc went away)

// one thing in a scene. Model units: a buddy stands 500 tall with its feet at y = 0; x right, y up, z towards
// the viewer; a crate is 400 along an edge (times size) with its bottom at y.
struct Thing {
    int kind = 0;            // 0 a buddy, 1 a crate
    float x = 0, y = 0, z = 0;
    float yaw = 0;           // radians about the up axis; 0 faces the viewer, more turns its face to the right
    float tilt = 0;          // radians, leaning to the right
    float size = 1;          // a crate's edge in 400s
    int team = YELLOW;
    float squash = 0;        // more is flatter and wider (0.1: a landing), less is taller
    float hands = 0;         // both hands raised by this many units (they float beside it)
    float wave = 0;          // 0..1: its left hand (on the right as it faces you) raised over its head
    float wiggle = 0;        // radians the raised hand turns about the shoulder
    bool blink = false;      // eyes shut
    float shadow = 0.6f;     // the darkness of its shadow on the surface under it (0: none)
    float ground = 0;        // the height of that surface
};

// the camera: it looks down at pitch radians; the scene point (left, bottom) - in the camera's plane - is r's
// bottom left corner, scale DIPs per unit
struct View {
    float left = 0, bottom = 0, scale = 0.1f, pitch = 0.2f;
};

// The scene drawn into r (no-op without a model). slot: a picture kept per caller, drawn again as it is while
// the scene, r and the screen's scale stay the same.
void draw(int slot, Rc r, const View& v, const std::vector<Thing>& things, float opacity = 1);
// where a buddy of the scene is on the screen (its body and hands, without a hop's height above it)
Rc bounds(Rc r, const View& v, const Thing& t);
} // namespace buddies
