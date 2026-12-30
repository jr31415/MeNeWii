// Wii Options, behind the round Wii button: Data Management, Wii Settings and the way back. Data
// Management is the same screen two steps further on (Save Data or Channels, then Wii or
// GameCube): a chosen button goes to the top and becomes the title.
#pragma once
#include "data_screen.h"

namespace mnw {

class OptionsScreen {
public:
    bool working() const { return front_ && front_->working(); }
    enum Choice { kNothing, kBack, kSettings };
    explicit OptionsScreen(Shared& s);
    void open();                                      // as the screen begins to show
    Choice step();                                    // one frame; the choice once its button has had its say
    void draw();

private:
    static constexpr int kLevels = 3, kBackButton = 2;
    enum State { kListening, kChosen, kComing, kLeaving, kReturning, kData, kDataGone };
    struct Button {
        const Anim *in = nullptr, *over = nullptr, *off = nullptr, *press = nullptr;
        const Anim *give_way = nullptr, *home = nullptr;          // the other was chosen; back from being the title
        const char* bound = "";
        Play p;
        bool on = false;                              // a pointer is on it
    };
    bool under(int b, const Pointer& p);              // b: of the level shown, or kBackButton
    void start(Play& p, const Anim* a, bool at_once = true);
    static void advance(Play& p);                     // one frame of a running animation
    bool idle() const;                                // the big buttons have finished moving
    void entrance();
    void go_back();
    void open_data(DataScreen::Kind kind);

    Shared& s_;
    Layout bg_, bar_, sel_;
    const Anim *bar_in_, *sel_in_, *bar_over_, *bar_off_, *bar_press_, *alpha_in_, *alpha_out_, *wii_in_, *wii_out_;
    Button btn_[kLevels][2];
    Play bar_p_, alpha_p_, wii_p_;
    bool bar_on_ = false;
    std::unique_ptr<DataScreen> data_[3];              // save data, channels, GameCube saves
    DataScreen* front_ = nullptr;                     // the one of them that is up
    State state_ = kListening;
    int t_ = 0, level_ = 0, chosen_ = -1, since_ = 0;   // t_: frames since open(); since_: when a choice was made
    int blink_ = 0, blink_wait_ = 0;                  // the Back button going (1) and coming again (2)
};

}  // namespace mnw
