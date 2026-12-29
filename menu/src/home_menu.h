// The HOME Menu, which comes down over whatever the menu is showing: from the console's own
// layout/.../homeBtn1.ash, its texts (homebutton/home.csv) and its HOMESE_ sounds.
#pragma once
#include "screen.h"

namespace mnw {

class HomeMenu {
public:
    // What the frame's step ended in: kClosed, the screen below goes on; kToMenu, "Wii Menu" was
    // confirmed and the menu is to start again.
    enum Result { kNothing, kClosed, kToMenu };

    explicit HomeMenu(Shared& s);
    void forget() { lyt_.reset(); }                   // the language has changed: loaded anew
    bool open();                                      // false: the console's files lack something
    bool active() const { return phase_ != kAway; }
    void shut() { phase_ = kAway; }                   // gone at once
    Result step();
    void draw();

private:
    enum Phase { kAway, kComing, kUp, kClosePressed, kGoing, kMenuPressed, kAsking, kAnswered, kLeaving };
    enum Panel { kShut, kOpening, kOpen, kClosing, kSearching, kSearchOver };              // Wii Remote Settings
    enum { kWiiMenu, kTopBar, kBottomBar, kLess, kMore, kOn, kOff, kReconnect, kYes, kNo, kButtons };

    // One thing to point at: the animations of the pointer coming, going and pressing.
    struct Button {
        const Anim *over = nullptr, *off = nullptr, *press = nullptr;
        Play p;
        bool on = false;
    };

    void load();
    void sound(const char* name) { s_.play(name); }
    bool under(int b, const Pointer& p);
    bool offered(int b) const;                        // whether it can be pointed at now
    void press(int b);
    void point();
    void keys();
    void close();
    void open_panel();
    void close_panel();
    void end_search();
    void set_volume(int v);
    void set_rumble(bool on);
    void save();
    void players();
    void watch_remotes();
    void speak(int pad, const std::string& name);
    u8 speaker_level() const;                         // of the volume, as the settings file has it

    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    std::string question_, waiting_text_, disconnecting_text_;
    const Anim *strt_ = nullptr, *fnsh_ = nullptr;
    // The panel: the bar below, then what rises out of it, then the window that opens in that.
    const Anim *bar_in_ = nullptr, *bar_out_ = nullptr, *rise_ = nullptr, *widen_ = nullptr, *sink_ = nullptr;
    const Anim *ask_in_ = nullptr, *ask_out_ = nullptr, *search_in_ = nullptr, *search_out_ = nullptr, *lamps_ = nullptr;
    const Anim *lit_[10] = {}, *unlit_[10] = {}, *chosen_[2] = {}, *unchosen_[2] = {}, *again_[2] = {};
    const Anim *player_on_[4] = {}, *player_off_[4] = {}, *player_low_[4] = {};
    Button buttons_[kButtons];
    Play menu_, bar_play_, panel_play_, dialog_, search_, lamps_play_, rumble_play_[2];
    Phase phase_ = kAway;
    Panel panel_ = kShut;
    int t_ = 0, search_t_ = 0, answer_ = 0;
    bool widening_ = false;                          // the second half of the panel's opening
    int volume_ = 0;                                  // 0 to 10
    bool rumble_ = true;
    bool connected_[4] = {};                          // as last seen
    bool joined_ = false;                             // a remote has come back to the connection window
    int speak_in_[4] = {};                            // frames until a remote that came back chimes itself
};

}  // namespace mnw
