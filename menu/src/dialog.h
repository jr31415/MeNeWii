// The console's pop-up window, from its own layout/common/dlgwdw.ash: a message with two buttons over
// the darkened screen. It rises into place from below, and leaves upwards once a button has had its say.
// Without buttons it is a notice, which stays until whoever put it up takes it away.
#pragma once
#include "screen.h"

namespace mnw {

class Dialog {
public:
    explicit Dialog(Shared& s);
    bool load();                                      // false: the console's files lack something
    void open(const std::string& message, const std::string& left, const std::string& right);
    void notice(const std::string& message);
    void drop() { phase_ = kAway; }                   // gone at once
    bool active() const { return phase_ != kAway; }   // then it takes the input and is drawn over the screen
    bool step(bool input);                            // one frame; true once it has gone again
    int chosen() const { return chosen_; }            // the button that sent it away: 0 the left one, 1 the right
    void draw();

private:
    enum Phase { kAway, kComing, kUp, kPressed, kGoing, kNotice };

    Shared& s_;
    std::unique_ptr<Layout> lyt_, plain_;             // with two buttons, and with none
    const Anim *plain_in_ = nullptr, *in_ = nullptr, *out_ = nullptr, *over_[2] = {}, *off_[2] = {}, *press_[2] = {};
    Play window_, button_[2];
    Phase phase_ = kAway;
    int chosen_ = -1;
    bool on_[2] = {};                                 // a pointer is on that button
};

}  // namespace mnw
