// Parental Controls at the start of a title: the window that asks for the PIN, its number pad, and
// what is said about what was typed.
#pragma once
#include "dialog.h"
#include "keyboard.h"
#include "pin_window.h"

namespace mnw {

class PinGate {
public:
    enum Result { kAsking, kPassed, kQuit };

    explicit PinGate(Shared& s);
    bool open(const std::string& pin);                // false: the console's files lack something
    Result step(bool input);                          // one frame; kAsking until it has all gone
    void draw();

private:
    Shared& s_;
    PinWindow window_;
    Keyboard keys_;
    Dialog said_;
    std::string pin_;                                 // the console's
    bool right_ = false, quit_ = false;
};

}  // namespace mnw
