// Wii Options, behind the round Wii button: Data Management, Wii Settings and the way back.
#pragma once
#include "screen.h"

namespace mnw {

class OptionsScreen {
public:
    enum Choice { kNothing, kBack, kData, kSettings };
    explicit OptionsScreen(Shared& s);
    void open();                                      // as the screen begins to show
    Choice step();                                    // one frame; the choice once its button has had its say
    void draw();

private:
    enum { kDataButton, kSettingsButton, kBackButton, kButtons };
    struct Button {
        const Anim *over = nullptr, *off = nullptr, *press = nullptr, *give_way = nullptr;    // give_way: the other was chosen
        Play p;
        bool on = false;                              // a pointer is on it
    };
    bool under(int b, const Pointer& p);

    Shared& s_;
    Layout bg_, bar_, sel_;
    const Anim *bar_in_, *sel_in_;
    Button btn_[kButtons];
    int t_ = 0, chosen_ = -1, since_ = 0;             // t_: frames since open(); since_: when the choice was made
};

}  // namespace mnw
