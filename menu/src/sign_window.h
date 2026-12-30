// The keyboard's window of signs and accented letters (its "€éα" key): ten pages of twenty, from the
// same sofkeybd.ash. When it comes, what it sounds and how its pages slide was measured on the console.
#pragma once
#include "screen.h"

namespace mnw {

class SignWindow {
public:
    explicit SignWindow(Shared& s) : s_(s) {}
    void load(const Arc& keyboard);                   // throws Error if the files lack something
    void open(const char32_t* first_page, const char* close);
    void shut() { phase_ = kAway; }                   // at once, with the keyboard
    bool active() const { return phase_ != kAway; }   // then it takes the input
    u32 step(bool input);                             // one frame; the sign pressed, or 0
    void draw(float alpha);

private:
    enum Phase { kAway, kComing, kUp, kSliding, kGoing };
    enum { kKeys = 20, kClose = 20, kPrev, kNext, kButtons };
    struct Button {
        std::string pane, bound;
        Play play;
        bool over = false;
    };

    void animate(int i, const char* which);
    void texts(int page, int group);                  // a page's signs on the first or second set of keys
    const char32_t* signs(int page) const;
    void window(const char* which);
    void turn(int by);

    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    Button buttons_[kButtons];
    Play play_;                                       // of the window as a whole
    Phase phase_ = kAway;
    int t_ = 0;
    int page_ = 0, from_ = 0;                         // kept while the menu runs
    bool forward_ = true;
    const char32_t* first_ = nullptr;
};

}  // namespace mnw
