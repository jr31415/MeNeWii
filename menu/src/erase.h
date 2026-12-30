// Erasing from the console's memory: what the Wii Menu takes away, in its order, and nothing else
// (wii-ipl, iplNandSDWorker.cpp and iplESMisc.cpp, checked against what the menu leaves behind).
#pragma once
#include "screen.h"

namespace mnw {

// The save data of a game or channel. A title of nothing but data goes altogether; of another, the
// contents of its data folder go, and the title itself only once no program is left in it; its
// downloads leave WiiConnect24's list.
bool erase_save(Shared& s, u64 id);
// Keeps the console's count of installed channels, and of those there is still room for, in step.
void count_channels(Shared& s, int delta);
// A channel moved to a card: its program and its spare copy. Its save data stays, and its ticket, with which the
// Wii Shop lets it be had again. Its downloads leave WiiConnect24's list too.
bool erase_channel(Shared& s, u64 id);

}  // namespace mnw
