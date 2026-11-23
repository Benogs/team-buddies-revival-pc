// ui_backend.h - what a drawing backend (ui_d2d.cpp on Windows, linux/ui_soft.cpp on Linux) shares with the
// widgets in ui.cpp: the frame's timing and whether another frame is needed.
#pragma once
#include "ui.h"

namespace ui::detail {
// begin_frame: dt in seconds since the last frame; snap = drawing a test snapshot (no window, animations jump)
void frame_start(double dt, bool snap);
// end_frame: input of this frame used up; true while something animates or asked to be drawn again
bool frame_finish();
} // namespace ui::detail
