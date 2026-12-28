// An opened channel. The camera moves into its tile, which turns into the channel's own screen:
// the banner, "Wii Menu" and "Start". The Disc Channel is one of them. The times come from
// recordings of the Wii Menu.
#pragma once
#include <atomic>

#include "audio.h"
#include "disc_screen.h"
#include "main_screen.h"

namespace mnw {

class ChannelScreen {
public:
    static constexpr int kSwitchSoundAge = 10;        // frames after a change until the channel is heard
    ChannelScreen(Shared& s, MainScreen& main, int& music);          // music: the menu's, stopped and started again here
    void open(const Slot& what, int slot);            // what: a channel or the disc drive
    enum Event { kNone, kClosed, kStart };
    Event step();                                     // one frame, after main.step()
    bool shown() const { return state_ == kShown; }
    bool changing() const { return next_ || (changed_ && age_ < kSwitchSoundAge); }   // the arrows do not answer
    void change(const Slot& what, int slot);          // one was: the screen goes over to that one
    bool active() const { return state_ != kOff; }
    bool pointer_hidden() const { return state_ == kStarting && t_ >= 3; }
    u64 title() const { return title_; }
    void draw();

private:
    struct Parts {                                    // what the channel supplies, read beside the menu
        std::shared_ptr<Picture> banner;              // null: none, or it could not be read
        std::shared_ptr<Wave> sound;
        bool disc = false;                            // the Disc Channel: the menu's own screen and tune
        std::atomic<bool> done{false};
    };
    struct Button { const char* hit; const Anim *on, *off, *select; Play focus, press; bool over; };
    std::shared_ptr<Parts> read(const Slot& what);
    void show(std::shared_ptr<Parts> parts, const Slot& what);   // puts it on the screen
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
    DiscScreen disc_;
    Tex picture_;                                     // the channel's screen, while the camera moves
    Button btn_[2];                                   // "Wii Menu", "Start"
    const Anim *grey_, *usable_;                      // "Start" with nothing to start, and as it was
    enum { kOff, kOpening, kShown, kClosing, kStarting } state_ = kOff;
    int t_ = 0;                                       // frames since the press that led here
    int from_ = -1, age_ = -1;                        // the frame the camera set off in; frames since it arrived
    bool changed_ = false;                            // an arrow has led here: the age counts from the cut
    int wait_ = 0;                                    // frames since an arrow was chosen
    int slot_ = 0;                                    // where the channel lives
    int voice_ = 0;                                   // the channel's sound
    u64 title_ = 0;                                   // of the channel on show
    Slot to_;                                         // what an arrow leads to
    std::shared_ptr<Parts> parts_, next_;
    Fade fade_;
};

}  // namespace mnw
