// The whole menu: the channels, the screens and the way from one to the other.
#pragma once
#include "channel_screen.h"
#include "health.h"
#include "main_screen.h"

namespace mnw {

class Menu {
public:
    explicit Menu(Shared& s, bool health = true);     // health: begin with the health and safety notice
    void load();                                      // the channels and screens; may run beside step() and draw()
    void step();                                      // one frame: acts on the inputs and moves everything on
    void draw();                                      // the picture, without the pointers
    void draw_pointers() { if (main && !health_ && !(channel && channel->pointer_hidden())) cursors_->draw(); }
    Leave leave = Leave::kNone;                       // set when the menu is done
    u64 title = 0;                                    // the channel to start, when leaving for one
    std::unique_ptr<Sounds> sounds;
    std::vector<Slot> slots;
    std::unique_ptr<MainScreen> main;
    std::unique_ptr<ChannelScreen> channel;
private:
    Shared& s_;
    std::unique_ptr<HealthScreen> health_;
    std::unique_ptr<Cursors> cursors_;
    Fade fade_;
    int black_ = 0, before_ = 0;                      // frames since the notice went away; since the music began
    int music_ = 0;
    volatile bool loaded_ = false;
};

}  // namespace mnw
