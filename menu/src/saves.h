// The save data in internal memory, as Data Management lists it. Reading only.
// Which titles count, where their banners are and what the banner file holds follow the wii-ipl
// decompilation of the Wii Menu (see README, Credits).
#pragma once
#include "platform.h"

namespace mnw {

struct Save {
    u64 id = 0;
    std::string title, sub;                           // its two lines, UTF-8
    u32 flags = 0;                                    // of the banner file: 1 not to be copied, 0x10 icon plays to and fro
    u16 speed = 0;                                    // two bits an icon frame
    Bytes banner, icons;                              // RGB5A3 as stored: 192x64, then up to eight of 48x48
    u32 blocks = 0;                                   // as shown to the user: 128 KB each
    bool no_copy = false, no_move = false;            // its Copy and Move buttons are greyed
    bool broken = false;                              // no banner that can be read
};

// The titles that have save data, by type of title and then as the memory lists them.
std::vector<u64> list_saves(Nand& n);
Save load_save(Nand& n, u64 id);
// A banner file's titles, flags and pictures into s. False: it is not one.
bool parse_save_banner(View file, Save& s);
// "Blocks Open": what is left of the part of memory meant for games and channels. -1: unknown.
int free_blocks(Nand& n);

// Which of the icons shows at a tick: each frame lasts 4, 8 or 12, then they start over or run back.
struct IconClock {
    void start(u16 speed, u32 flags);
    void step();                                      // once a frame
    int frame() const;
    u16 speed = 0;
    bool to_and_fro = false;
    int tick = 0, dir = 0, total = 0, last = 0;
};

}  // namespace mnw
