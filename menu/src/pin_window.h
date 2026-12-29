// "Restricted by Parental Controls": the window that asks for the PIN, from the console's own
// layout/common/prntdlg.ash. A message, a field that is pressed to type the PIN, Quit and OK; OK is
// greyed until something has been typed. It rises and leaves as the other pop-ups do.
#pragma once
#include "screen.h"

namespace mnw {

class PinWindow {
public:
    enum Event { kNone, kField, kQuit, kOk };

    explicit PinWindow(Shared& s);
    void forget() { lyt_.reset(); }                  // the language has changed: loaded anew
    bool load();                                      // false: the console's files lack something
    void open();                                      // without a PIN in it
    bool active() const { return phase_ != kAway; }   // then it takes the input and is drawn over the screen
    Event step(bool input);                           // one frame: what was just pressed
    // What the keypad was confirmed with. However few figures, the field shows four asterisks;
    // nothing at all leaves what was there.
    void set_pin(const std::string& pin);
    const std::string& pin() const { return pin_; }
    // After OK it stays, pressed, under whatever is said about the PIN, until one of these.
    void clear();                                     // it was wrong: empty again
    void leave();                                     // it was right
    void draw();

private:
    enum Phase { kAway, kAsked, kComing, kUp, kQuitting, kWaiting, kGoing };
    enum { kA, kB, kC, kButtons };                    // Quit, OK, the field

    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    const Anim *in_ = nullptr, *out_ = nullptr, *grey_ = nullptr, *ungrey_ = nullptr, *words_ = nullptr;
    const Anim *over_[kButtons] = {}, *off_[kButtons] = {}, *press_[kButtons] = {};
    Play window_, ok_, field_, button_[kButtons];     // ok_: whether OK is greyed; field_: which words the field has
    Phase phase_ = kAway;
    int wait_ = 0;                                    // frames until it starts to come
    std::string pin_;
    bool on_[kButtons] = {};                          // a pointer is on it
};

}  // namespace mnw
