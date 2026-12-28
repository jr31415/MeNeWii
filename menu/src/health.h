// The health and safety notice that comes before everything else.
#pragma once
#include "screen.h"

namespace mnw {

class HealthScreen {
public:
    explicit HealthScreen(Shared& s);
    bool step();                                      // one frame; true once the picture is black again
    void draw(const Mtx& view = Mtx()) { play_.apply(); lyt_.draw(s_.proj, view); }
private:
    Shared& s_;
    Layout lyt_;
    const Anim *in_, *push_, *out_;
    Play play_;
    enum { kIn, kRead, kAsk, kOut } state_ = kIn;
    int wait_ = 0;
};

}  // namespace mnw
