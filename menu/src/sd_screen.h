// The SD Card Menu: twenty pages for the channels on the card, from the console's own
// sdChanSel and sdButton layouts, with its welcome and the box that says how the card is.
#pragma once
#include "dialog.h"

namespace mnw {

class SdScreen {
public:
    explicit SdScreen(Shared& s);
    void forget() { grid_.reset(); dialog_.forget(); }    // the language has changed: loaded anew
    bool open();                                      // false: the console's files lack something
    bool step(bool input);                            // one frame; true once "Wii Menu" was chosen
    void draw();                                      // all but the pointers

private:
    enum Target { kArwL, kArwR, kHelp, kWiiMenu, kTargets };
    enum Box { kNoBox, kNothing, kLoading, kGoing };

    void load();
    bool under(int t, const Pointer& p);
    void focus(int t, bool on);
    void turn(int dir);
    void look();                                      // at the card, and puts up what there is to say
    void page_dialog(int to);                         // the welcome's or the help's page
    void tile(int page, int i, const Mtx& m, float alpha);
    static std::string welcome_path();
    bool welcome_due();
    void welcome_done();

    Shared& s_;
    std::unique_ptr<Layout> grid_, empty_, glow_, count_, bar_, box_, help_icon_, wait_icon_;
    Balloons balloons_;
    Dialog dialog_;
    const Anim *scroll_ = nullptr, *noise_ = nullptr, *glow_on_ = nullptr, *glow_off_ = nullptr, *wait_loop_ = nullptr, *spin_ = nullptr;
    const Anim *box_in_ = nullptr, *box_out_ = nullptr, *load_in_ = nullptr, *load_out_ = nullptr, *arw_loop_ = nullptr;
    const Anim *end_in_[2] = {}, *end_out_[2] = {}, *over_anim_[kTargets] = {}, *off_anim_[kTargets] = {}, *press_[kTargets] = {};
    Play scroll_p_, loop_p_, end_p_[2], point_p_[kTargets], press_p_[kTargets], box_p_, spin_p_, wait_p_, glow_p_[12];
    bool over_[kTargets] = {}, left_shown_ = false, right_shown_ = true;
    int page_ = 0, turning_ = 0;
    float noise_t_ = 0, starts_[12] = {};
    Box box_state_ = kNoBox;
    bool in_dialog_ = false, help_ = false, welcomed_ = false, leaving_ = false;
    int dialog_page_ = 0, wait_ = 0;                  // frames until the welcome comes up
    int settle_ = 0;                                  // frames left before the box, after the welcome
};

}  // namespace mnw
