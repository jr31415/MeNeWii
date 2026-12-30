// The window over a memo's keys that asks which language's dictionary to use
// (fs_prdicSelWidw_a in sofkeybd.ash).
#pragma once
#include "screen.h"

namespace mnw {

class LanguageWindow {
public:
    explicit LanguageWindow(Shared& s) : s_(s) {}
    void load(const Arc& keys);                       // the keyboard's archive; throws what Layout throws
    void open(int language);                          // eZiText's number of the one in use
    void shut() { phase_ = kAway; }
    bool active() const { return phase_ != kAway; }
    int step(bool input);                             // one frame; once it has gone, the language chosen, else 0
    void draw(float alpha);

private:
    enum Phase { kAway, kComing, kUp, kGoing };
    enum State { kNormal, kFocusIn, kRollOver, kFocusOut, kPushed, kToggleOn, kToggleOff, kStates };
    struct Button {
        const char* name = "";                        // the pane, without its P_ or B_
        int language = 0;
        const Anim* a[kStates] = {};
        State state = kNormal;
        Play play;
        void start(State s) { state = s; if (a[s]) play.start(a[s], 0, (float)a[s]->frames); }
    };
    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    std::vector<Button> buttons_;                     // those of the console's region
    const Anim *in_ = nullptr, *out_ = nullptr;
    Play window_;
    Phase phase_ = kAway;
    int chosen_ = 0;
};

}  // namespace mnw
