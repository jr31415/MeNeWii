// The booter's side of the patcher: given the menu's order, it makes the disc the game is to see and
// leaves in memory what keeps it that way (resident.h).
#pragma once
#include "di.h"
#include "patch.h"

namespace patch {

// For a backup on the SD card: takes d2x's card device, which it gives out only before a partition is
// opened, so this is to be called first. False: it would not.
bool take_card();
// With the game's partition open. d2x: the card was taken with take_card(). False, with `why`.
bool prepare(di::Drive& drive, const u8* order, u32 order_size, bool d2x, const char*& why);
// One of the apploader's reads, from the disc the game is to see.
bool read(void* to, u32 len, u32 word);
// Once the program is in memory: the order's changes to it, and the part that stays, which is then
// tried. False, with `why`, if it cannot read what the game will ask it for.
bool finish(const char*& why);
// How fast, in KB a second, the part that stays read the card when tried, and how often it had to start
// the card over. 0 if the mods' files are too small to tell by.
u32 card_speed(u32& restarts);

}  // namespace patch
