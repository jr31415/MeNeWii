// The console's pop-up window, from its own layout/common/dlgwdw.ash: a message with two buttons over
// the darkened screen. It rises into place from below, and leaves upwards once a button has had its say.
#pragma once
#include "screen.h"

namespace mnw {

class Dialog {
public:
    explicit Dialog(Shared& s);
    bool load();                                      // false: the console's files lack something
    void open(const std::string& message, const std::string& left, const std::string& right);
    bool active() const { return phase_ != kAway; }   // then it takes the input and is drawn over the screen
    bool step(bool input);                            // one frame; true once it has gone again
    int chosen() const { return chosen_; }            // the button that sent it away: 0 the left one, 1 the right
    void draw();

private:
    enum Phase { kAway, kComing, kUp, kPressed, kGoing };

    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    const Anim *in_ = nullptr, *out_ = nullptr, *over_[2] = {}, *off_[2] = {}, *press_[2] = {};
    Play window_, button_[2];
    Phase phase_ = kAway;
    int chosen_ = -1;
    bool on_[2] = {};                                 // a pointer is on that button
};

}  // namespace mnw
