// Start-up of the console's picture, for src/wii. Everything else is in gfx.h.
#pragma once

namespace mnw {
namespace gfx {
void gx_init(bool wide);                              // TV mode and GPU; the TV stays black
void gx_black(bool on);
void gx_set_picture(bool wide, int offset);           // 4:3 or 16:9, and moved sideways as IPL.DH has it
void gx_set_mode(bool progressive, bool rgb60);       // 480i or 480p; on a PAL console, 50 or 60 Hz
}  // namespace gfx
}  // namespace mnw
