// Erasing from the console's memory: what the Wii Menu takes away, in its order, and nothing else
// (wii-ipl, iplNandSDWorker.cpp and iplESMisc.cpp, checked against what the menu leaves behind).
#pragma once
#include "screen.h"

namespace mnw {

// The save data of a game or channel. A title of nothing but data goes altogether; of another, the
// contents of its data folder go, and the title itself only once no program is left in it.
bool erase_save(Shared& s, u64 id);
// A channel: its program and its spare copy. Its save data stays, and its ticket, with which the
// Wii Shop lets it be had again.
bool erase_channel(Shared& s, u64 id);

}  // namespace mnw
