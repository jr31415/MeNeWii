// The Disc Channel's tile. With nothing to show, a disc turns on it. A disc that has been read puts
// the game's own picture there, or the GameCube's, and a disc slides out beside it. Times from
// recordings of the Wii Menu.
#pragma once
#include "screen.h"

namespace mnw {

class DiscTile {
public:
    explicit DiscTile(Shared& s);
    void show(std::shared_ptr<Picture> game);         // a Wii game's picture
    void show_gamecube();
    void clear();                                     // the disc is gone, or cannot be read
    void restart();                                   // as when the screen is set up
    void step();
    void draw(const Projection& p, const Mtx& m, float alpha);          // inside the tile
    void draw_beside(const Projection& p, const Mtx& m, float alpha);   // the disc that sticks out, over the sheet

private:
    int cover() const;                                // how much of the empty tile lies over the disc's picture, of 255

    std::shared_ptr<Picture> turning_, game_;
    Layout gc_, side_;
    const Anim *gc_loop_, *in_, *out_;
    bool gamecube_ = false, present_ = false;
    int t_ = 1000;                                    // frames since a disc came or went
    float gc_t_ = 0;
};

}  // namespace mnw
