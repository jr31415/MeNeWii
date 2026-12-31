// The first screen: four pages of channels, the clock, the date and the buttons along the bottom.
#pragma once
#include "disc_tile.h"
#include "folder_window.h"

namespace mnw {

constexpr int kPages = 8, kPerPage = 12, kSlots = kPages * kPerPage;    // the Wii Menu has 4 pages

// What sits in one of the 48 places.
struct Slot {
    enum Kind { kEmpty, kDisc, kChannel } kind = kEmpty;
    std::shared_ptr<Channel> ch;                      // the channel; in the disc's place, a Wii game's banner
    std::shared_ptr<Picture> icon;                    // null: still loading, or the channel has none
    float noise = 0;                                  // where the picture of an empty place starts
    DiscInfo::State disc = DiscInfo::kEmpty;          // of the disc's place
    int folder = 0;                                   // a folder's number (Library::Folder), else 0 ...
    std::shared_ptr<std::vector<Slot>> inside;        // ... and its places
};

constexpr int kFolderPlaces = 4 * kPerPage;           // a folder holds four pages

// Small versions of the icons of what a folder holds, `columns` to a row and as many as `most`, from
// the middle (x, y) of the first one, `dx` and `dy` apart, each `scale` of a tile's size; in the space
// of `m`. clip: what they were being drawn within, set again afterwards.
void draw_minis(const Projection& p, const TileShape& shape, const std::vector<Slot>& inside, const Mtx& m, float alpha, int columns, int most,
                float x, float y, float dx, float dy, float scale, const int* clip = nullptr);

class MainScreen {
public:
    // kEarlier and kLater: an arrow of an opened channel, or of a folder reached by one. kNewFolder: A
    // on an empty place (`chosen`). kLeaveFolder: the folder's window has gone. kFolderOptions: its "Settings".
    enum Choice { kNothing, kOpen, kOptions, kBoard, kSdMenu, kEarlier, kLater, kNewFolder, kLeaveFolder, kFolderOptions };
    MainScreen(Shared& s, std::vector<Slot>& slots);

    void start();                                     // from the top: the clock says "Wii Menu" first
    void back();                                      // set up again after another screen; the clock goes on
    void reword();                                    // the console's language has changed
    // The places are now a folder's (number and name), and `outer` those it stands among; 0: the menu's
    // own again. A window over the menu shows them. cycling: it was reached with "+" or "-", stands on
    // black, and its arrows lead on to the channels beside the folder.
    void set_folder(int number, const std::string& name, std::vector<Slot>* outer, bool cycling = false);
    void stop_cycling() { cycling_ = false; }         // a channel in it is opened: the arrows are its own again
    void rename_folder(const std::string& name) { if (window_) window_->rename(name); }
    int folder() const { return folder_; }
    int pages() const { return pages_; }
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
    enum Target { kTile0 = 0, kArwL = 20, kArwR, kSet, kBbs, kSd, kFolderSet, kTargets };
    struct Btn { const Anim* a = nullptr; Play p; int on0, on1, off0, off1, press0, press1; };
    std::vector<int> under(const Pointer& p);         // what a pointer is on (at most one thing)
    void set_up();                                    // everything but the clock as at the start
    void tile(int page, int i, const Mtx& m, float alpha);
    void draw_slot(const std::vector<Slot>& of, int slot, const Mtx& m, float alpha, bool carried);
    void draw_folder(const Mtx& view, const Mtx& bar, bool arrows);
    bool on_place(int i, const Pointer& p);           // the i-th place of the page
    Choice folder_step();                             // what is the window's own: its coming, going and pressing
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
    bool put_in_folder(int from, int to);             // false: the folder is full
    bool take_out(int from);                          // of the open folder, back among the others
    void save_places();
    void carry_tile(int slot, const Mtx& m, float alpha);
    void carry_draw();
    void carry_aim(int id, float pitch = 1) const;

    Shared& s_;
    std::vector<Slot>& slots_;
    std::vector<Slot>* outer_ = nullptr;              // while a folder is open: the menu's own places
    std::unique_ptr<FolderWindow> window_;
    int outer_page_ = 0;                              // the page of them behind the window
    int closing_ = 0;                                 // the window: 1 "Back" is flashing, 2 it is leaving
    bool settings_ = false;                           // "Settings" is flashing; then they open
    bool cycling_ = false, behind_ = false;           // behind_: what lies behind the window is being drawn
    int folder_ = 0, pages_ = kPages;
    Layout bar_, grid_, noise_, glow_, clock_, btn_, sd_;
    Balloons balloons_;
    TileShape shape_;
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
