// A channel on the card, opened: the camera moves into its tile as on the first screen, and the
// channel's icon and name stand over "SD Card Menu" and "Start" (the console's sdChanTtl layouts).
// The times come from recordings of the Wii Menu. Starting one is not done yet: "Start" is greyed.
#pragma once
#include "screen.h"

namespace mnw {

class SdView {
public:
    SdView(Shared& s, int& music);                    // music: the menu's, stopped and started again here
    void load();                                      // throws if the console's files lack something
    void forget() { lyt_.reset(); buttons_.reset(); }
    bool active() const { return state_ != kOff; }
    bool shown() const { return state_ == kShown; }   // the arrows are there
    bool changing() const { return change_ >= 0; }    // ... and do not answer
    bool wants_channel() const { return change_ >= kCut && !given_; }    // the old one is gone: the next may be given

    void open(const Mtx& tile);                       // where the tile is on the screen; then show()
    void show(std::shared_ptr<Picture> icon, const std::string& name);    // the channel on it
    void change();                                    // an arrow was chosen
    void drop() { state_ = kOff; }                    // at once: the card is gone
    bool step(bool input);                            // one frame; true once back at the menu
    // The menu behind is drawn by `behind`, given a camera for the tiles and one for the bar under them.
    void draw(const std::function<void(const Mtx& view, const Mtx& bar)>& behind);

private:
    static constexpr int kCut = 13;
    struct Button { const char* hit; const Anim *on, *off, *select; Play focus, press; bool over; };
    float zoom(int t) const;
    Mtx camera(float e) const;
    void screen();

    Shared& s_;
    int& music_;
    std::unique_ptr<Layout> lyt_, buttons_;
    Tex picture_, icon_picture_;                      // the screen while the camera moves; the channel's icon
    const Anim *appear_ = nullptr, *grey_ = nullptr;
    Button btn_[2];                                   // "SD Card Menu", "Start"
    std::shared_ptr<Picture> icon_;
    Mtx tile_;
    enum { kOff, kOpening, kShown, kClosing } state_ = kOff;
    int t_ = 0, age_ = -1, change_ = -1;              // frames since the press; of the icon's arrival; since an arrow
    bool given_ = false;
};

}  // namespace mnw
