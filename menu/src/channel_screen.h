// An opened channel. The camera moves into its tile, which turns into the channel's own screen:
// the banner, "Wii Menu" and "Start". The times come from recordings of the Wii Menu.
#pragma once
#include <atomic>

#include "audio.h"
#include "main_screen.h"

namespace mnw {

class ChannelScreen {
public:
    ChannelScreen(Shared& s, MainScreen& main, int& music);          // music: the menu's, stopped and started again here
    void open(const Channel& c, int slot);
    enum Event { kNone, kClosed, kStart };
    Event step();                                     // one frame, after main.step(false)
    bool active() const { return state_ != kOff; }
    bool pointer_hidden() const { return state_ == kStarting && t_ >= 3; }
    u64 title() const { return channel_.id; }
    void draw();

private:
    struct Parts {                                    // what the channel supplies, read beside the menu
        std::shared_ptr<Picture> banner;              // null: none, or it could not be read
        std::shared_ptr<Wave> sound;
        std::atomic<bool> done{false};
    };
    struct Button { const char* hit; const Anim *on, *off, *select; Play focus, press; bool over; };
    void close();
    void start_channel();
    void buttons();
    float zoom(int t) const;                          // how far the camera has gone, t frames after the press
    Mtx camera(float e) const;
    void screen();                                    // the channel's screen, full size

    Shared& s_;
    MainScreen& main_;
    int& music_;
    Layout lyt_;
    Tex picture_;                                     // the channel's screen, while the camera moves
    Button btn_[2];                                   // "Wii Menu", "Start"
    enum { kOff, kOpening, kShown, kClosing, kStarting } state_ = kOff;
    int t_ = 0;                                       // frames since the press that led here
    int from_ = -1, age_ = -1;                        // the frame the camera set off in; frames since it arrived
    int voice_ = 0;                                   // the channel's sound
    float tx_ = 0, ty_ = 0;                           // centre of the tile
    Channel channel_;
    std::shared_ptr<Parts> parts_;
    Fade fade_;
};

}  // namespace mnw
