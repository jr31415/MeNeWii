// An opened channel. The camera moves into its tile, which turns into the channel's own screen:
// the banner, "Wii Menu" and "Start". The Disc Channel is one of them. The times come from
// recordings of the Wii Menu.
#pragma once
#include <atomic>

#include "audio.h"
#include "disc_screen.h"
#include "game_settings.h"
#include "main_screen.h"
#include "pin_gate.h"

namespace mnw {

class ChannelScreen {
public:
    static constexpr int kSwitchSoundAge = 10;        // frames after a change until the channel is heard
    ChannelScreen(Shared& s, MainScreen& main, int& music);          // music: the menu's, stopped and started again here
    ~ChannelScreen();
    // what: a channel or the disc drive. instant: at once, as when "+" or "-" leads out of a folder.
    void open(const Slot& what, int slot, bool instant = false);
    enum Event { kNone, kClosed, kStart, kStartDisc, kStartRiivolution };
    Event step();                                     // one frame, after main.step()
    bool shown() const { return state_ == kShown; }
    bool changing() const { return next_ || (changed_ && age_ < kSwitchSoundAge); }   // the arrows do not answer
    void change(const Slot& what, int slot);          // one was: the screen goes over to that one
    void disc_changed(const Slot& what);              // the drive's contents changed with the Disc Channel open
    void disc_reading();                              // ... or it has begun to read what was put in
    bool active() const { return state_ != kOff; }
    int slot() const { return slot_; }                // of the channel on show
    // A disc is being copied: nothing may take the menu elsewhere.
    bool copying() const { return state_ == kSettings && settings_->copying(); }
    bool pointer_hidden() const { return state_ == kStarting && t_ >= 3; }
    u64 title() const { return title_; }
    void draw();

private:
    struct Parts {                                    // what the channel supplies, read beside the menu
        std::shared_ptr<Picture> banner;              // null: none, or it could not be read
        std::shared_ptr<Wave> sound;
        float loudness = 1;                           // of the sound, over the usual
        int disc = -1;                                // -1: a channel; else what the drive holds (DiscInfo::State)
        bool dead = false;                            // a channel nothing can start
        u64 id = 0;                                   // the channel's title, and its ratings or the disc's
        std::array<u8, 16> ratings{};
        std::atomic<bool> done{false};
        std::string game;                             // a disc backup's game, "RMCE01"
        bool gamecube = false;                        // a GameCube game's channel: heard with the console's tune for one
        bool own() const { return disc >= 0 && disc != DiscInfo::kWii; }            // the menu's own screen and tune
        bool greyed() const { return dead || (own() && disc != DiscInfo::kGameCube); }        // there is nothing to start
        DiscInfo::State state() const { return (DiscInfo::State)disc; }
    };
    struct Button { const char* hit; const Anim *on, *off, *select; Play focus, press; bool over; };
    std::shared_ptr<Parts> read(const Slot& what);
    void show(std::shared_ptr<Parts> parts, const Slot& what);   // puts it on the screen
    void close();
    void start_channel();
    bool guard(const Parts& parts);                   // true: Parental Controls wants the PIN, and asks
    void buttons();
    float zoom(int t) const;                          // how far the camera has gone, t frames after the press
    Mtx camera(float e) const;
    void screen();                                    // the channel's screen, full size
    // The settings of a disc's game: a button of our own in the screen's corner, and what it opens.
    bool has_settings() const;
    Mtx settings_place() const;                       // its middle, on the screen
    bool on_settings(const Pointer& p) const;
    void draw_settings();
    void settings_done();                             // the panel has gone
    riiv::Disc modded() const;
    void open_settings();                             // the panel over the screen
    void blur();

    Shared& s_;
    MainScreen& main_;
    int& music_;
    Layout lyt_;
    PinGate gate_;
    DiscScreen disc_;
    Tex picture_;                                     // the channel's screen, while the camera moves
    Button btn_[2];                                   // "Wii Menu", "Start"
    const Anim *grey_, *usable_;                      // "Start" with nothing to start, and as it was
    enum { kOff, kOpening, kShown, kClosing, kAsking, kStarting, kSettings } state_ = kOff;
    std::unique_ptr<GameSettings> settings_;
    Tex small_[2];                                    // the screen at half size, for its blur
    int blurred_ = 0;                                 // ... and which of them has it
    Tex gear_;
    bool gear_over_ = false, riivolution_ = false;
    int t_ = 0;                                       // frames since the press that led here
    int from_ = -1, age_ = -1;                        // the frame the camera set off in; frames since it arrived
    bool changed_ = false;                            // an arrow has led here: the age counts from the cut
    int turn_ = -1;                                   // frames since the drive's contents changed under the screen, or -1
    int how_ = -1;                                    // ... the animation that shows it (DiscScreen::Turn), if one does
    bool watched_ = false;                            // a disc it cannot read was put in with the screen up
    bool waiting_ = false;                            // the drive changed while the screen was on its way in
    const Anim* button_turn_ = nullptr;               // "Start" greying, or coming back
    int wait_ = 0;                                    // frames since an arrow was chosen
    int slot_ = 0;                                    // where the channel lives
    int voice_ = 0;                                   // the channel's sound
    bool instant_ = false;                            // opened where it is, with no camera
    u64 title_ = 0;                                   // of the channel on show
    Slot to_;                                         // what an arrow leads to
    Slot drive_;                                      // what the drive holds now, if the screen has yet to show it
    std::shared_ptr<Parts> parts_, next_, coming_;    // coming: what a disc's removal is leading to
    Fade fade_;
};

}  // namespace mnw
