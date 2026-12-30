// The booter's side of the patcher: given the menu's order, it makes the disc the game is to see and
// leaves in memory what keeps it that way (resident.h).
#pragma once
#include "di.h"
#include "patch.h"

namespace patch {

// With the game's partition open. d2x: the SD card is read through the custom IOS. False, with `why`.
bool prepare(di::Drive& drive, const u8* order, u32 order_size, bool d2x, const char*& why);
// One of the apploader's reads, from the disc the game is to see.
bool read(void* to, u32 len, u32 word);
// Once the program is in memory: the order's changes to it, and the part that stays, which is then
// tried. False, with `why`, if it cannot read what the game will ask it for.
bool finish(const char*& why);

}  // namespace patch
