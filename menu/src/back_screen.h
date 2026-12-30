// What the Wii Menu shows as it comes back, from a game or channel or after "Wii Menu" in the HOME
// Menu, in place of the health and safety notice: a page of empty channels that a wave of light
// crosses. Its layout is built into the menu's program, and is taken from there.
#pragma once
#include "screen.h"

namespace mnw {

class BackScreen {
public:
    explicit BackScreen(Shared& s);                   // throws if the console's program lacks it
    bool step(bool loaded);                           // one frame; true once over, and what comes next is loaded
    void draw();

private:
    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    const Anim* wave_ = nullptr;
    int t_ = 0, out_ = -1;                            // frames so far; the one the page began to fade out in
};

}  // namespace mnw
