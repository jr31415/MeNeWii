#include "pin_gate.h"

#include "files.h"
#include "parental.h"

namespace mnw {

namespace {
constexpr int kShortNotice = 208;       // how long "Restrictions have been temporarily removed" stays
}

PinGate::PinGate(Shared& s) : s_(s), window_(s), keys_(s), said_(s) {}

bool PinGate::open(const std::string& pin) {
    pin_ = pin;
    right_ = quit_ = false;
    keys_.load();                                     // now, so that neither has the player waiting later
    said_.load();
    window_.open();
    return window_.active();
}

PinGate::Result PinGate::step(bool input) {
    const bool typing = keys_.active(), saying = said_.active();
    if (typing) {
        keys_.step(input);
        if (keys_.confirmed()) window_.set_pin(keys_.text());         // in its window as the keypad leaves
    }
    if (saying && said_.step(input)) {
        if (right_) window_.leave();
        else window_.clear();
    }
    switch (window_.step(input && !typing && !saying)) {
        case PinWindow::kField:
            keys_.open({"", s_.files.text(345), Parental::kPinDigits, true, false, true});   // always empty
            break;
        case PinWindow::kQuit: quit_ = true; break;
        case PinWindow::kOk:
            right_ = window_.pin() == pin_;
            if (right_) said_.notice(s_.files.text(329), kShortNotice);
            else said_.open(s_.files.text(331), s_.files.text(46));
            break;
        case PinWindow::kNone: break;
    }
    if (window_.active() || said_.active() || keys_.active()) return kAsking;
    return right_ && !quit_ ? kPassed : kQuit;
}

void PinGate::draw() {
    window_.draw();
    if (keys_.active()) keys_.draw();
    said_.draw();
}

}  // namespace mnw
