// Finds the installed channels and loads what they show on screen.
#pragma once
#include <functional>

#include "layout.h"
#include "platform.h"

namespace mnw {

struct Channel {
    u64 id = 0;
    std::string code;                                 // "HAGE"
    std::string name, line2;                          // in the console's language when the channel has it
    std::string path;                                 // file with icon, banner and sound
    std::shared_ptr<const Bytes> data;                // that file, when it is not in internal memory (a disc's)
    std::function<std::shared_ptr<const Bytes>()> load;           // ... or how to get it, when it is too big to keep
    std::shared_ptr<const Bytes> icon_data;           // the icon's part alone, when it is kept by itself
    struct Part { u32 off = 0, len = 0; } icon, banner, sound;
    std::array<u8, 16> ratings{};                     // the age ratings, one for each board
    bool temporary = false;                           // the SD Card Menu's copy (temporary_title)
    std::string key;                                  // what the menu's record knows it by (title_key)
    bool startable = true;
};

// The names and the places of the parts, from the start of a channel's file or of a disc's opening.bnr.
bool parse_banner(View d, int language, Channel& c);

// The names alone, from the "IMET" block at `imet`; false if it is not there or has none.
bool banner_names(View d, size_t imet, int language, Channel& c);

// Content `index` of an installed title, following contents shared between titles. "" if absent.
std::string content_path(Nand& n, const std::string& title_dir, u32 index);

// Hands the Wii Menu's own program files (there are things kept only there) to `found` until it says it
// has what it came for; false if none did.
bool search_menu_programs(Nand& n, const std::function<bool(const Bytes&)>& found);

// A channel started from the SD Card Menu is run from a copy in the console's memory. The settings file
// remembers which title that is (IPL.TID): the menu leaves it out of its places, and Data Management
// lists it as "SD Card Menu Data". 0: there is none.
u64 temporary_title(Nand& n);
std::vector<Channel> find_channels(Nand& n, int language);
// The games, channels and saves there are (types 00010000, 1, 4, 6 and 7), in the order the menu has them.
std::vector<u64> user_titles(Nand& n);
// Titles whose code starts with a mark instead of a letter or digit are nothing but data.
bool data_only_title(u64 id);
// The channels Data Management lists (the ones the user added), by type of title and then as the memory
// lists them; one of them, with false if it has neither picture nor name; and what it takes up, as shown
// to the user (128 KB each).
std::vector<u64> list_user_channels(Nand& n);
bool load_channel(Nand& n, u64 id, int language, Channel& c);
u32 channel_blocks(Nand& n, u64 id);
// A channel's key in the menu's record, the Disc Channel's, and whether a title's program is all there.
std::string title_key(u64 id);
extern const char* const kDiscKey;
bool title_installed(Nand& n, u64 id);
// What the menu shows in each of its places: an index into `c`, or one of these.
constexpr int kNoChannel = -1, kDiscDrive = -2;
// As the Wii Menu arranges them: the disc drive and each channel where `wanted` has its key; channels
// it has not seen yet take the first free places.
std::vector<int> arrange(const std::vector<std::string>& wanted, const std::vector<Channel>& c, int places);
extern const char* const kMenuRecord;              // the Wii Menu's record of its places, which is only read

Bytes load_part(Nand& n, const Channel& c, const Channel::Part& p);                        // unwrapped: an archive, or audio
// The jingle of the stand-in Forecast or News Channel that the first menus came with, from its banner:
// what an app's channel is heard with. Empty on a console that has neither.
Bytes stub_jingle(Nand& n);
Bytes load_shared_file(Nand& n, const std::string& name);                                 // one the Wii Menu shares with channels; empty if not found
std::shared_ptr<SysFont> load_console_font(Nand& n, const std::string& name);              // "wbf1.brfna"; null if not found

}  // namespace mnw
