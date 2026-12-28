// The Disc Channel's own screen, in the place where other channels show their banner: with an
// empty drive, the discs the console takes and a request to insert one.
#pragma once
#include "screen.h"

namespace mnw {

class DiscScreen {
public:
    explicit DiscScreen(Shared& s);
    void draw(const Projection& p, int age);          // age: frames since the screen arrived, -1 before
private:
    Layout lyt_;
    const Anim* start_;
};

}  // namespace mnw
