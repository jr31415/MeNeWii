// The Message Board's Address Book: a cover with the console's Wii number, twenty pages of five friends
// each, and a friend's card, from the console's own layout/common/board.ash. The bar's buttons under it
// belong to the board, which this tells what to do with them. Timings were measured on the console.
#pragma once
#include "dialog.h"
#include "friends.h"
#include "keyboard.h"
#include "mii_select.h"

namespace mnw {

class AddressBook {
public:
    struct Board {                                    // what the book asks of the board it lies on
        std::function<void(float from, float to)> bar;    // plays that part of the bar's change-over
        std::function<void(bool shown)> arrows;           // slides the side arrows in or out
        std::function<void(bool back)> cards;             // the three cards, away or back again
        std::function<void(const std::string& back, const std::string& right)> words;    // on the bar's two buttons
    };
    AddressBook(Shared& s, Keyboard& keys, Dialog& ask, MiiSelect& miis, MiiFaces& faces, Board board);
    bool load(const Arc& board);                      // false: the console's files lack something
    void open();                                      // from its card among the three
    // To pick who a letter goes to: it slides in from the side over the sheet, only those who have
    // answered can be pressed, and it goes again on one of them or on "Back".
    void choose(bool photo = false);                  // picking whom a letter is for; a photo goes only to a Wii
    const Friend* chosen() const { return choosing_ && picked_ >= 0 ? &friends_.at(picked_) : nullptr; }
    bool picking() const { return choosing_ && picked_ >= 0; }
    // "Send Message" on a friend's card: once the card is away the book stays in the dark, and the board
    // lays a letter to them over it, until it says the letter has gone, or been given up.
    const Friend* writes() const { return mode_ == kAway ? &friends_.at(chosen_) : nullptr; }
    void returned(bool sent) { sent_ = sent; enter(kReturn); }
    bool step(bool input);                            // one frame; true once it is shut and gone
    // The window of Miis, over a card: its "Back" is the bar's other left button. The board steps and
    // draws the window, and tells who was pressed in it.
    bool picking_mii() const { return mode_ == kMiiComes || mode_ == kMiiUp || mode_ == kMiiGoes; }
    bool mii_up() const { return mode_ == kMiiUp; }
    void mii_picked(const Bytes& mii);
    void draw_under();                                // the book, and the dark over it: under the bar
    void draw_over();                                 // the card and the nickname's window

    // The bar's buttons and the arrows: whether they answer, and what pressing them does.
    bool back_there() const;
    bool right_there() const;
    bool turnable() const { return mode_ == kBook; }
    bool arrows_live() const { return mode_ == kBook || mode_ == kTurn; }  // pointed at, that is
    void back();
    void right();
    void turn(int dir);

private:
    enum Mode { kOpening, kBook, kTurn, kClosing, kToCard, kCard, kFromCard, kToAsk, kAsk, kNo, kYes, kErased, kGone, kTesting, kToSend, kToName, kName, kKeys, kFromName,
                // "Register": see address_add.cpp
                kRegAsk, kRegChoose, kRegLeave, kRegGrow, kRegCard, kRegKeys, kRegSwap, kRegShrink, kRegAdd, kRegAdded, kRegUndo, kRegTold, kRegDone,
                // Choosing who to write to
                kChoosing, kPicked, kChooseBack,
                // Writing from a friend's card
                kSendOff, kAway, kReturn,
                // Picking a Mii, for a new friend or one with a card up
                kMiiComes, kMiiUp, kMiiGoes };
    Mode after_test_ = kBook;                         // where "Register" or "Send Message" leaves the book
    static constexpr int kRows = 5, kPages = 20, kButtons = 4;    // buttons of the card, the greyed one among them

    void enter(Mode mode);
    void online(Mode then);
    int place(int row) const { return (page_ - 1) * kRows + row; }
    void fill();                                      // the two pages' names
    void rows_rest();                                 // nothing pointed at
    void draw_book();
    void draw_card();
    bool load_add(const Arc& board);
    void start_add();
    void step_add(bool input);
    void write_step();
    void parts(int step, bool (&on)[4]) const;
    void show_parts();
    bool step_done() const;
    void bar_now();
    void swap_to(int step);
    void type_entry();
    void take_entry();
    void pick_mii(bool for_card);                     // for a friend who is there already, or one being added
    void step_mii();
    void show_face(Layout& l, const std::string& pane, const Bytes& id);    // or the empty head

    Shared& s_;
    Keyboard& keys_;
    Dialog& ask_;
    MiiSelect& miis_;
    MiiFaces& faces_;
    Bytes places_;                                    // the console's Miis, as its database has them
    Bytes new_mii_, card_mii_;                        // identities: the new friend's, and whoever's card shows
    bool for_card_ = false;                           // the window was asked for from a friend's card
    bool mii_back_ = false;                           // and is going again with nobody picked
    Board board_;
    FriendList friends_;
    std::unique_ptr<Layout> book_, card_, name_;
    const Anim *grow_ = nullptr, *shrink_ = nullptr, *turn_ = nullptr, *cover_ = nullptr;
    // By row: come onto, left, pressed; then the same for one still waiting.
    const Anim* row_[kRows][6] = {};
    const Anim* grey_[kRows] = {};
    const Anim *card_in_ = nullptr, *card_out_ = nullptr, *msg_in_ = nullptr, *msg_out_ = nullptr;
    // By button: come onto, left, pressed, shrunk away, grown again.
    const Anim* button_[kButtons][5] = {};
    const Anim *name_in_ = nullptr, *name_out_ = nullptr;
    Play fly_, turn_p_, row_p_[kRows], card_p_, msg_p_, button_p_[kButtons], name_p_;

    Mode mode_ = kBook;
    int t_ = 0;                                       // frames in this mode
    int page_ = 0;                                    // 0 is the cover
    int leaf_ = 0;                                    // the page on the leaf that is turning
    int turning_ = 0;                                 // which way
    bool all_ = false;                                // the whole book's leaves turn: between cover and last page
    int chosen_ = -1;                                 // the friend whose card is up: the place in the list
    int over_row_ = -1;
    bool over_button_[kButtons] = {};
    int pressed_ = -1;                                // the card's button on its way somewhere
    int dark_[2] = {};                                // how dark the book, and the card under the window: 0 to 10
    int darkening_[2] = {};                           // +1, -1
    bool card_shown_ = false, name_shown_ = false;
    bool choosing_ = false;
    bool photo_ = false;                              // ... and what is to be sent is a photo
    int why_ = 0, why_in_ = 0;                        // why a grey name cannot be picked, and when it is said
    bool greyed(const Friend& f) const { return !f.confirmed || (choosing_ && photo_ && !f.wii); }
    bool sent_ = false;                               // the letter written from a card went off
    int picked_ = -1;                                 // who was pressed, when choosing
    std::unique_ptr<Layout> header_;                  // "Choose an address", across the top
    const Anim *slide_in_ = nullptr, *slide_out_ = nullptr, *header_in_ = nullptr, *header_out_ = nullptr;
    Play header_p_;
    std::string nickname_;

    // "Register"
    std::unique_ptr<Layout> choice_;                  // "Wii" or "Others"
    const Anim *choice_in_ = nullptr, *choice_out_ = nullptr, *over_[2][3] = {};
    const Anim *word_in_[4] = {}, *word_out_[4] = {};  // the card's question, answer, hint and Mii
    Play choice_p_, choice_btn_p_[2], word_p_[4];
    bool choice_shown_ = false, choice_over_[2] = {};
    bool wii_ = true;                                 // a Wii, or an e-mail address
    int step_ = 0, to_ = 0;                           // the card asks: the address, the nickname, the Mii
    std::string entry_, new_name_;
    bool entry_ok_ = false, typed_ = false, saved_ = false;
    FriendList::Refusal refused_ = FriendList::kNone;
};

}  // namespace mnw
