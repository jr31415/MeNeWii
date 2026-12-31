// Channels for what has none of its own: GameCube games and homebrew apps. Their icon and banner are
// made here, in the console's own formats (a U8 archive of a layout and its textures). A GameCube
// game's are laid over the console's own screen and icon for a GameCube disc, with the icon of the
// game's save where the cube is. An app's are a plain white one in the Wii Menu's manner.
#pragma once
#include <string>

#include "titles.h"

namespace mnw {

struct Shared;
class Picture;
struct Save;

// A picture as a texture file has it: GX's tiles, in one of its formats.
struct Texels {
    int width = 0, height = 0;
    u32 format = 6;                                   // RGBA8; 5 is RGB5A3
    bool repeats = false;
    Bytes data;
};

struct Art {
    bool gamecube = false;
    std::string title;
    std::string maker;                                // under an app's title
    Texels picture;                                   // an app's icon.png, a disc's banner; may be empty
    std::vector<Texels> frames;                       // a save's animated icon, which then stands for the game
    Bytes order;                                      // ... which of them shows at each tick
};

// A folder's tile: its shape alone, over which the menu draws the icons of what is in it.
// The folder colours offered in its settings, as the menu's own buttons and icons are tinted: a
// darker shade for the edge and the underside, a lighter one for the lid and its shine.
struct FolderColor { u32 body, body_low, edge, edge_low; };
extern const std::vector<FolderColor> kFolderColors;
void make_folder_art(Channel& c, int color);

// Makes the icon and banner and leaves them in `c` (data, icon, banner).
void make_channel_art(const Art& art, Channel& c);

// The frames of a save's icon into `art`, made big enough not to blur. False: it has none.
bool save_icon(const Save& save, Art& art);

// A GameCube disc banner's picture (96x32, RGB5A3 tiles), its corners rounded off.
Texels disc_banner_picture(const u8* tiles);

// An app's icon.png. False if it is not a picture that can be shown.
bool png_texels(const Bytes& png, Texels& out);

// For a picture of one of these channels, once loaded: the console's screen put under a GameCube
// game's, and text made small enough for its place.
void dress_made(Shared& s, Picture& p, const Channel& c, bool banner);

}  // namespace mnw
