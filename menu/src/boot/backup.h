// What the menu leaves for the booter when the game is a backup: where the disc's image lies on the
// card or drive, for the d2x cIOS to read it from there. Left high in the second memory, which
// neither the IOS to come nor the booter has touched by then.
#pragma once
#include <gctypes.h>

namespace backup {

constexpr u32 kAt = 0x92000000, kMagic = 0x4D4E5742, kMostRuns = 20000;     // "MNWB"
constexpr u32 kUsb = 1, kSd = 2;                      // the devices as d2x numbers them

struct Run { u32 at, sector, count; };

// As d2x takes it (IOCTL_DI_FRAG_SET): the disc's length in sectors, then the runs.
struct List {
    u32 size, num, room;
    Run runs[kMostRuns];
};

struct Order {
    u32 magic;                                        // kMagic for a backup, anything else for a real disc
    u32 slot, device, spare[5];
    List list;
};

// Instead of an order: a program (.dol) to be run, which follows these words, and after it the words
// it is to be started with, if any: each ended by a nought, and one more nought at the end.
constexpr u32 kProgram = 0x4D4E5744;                  // "MNWD"
constexpr u32 kMostArgs = 1024;
// A channel unpacked on the SD card is run under the cIOS in `slot`, with the card's copy in the place
// of the console's memory; `slot` 0 for any other program.
struct Program { u32 magic, size, args, slot, title_high, title_low, spare[2]; };

}  // namespace backup
