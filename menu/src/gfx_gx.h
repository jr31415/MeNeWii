// Start-up of the console's picture, for src/wii. Everything else is in gfx.h.
#pragma once

namespace mnw {
namespace gfx {
void gx_init(bool wide);                              // TV mode and GPU; the TV stays black
void gx_black(bool on);
}  // namespace gfx
}  // namespace mnw
