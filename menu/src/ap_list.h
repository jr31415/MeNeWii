// The wireless networks a search has found, from the console's own list in layout/common/setting.ash
// (my_AP_a): four at a time, each with its lock and signal strength, the ones past them showing faintly
// above and below, and arrows to reach those.
#pragma once
#include "netconfig.h"
#include "screen.h"

namespace mnw {

class ApList {
public:
    explicit ApList(Shared& s) : s_(s) {}
    void forget() { lyt_.reset(); }                  // the language has changed: loaded anew
    bool load();                                      // false: the console's files lack something
    void open(std::vector<Network> found);            // fades in, from the top
    void close();                                     // fades out
    void drop() { phase_ = kAway; }                   // gone at once
    bool shown() const { return phase_ != kAway; }
    bool up() const { return phase_ == kUp; }         // it takes presses
    int step(bool input);                             // one frame: which network was just picked, or -1
    const std::vector<Network>& found() const { return found_; }
    void draw();

private:
    enum Phase { kAway, kUp, kGoing };
    static constexpr int kRows = 4;                   // on the screen at once
    static constexpr int kPanes = 8;                  // of the layout: two off each end of those

    void fill();
    void arrows();                                    // brings and takes them as there is somewhere to go

    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    const Anim *in_ = nullptr, *out_ = nullptr, *roll_[2] = {};                  // roll_: to the one above, below
    const Anim *over_[kRows] = {}, *off_[kRows] = {};
    const Anim *come_[2] = {}, *go_[2] = {}, *arrow_over_[2] = {}, *arrow_off_[2] = {}, *arrow_press_[2] = {};
    Play window_, roll_play_, row_[kRows], arrow_[2];
    Phase phase_ = kAway;
    std::vector<Network> found_;
    int top_ = 0, rolling_ = 0;                       // which network is in the first row; -1 or 1 while it moves
    bool on_[kRows] = {}, arrow_on_[2] = {}, there_[2] = {};
};

}  // namespace mnw
