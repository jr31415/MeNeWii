// Data Management's Wii save data: the pages of saves in internal memory, the tabs for the memory
// and the SD card, and the window with a save's banner and what can be done with it. From the
// console's wiiMem layouts; it lies over Wii Options, whose bar and Back button it shares.
#pragma once
#include <atomic>

#include "saves.h"
#include "screen.h"

namespace mnw {

class SaveScreen {
public:
    explicit SaveScreen(Shared& s);
    void open();
    // One frame. back: the bar's Back was pressed in this one; flashing: that button is still at it.
    // True once the screen has gone.
    bool step(bool input, bool back, bool flashing);
    bool wants_back() const { return state_ == kNormal || (state_ == kWindow && !closing_) || state_ == kMessage; }
    bool take_blink() { const bool b = blink_; blink_ = false; return b; }     // the Back button is to go and come again
    void draw();

private:
    static constexpr int kPerPage = 15;
    enum State { kComing, kIn, kBoxesIn, kNormal, kOpening, kWindow, kClosing, kScrolling, kTab, kMessage, kMessageGoing, kLeaving };
    enum { kWiiTab, kSdTab };
    struct Box {
        std::unique_ptr<Layout> lyt;
        const Anim *in = nullptr, *out = nullptr, *on = nullptr, *off = nullptr;
        Play fade, point;
        bool over = false;
        float x = 0, y = 0;
        int save = -1;                                // of saves_
        std::vector<Tex> icons;
        IconClock clock;
    };
    struct Job {                                      // reading the saves goes on beside the picture
        std::atomic<bool> done{false};
        std::vector<Save> saves;
        int free = -1;
    };
    void read();
    void fill_page();
    void place_boxes();
    void boxes_in();
    void boxes_out();
    bool boxes_idle() const;
    void run(Play& p, const Anim* a, bool backwards = false);
    void arrows();                                    // shows and takes away as pages allow
    void scroll(int dir, bool pressed);
    void step_window(bool input);
    void open_window(int box);
    void close_window();
    int pages_after() const;

    Shared& s_;
    Layout base_, win_;
    Balloons balloons_;
    Box boxes_[kPerPage];
    const Anim *data_in_, *data_out_, *select_in_, *tab_over_[2], *tab_off_[2], *tab_flash_[2], *text_in_, *text_out_;
    const Anim *move_[2], *appear_[2], *lost_[2], *over_[2], *off_[2], *press_[2], *loop_;
    const Anim *win_in_, *win_out_, *btn_over_[3], *btn_off_[3], *btn_flash_[3];
    Play data_p_, select_p_, tab_p_[2], text_p_, move_p_, arrow_p_[2], point_p_[2], press_p_[2], loop_p_;
    Play win_p_, btn_p_[3], btn_flash_p_[3];
    Tex banner_, broken_banner_, broken_icon_;
    std::shared_ptr<Job> job_;
    std::vector<Save> saves_;
    State state_ = kComing;
    int tab_ = kWiiTab, page_ = 0, t_ = 0, open_ = -1;
    bool tab_over_on_[2] = {}, arrow_shown_[2] = {}, arrow_on_[2] = {}, btn_on_[3] = {};
    bool blink_ = false, closing_ = false, message_ = false;
    float from_x_ = 0, from_y_ = 0;
};

}  // namespace mnw
