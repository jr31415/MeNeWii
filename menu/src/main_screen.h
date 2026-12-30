// The first screen: four pages of channels, the clock, the date and the buttons along the bottom.
#pragma once
#include "disc_tile.h"

namespace mnw {

constexpr int kPages = 8, kPerPage = 12, kSlots = kPages * kPerPage;    // the Wii Menu has 4 pages

// What sits in one of the 48 places.
struct Slot {
    enum Kind { kEmpty, kDisc, kChannel } kind = kEmpty;
    std::shared_ptr<Channel> ch;                      // the channel; in the disc's place, a Wii game's banner
    std::shared_ptr<Picture> icon;                    // null: still loading, or the channel has none
    float noise = 0;                                  // where the picture of an empty place starts
    DiscInfo::State disc = DiscInfo::kEmpty;          // of the disc's place
};

class MainScreen {
public:
    enum Choice { kNothing, kOpen, kOptions, kBoard, kSdMenu, kEarlier, kLater };          // the last two: an arrow of an opened channel
    MainScreen(Shared& s, std::vector<Slot>& slots);

    void start();                                     // from the top: the clock says "Wii Menu" first
    void back();                                      // set up again after another screen; the clock goes on
    void reword();                                    // the console's language has changed
    // One frame. input: the pointers act on this screen. arrows_only: on the arrows alone, for an opened
    // channel; frozen: not even on those, which stay as they are while the channel changes.
    Choice step(bool input, bool arrows_only = false, bool frozen = false);
    void draw(const Mtx& view = Mtx()) { draw(view, view, true); }
    void draw(const Mtx& view, const Mtx& bar, bool arrows);       // bar: the camera for what lies under the grid
    void draw_arrows();                               // only the arrows, which no camera moves
    void draw_balloons() { balloons_.draw(); }
    void leave();                                     // a channel was chosen: name tag and glow go, the arrows slide out
    void come_back();                                 // the camera is back: the arrows slide in
    void leave_for_board();                           // the sheet slides up and off, the arrows slide out
    void come_back_from_board();                      // ... and it slides down again
    void draw_sheet(const Mtx& view = Mtx(), const Mtx& bar = Mtx());   // the channels and the SD Card button, without what lies under
    std::string date_text(const Clock& day) const;    // a day as this console writes it
    void show_arrows(bool left, bool right);          // slides the ones that change in or out
    int neighbour(int slot, int dir) const;           // the next place that way with something in it, round all the pages
    void choose(int slot) { chosen = slot; page = slot / kPerPage; }   // the menu will be there when it comes back

    int page = 0, chosen = 0;                         // chosen: slot number for kOpen
    Mtx tile_at(int slot) const;                      // where a slot is on the current page
    bool holds(int pad) const { return carry_.state == Carry::kHeld && carry_.pad == pad; }    // a channel: its hand is closed
    bool carrying() const { return carry_.state != Carry::kIdle; }
    void put_back();                                  // a channel held or just let go: all as at rest, at once
    bool sd_inserted = false;
    void card_in() { sd_flash_.once(sd_flash_a_); }   // a card has just gone into the slot
    // How many messages the board has for today: the envelope button shows the number, which pulses.
    void messages(int count);
    // The pulse for mail that has just come in: once through, or put back as it was.
    void pulse(bool on) { if (on) arrival_.start(arrival_a_, 1, 160); else arrival_.start(arrival_a_, 0, 0); }
    void apply_signal(const Anim* a) const { if (a) a->apply(signal_.at); }
    DiscTile& disc() { return disc_; }                // the Disc Channel's picture
private:
    enum Target { kTile0 = 0, kArwL = 20, kArwR, kSet, kBbs, kSd, kTargets };
    struct Btn { const Anim* a = nullptr; Play p; int on0, on1, off0, off1, press0, press1; };
    std::vector<int> under(const Pointer& p);         // what a pointer is on (at most one thing)
    void set_up();                                    // everything but the clock as at the start
    void tile(int page, int i, const Mtx& m, float alpha);
    void focus(int t, bool on);
    void turn(int dir);
    int arrow_pressed();                              // -1 left, 1 right, 0 neither
    void arrows();                                    // those the page has
    void buttons_part(bool arrows, const Mtx& view);
    void clock_digits();
    // Moving a channel (main_carry.cpp).
    struct Carry {
        enum { kIdle, kHeld, kSet, kBack } state = kIdle;    // kSet and kBack: just let go, into a place or not
        int pad = 0, from = 0, to = -1;
        int age = 0;                                  // frames since picked up, or since let go
        float x = 0, y = 0, pitch = 1;                // where it is held, layout units; of the noise it makes
        int drag = 0;                                 // that noise
        int arrow[2] = {-1, -1};                      // frames an arrow has been pointed at: left, right
        bool let_go = false;
        bool dim[kSlots] = {};                        // greyed: the places that were taken
    };
    void carry_load();
    bool pick_up();                                   // B and A on a channel, this frame
    void carry_step();
    void set_down(int target);                        // into that slot; -1: nowhere
    bool takes(int slot) const;
    void glow(int t, bool on);
    void move_channel(int from, int to);
    void carry_tile(int slot, const Mtx& m, float alpha);
    void carry_draw();
    void carry_aim(int id, float pitch = 1) const;

    Shared& s_;
    std::vector<Slot>& slots_;
    Layout bar_, grid_, noise_, glow_, clock_, btn_, sd_;
    Balloons balloons_;
    Carry carry_;
    std::unique_ptr<Layout> shade_, mask_, flash_;
    const Anim *shade_in_, *shade_out_, *mask_in_, *mask_out_, *flash_in_, *flash_out_;
    Play shade_p_, mask_p_, flash_p_;
    DiscTile disc_;
    Mtx disc_at_;                                     // where the disc's tile was drawn
    float disc_alpha_ = 0;                            // 0: it was not
    const Anim *scroll_a_, *noise_a_, *glow_on_, *glow_off_, *clk_change_, *clk_min_, *arw_loop_, *arw_end_l_, *arw_end_r_, *arw_ac_l_, *arw_ac_r_;
    const Anim *sd_in_, *sd_over_, *sd_out_, *sd_on_, *sd_hide_, *lift_a_;
    const Anim *sd_glow_a_, *sd_flash_a_;
    Play sd_glow_, sd_flash_;
    Btn set_, bbs_, arw_l_, arw_r_;
    Play scroll_, clk_p_, loop_p_, end_l_, end_r_, ac_l_, ac_r_, sd_p_, lift_;
    const Anim* signal_a_ = nullptr;
    Play signal_;
    const Anim* arrival_a_ = nullptr;
    Play arrival_;
    Play glow_p_[kPerPage];
    Mtx view_;                                        // of the draw() under way
    bool over_[kTargets] = {}, left_shown_ = false, right_shown_ = true, left_ = false;
    int turning_ = 0, since_ = 0, second_ = 0;
    float noise_t_ = 0;
};

}  // namespace mnw
