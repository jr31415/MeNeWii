// Data Management's three screens, the Wii save data, the channels and the GameCube save data: pages
// of them for internal memory, the tabs for the memory and the SD card (for GameCube saves, for the
// two Memory Card slots), and the window with one's banner or icon and what can be done with it. From
// the console's wiiMem, chanEdit and gcMem layouts, which are built alike; it lies over Wii Options,
// whose bar and Back button it shares.
#pragma once
#include <atomic>

#include "dialog.h"
#include "saves.h"
#include "screen.h"

namespace mnw {

class DataScreen {
public:
    enum Kind { kSaveData, kChannels, kGameCube };
    DataScreen(Shared& s, Kind kind);
    Kind kind() const { return kind_; }
    void open();
    // One frame. back: the bar's Back was pressed in this one; flashing: that button is still at it.
    // True once the screen has gone.
    bool step(bool input, bool back, bool flashing);
    bool working() const { return state_ == kWorking; }  // files are being copied or erased
    bool wants_back() const { return state_ == kNormal || (state_ == kWindow && !closing_) || state_ == kMessage || state_ == kNote; }
    // What the Back button is to do now: go and come again, go, or come.
    enum Bar { kKeep, kBlink, kHide, kShow };
    Bar take_bar() { const Bar b = bar_; bar_ = kKeep; return b; }
    u32 bar_word() const { return bar_word_; }        // the message the button is to come again with
    void draw();

private:
    static constexpr int kPerPage = 15;
    // The part of a box a pointer takes hold of.
    const char* bound() const { return kind_ == kChannels && s_.proj.wide ? "B_Data_01" : "B_Data_00"; }
    enum State { kComing, kIn, kBoxesIn, kNormal, kOpening, kWindow, kClosing, kScrolling, kTab, kMessage, kMessageGoing, kLeaving,
                 // Moving, copying and erasing: the button's flash, the window's buttons going, the
                 // question; then the work, the window emptying, what it says once done, and its going.
                 // kNote: saying why it cannot be done, the bar's button reading "OK".
                 kPress, kAskComing, kAsking, kDeclined, kWorking, kClearing, kSaid, kDone, kNote };
    enum Act { kActMove, kActCopy, kActErase };       // the window's buttons
    enum { kWiiTab, kSdTab };                        // of GameCube saves: Slot A and Slot B
    struct Box {
        std::unique_ptr<Layout> lyt;
        const Anim *in = nullptr, *out = nullptr, *on = nullptr, *off = nullptr;
        Play fade, point;
        bool over = false;
        float x = 0, y = 0;
        int save = -1;                                // of saves_
        std::vector<Tex> icons;                       // a save's
        IconClock clock;
        std::shared_ptr<Picture> picture;             // a channel's
    };
    struct Job {                                      // reading the saves goes on beside the picture
        std::atomic<bool> done{false};
        std::vector<Save> saves;                      // for channels too: their names and sizes
        std::vector<Channel> channels;
        std::array<std::shared_ptr<Picture>, kPerPage> pictures;     // of the first page
        int free = -1;
        std::vector<GcCards::Entry> entries;          // of the GameCube saves
        u32 note = 0;                                 // why a slot shows nothing, a message
    };
    struct Work {                                     // as does changing them
        std::atomic<bool> done{false};
        bool ok = false;
        u32 note = 0;                                 // why not, a message
    };
    struct Pictures {                                 // a later page's icons, read likewise
        std::atomic<bool> done{false};
        std::array<std::shared_ptr<Picture>, kPerPage> at;
        std::array<Channel, kPerPage> card;           // a card's channels, with their icons read
        std::array<bool, kPerPage> broken{};
    };
    void read();
    bool there() const;                               // what the tab that is up stands for
    u32 arrival_note() const;                         // what there is to say in place of its pages
    void arrive();                                    // what has been read comes in
    void take();                                      // what the job has read
    void fill_page();
    void draw_picture(Picture& p, float x, float y, float scale, float half_w, float half_h);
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
    const char* elsewhere(Act act) const;             // what to say of one that is not done here; else null
    void press(Act act);                              // one of the window's three buttons
    void step_act(bool input);
    void start_work();
    void restore_buttons();
    void clear_window();                              // of what has been erased or moved
    void say(u32 message);                            // in the window, the words changing over
    void finish_work();
    int pages_after() const;

    Shared& s_;
    const Kind kind_;
    Layout base_, win_;
    Balloons balloons_;
    Box boxes_[kPerPage];
    const Anim *data_in_, *data_out_, *select_in_, *tab_over_[2], *tab_off_[2], *tab_flash_[2], *text_in_, *text_out_;
    const Anim *move_[2], *appear_[2], *lost_[2], *over_[2], *off_[2], *press_[2], *loop_;
    const Anim *win_in_, *win_out_, *btn_over_[3], *btn_off_[3], *btn_flash_[3];
    Play data_p_, select_p_, tab_p_[2], text_p_, move_p_, arrow_p_[2], point_p_[2], press_p_[2], loop_p_;
    Play win_p_, btn_p_[3], btn_flash_p_[3];
    const Anim *buttons_out_, *said_, *said_out_, *wait_, *cover_in_ = nullptr;
    Play buttons_p_, said_p_, wait_p_, cover_p_;
    Dialog ask_;
    std::shared_ptr<Work> work_, check_;
    Act act_ = kActErase;
    u32 bar_word_ = 0;
    u32 saying_ = 0;                                  // the message still to be written
    bool reloaded_ = false;
    int free_ = -1;                                   // "Blocks Open"
    Tex banner_, broken_banner_, broken_icon_;
    std::shared_ptr<Job> job_;
    std::shared_ptr<Pictures> pictures_;
    std::vector<Save> saves_;
    std::vector<Channel> channels_;
    std::vector<GcCards::Entry> entries_;
    bool was_there_ = true;                           // as the tab's pages were last read
    std::shared_ptr<Picture> window_picture_;
    const char* root_ = "N_Data_00";                  // the pane of a box that is put in its place
    State state_ = kComing;
    int tab_ = kWiiTab, page_ = 0, t_ = 0, open_ = -1;
    bool tab_over_on_[2] = {}, arrow_shown_[2] = {}, arrow_on_[2] = {}, btn_on_[3] = {};
    Bar bar_ = kKeep;
    bool closing_ = false, message_ = false;
    float from_x_ = 0, from_y_ = 0;
};

}  // namespace mnw
