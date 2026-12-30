// The Wii Message Board: a day's page, the calendar and the choice of what to write.
#pragma once
#include <set>
#include "address_book.h"
#include "board_sheet.h"
#include "board_notes.h"
#include "dialog.h"
#include "keyboard.h"
#include "main_screen.h"
#include "mii_select.h"

namespace mnw {

class BoardScreen {
public:
    explicit BoardScreen(Shared& s);
    bool open(MainScreen& main);                      // the channels slide away; false without the board's files
    bool step(bool input);                            // true when the channels are back
    int count_today();                                // the messages the board has for today; not while it is up
    void draw();
    bool holds(int pad) const { return holder_ == pad; }          // that pointer has a note in its hand
    // Is that pointer pulling at the open message? Then where it took hold, as the sheet has it.
    bool pulls(int pad, float& x, float& y, float& dy, bool& moving) const {
        const BoardSheet* sheet = mode_ == kNote ? read_ : mode_ == kWrite ? writer_ : nullptr;
        if (!sheet || sheet->puller() != pad) return false;
        sheet->pull_at(x, y, dy, moving);
        return true;
    }
    void forget() { bar_.reset(); keys_.forget(); ask_.forget(); holder_ = -1; }                   // the language or the shape of the screen has changed
private:
    enum Mode { kOpening, kDay, kClosing, kToCalendar, kCalendar, kFromCalendar, kToChooser, kChooser, kFromChooser, kToNote, kNote, kFromNote, kAsk, kFromAsk, kErase, kToWrite, kWrite, kKeys, kFromWrite, kPost, kBook,
                // A letter: the line is tried, the sheet comes, who it is for is picked, and it is sent
                kTrying, kToLetter, kChoose, kToFriend, kFromChoose, kSending,
                // ... or written from a friend's card, over the Address Book
                kDropping,
                // ... or in answer to one opened on the board
                kReplyTry, kReply, kReplyBack, kReplied,
                // A letter's photo sent on: the sheet comes over it and the book to pick from; and the ways back
                kPhotoSheet, kPhotoFromBook, kPhotoQuit,
                // "Add a Mii" on a sheet: the window of Miis comes, is up, and goes
                kMiiComes, kMiiUp, kMiiGoes };
    // What a pointer can be on; the calendar's 42 places follow.
    enum Target { kCal, kAdd, kWii, kArwL, kArwR, kCalBack, kAddBack, kBin, kSend, kPaper, kNigaoe, kMemo, kLetter, kAddress, kPlace0, kTargets = kPlace0 + 42 };
    struct Btn { const Anim* a = nullptr; Play p; int on0, on1, off0, off1, press0, press1; };

    void load();
    void enter(Mode mode);
    void erase();
    void post();                                      // the memo, onto the day shown
    bool under(int target, const Pointer& p);
    void focus(int target, bool on);
    void press(int target);
    void turn_day(int dir);
    void open_note(int i);
    void carry(bool input);                           // the note in a hand: moved, or put down
    u32 seconds_now() const;                          // of the console's clock, since 2000
    void turn_month(int dir);
    std::vector<Letter> letters(long day);            // the messages of a day, counted as day_number does
    void arrows(bool shown);                          // slides them in or out
    void set_dates();
    void set_months();
    void sheet(int which, const Mtx& m, float alpha); // the calendar's places, on one of its three sheets
    Projection flat() const;                           // for drawing a day on the sheet
    Btn* button(int target);
    bool monday_first() const { return s_.set.region == 2; }
    int first_column(long first_day) const;           // where the month's first day falls in the week

    Shared& s_;
    MainScreen* main_ = nullptr;
    std::unique_ptr<Layout> bar_, btn_, back_, cal_, place_, mail_;
    std::unique_ptr<Balloons> balloons_;
    BoardStore store_;
    MiiFaces faces_;
    MiiSelect miis_;
    bool mii_back_ = false;                           // the window of Miis was left by "Back"
    BoardNotes notes_;
    BoardSheet memo_, letter_, write_, post_;
    BoardSheet* writer_ = &write_;                    // the one being written on
    Friend to_;                                       // who the letter is for
    bool from_card_ = false;                          // the sheet lies over the book, not the book over it
    bool replyable_ = false;                          // the opened letter has a "Reply" button
    // The opened letter's photo: on the sheet, on its way up, up (with "Back" and "Send"), on its way back.
    enum Zoom { kOnSheet, kZoomIn, kZoomed, kZoomOut };
    Zoom zoom_ = kOnSheet;
    int zoom_t_ = 0;                                  // steps since the press that set it moving
    bool replying_ = false;                           // ... and the sheet over it is the answer
    bool photo_send_ = false;                         // ... or takes its photo to somebody
    bool stranger_ = false;                           // ... to someone no longer in the Address Book
    bool quick_bar_ = false;                          // the bar at twice its pace, until this change is over
    bool note_mode() const { return (mode_ >= kToNote && mode_ <= kFromAsk); }
    bool find_sender(const Letter& l);                // among the friends who have answered; into to_
    Keyboard keys_;
    AddressBook book_;
    bool cards_shown_ = false;                        // the three, while the book comes and goes
    bool book_right_ = false;                         // the bar has a right button for it
    std::string text_;                                // of the memo being written
    std::string posted_;                              // the path of the one just posted
    u32 chance_ = 0;                                  // for where it comes to lie
    int leaving_ = 0;                                 // frames the keyboard has been on its way down
    BoardSheet* read_ = &memo_;                      // the one in use
    int opening_ = 0;                                  // the note on its way to being read
    u32 kind_ = 0;                                     // ... and what sort it is
    Dialog ask_;                                       // "Erase this?"
    int holder_ = -1;                                  // the pointer holding a note
    float grab_x_ = 0, grab_y_ = 0;                    // ... and where it took hold, pixels
    float page_ = 0;                                  // how far apart two days lie on the board, layout units
    const Anim *scroll_ = nullptr, *change_ = nullptr, *mail_new_ = nullptr, *back_in_ = nullptr, *back_out_ = nullptr;
    const Anim *loop_ = nullptr, *end_l_ = nullptr, *end_r_ = nullptr, *ac_l_ = nullptr, *ac_r_ = nullptr;
    const Anim *sheet_ = nullptr, *week_ = nullptr;
    const Anim *ink_ = nullptr, *paper_ = nullptr, *mark_ = nullptr, *swell_ = nullptr, *flash_ = nullptr;
    const Anim *to_book_ = nullptr, *from_book_ = nullptr;          // the three cards, about the Address Book
    const Anim *mail_in_ = nullptr, *mail_out_ = nullptr, *grow_[3] = {}, *shrink_[3] = {};
    const Anim *pick_[2] = {}, *unpick_[2] = {};       // the memo's and the message's card, taken and given back
    Btn cal_b_, add_b_, wii_b_, calback_, addback_, bin_b_, post_b_, arw_l_, arw_r_;
    Play scroll_p_, change_p_, back_p_, loop_p_, endl_p_, endr_p_, acl_p_, acr_p_, sheet_p_, mail_p_, grow_p_[3], place_p_[42], flash_p_;
    Mtx sheet_at_;                                    // where the current sheet's places were last drawn
    Mode mode_ = kDay;
    int t_ = 0;                                       // frames since the mode began
    int day_ = 0;                                     // the day shown, counted from today
    int month_ = 0;                                   // the calendar's month, counted from January of year 0
    int turning_ = 0, turning_month_ = 0, pressed_place_ = -1;
    bool picked_ = false;                             // the calendar is leaving because of a day picked
    std::set<long> marked_;                           // the days with mail, of the months around the calendar's
    void mark_days();
    bool arrows_shown_ = false, over_[kTargets] = {};
};

}  // namespace mnw
