// The Disc Channel's own screens, in the place where other channels show their banner: with an
// empty drive, the discs the console takes and a request to insert one; for a disc it cannot read,
// the discs turning and then a question mark; for a GameCube disc, its logo.
#pragma once
#include "screen.h"

namespace mnw {

class DiscScreen {
public:
    explicit DiscScreen(Shared& s);
    // age: frames since the screen arrived, -1 before. watched: it was showing the empty drive when a disc
    // it cannot read was put in, so the request to insert one is there to fade.
    void draw(const Projection& p, DiscInfo::State state, int age, bool watched = false);
    static int lost_age();                            // the age at which a disc that cannot be read begins to be given up
    static const char* tune(DiscInfo::State state);   // heard once
    static int tune_age(DiscInfo::State state);       // ... this many frames after arriving

    // A disc taken out or put in with the screen up has an animation of its own, over what was there.
    // Out of a game's screen, out of the question mark, a disc being read, and one that has been read.
    enum Turn { kEmptied, kFromUnknown, kSpinning, kInserted };
    static int turn_length(Turn how);                 // frames until it is done with; spinning has no end of its own
    static bool turn_round(int frame);                // spinning: the discs are level, where the next animation can begin
    void draw_turn(const Projection& p, Turn how, int frame);

private:
    Layout lyt_, gc_;
    const Anim *start_, *spin_up_, *spin_, *lost_, *unknown_, *unknown_loop_, *gc_loop_, *turns_[4];
};

}  // namespace mnw
