// Finds the installed channels and loads what they show on screen.
#pragma once
#include "layout.h"
#include "platform.h"

namespace mnw {

struct Channel {
    u64 id = 0;
    std::string code;                                 // "HAGE"
    std::string name, line2;                          // in the console's language when the channel has it
    std::string path;                                 // file with icon, banner and sound
    struct Part { u32 off = 0, len = 0; } icon, banner, sound;
};

// Content `index` of an installed title, following contents shared between titles. "" if absent.
std::string content_path(Nand& n, const std::string& title_dir, u32 index);

std::vector<Channel> find_channels(Nand& n, int language);
std::vector<u64> console_order(Nand& n);              // channel order last used by the Wii Menu; empty if unknown
void sort_channels(std::vector<Channel>& c, const std::vector<u64>& order);               // unknown channels go last

Bytes load_part(Nand& n, const Channel& c, const Channel::Part& p);                        // unwrapped: an archive, or audio
std::shared_ptr<SysFont> load_console_font(Nand& n, const std::string& name);              // "wbf1.brfna"; null if not found

}  // namespace mnw
