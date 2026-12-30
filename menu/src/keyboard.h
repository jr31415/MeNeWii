// The console's software keyboard, from its own layout/common/sofkeybd.ash: it slides up over a
// screen to fill in one line of text, with letters laid out like a typewriter's or on a telephone's
// keypad, or with just the figures for a number. What it does and when was measured on the console.
// A Japanese console's nickname has kana as well: a table of them, a typewriter that spells them
// from romaji, and a telephone's keypad of them.
// A keyboard on a USB port types into it too: Enter is its OK and Escape its Quit.
#pragma once
#include "candidate_box.h"
#include "keyboard_tables.h"
#include "language_window.h"
#include "sign_window.h"

namespace mnw {

// The text cursor swells and fades; this is its opacity, frame by frame.
inline constexpr u8 kCaretBlink[45] = {0, 0, 0, 5, 10, 17, 26, 36, 47, 60, 73, 88, 102, 116, 130, 143, 156, 167, 178, 187, 194, 199, 203, 203, 203, 201, 196, 190, 182, 173,
                                  162, 150, 137, 123, 109, 95, 80, 67, 54, 42, 31, 21, 14, 7, 2};

class Keyboard {
public:
    struct Field {
        std::string text;                             // what is in it so far
        std::string prompt;                           // shown in grey while it is empty
        int max = 10;                                 // characters it takes
        bool digits = false;                          // a number: the keypad with just the figures
        bool two_lines = false;                       // the console's box of two lines of smaller letters
        bool masked = false;                          // a secret: shown as asterisks
        bool dot = false;                             // the figures, with a full stop: an address
        bool kana = false;                            // a name: a Japanese console offers kana for it
        bool page = false;                            // a memo: no box of its own, the screen shows what is typed;
        bool number_groups = false;                   // a Wii's number: figures in four boxes of four
        bool mail = false;                            // an e-mail address: the typewriter and nothing else
    };                                                // (a page: Enter starts a new line, "Back" keeps it all)

    explicit Keyboard(Shared& s);
    bool load();                                      // false: the console's files lack something
    void forget() { keys_.reset(); }                  // the language has changed: loaded anew
    void open(const Field& field);                    // it comes up a moment later; it is heard at once
    bool active() const { return phase_ != kAway; }   // then it takes the input and is drawn over the screen
    bool step(bool input);                            // one frame; true once it has gone again
    bool confirmed() const { return confirmed_; }     // it went with OK: text() is the new line
    std::string text() const;
    std::string typed() const;                        // text(), and the letters still under way
    // With the bar of words open, what has been typed since the last word is still a question to it:
    // the last `red` letters of typed() are shown in red, and `rest`, the end of a word pointed at
    // on the bar, after them: in green while it is pointed at, in grey afterwards.
    struct Composing { size_t red = 0; std::string rest; bool live = false, past = false; };     // past: the cursor follows the rest
    Composing composing() const;
    float risen() const;                              // how far up it is, 0 to 1
    bool going() const { return phase_ == kGoing; }   // on its way down
    void draw();

private:
    enum Phase { kAway, kAsked, kComing, kUp, kGoing };
    // What a button does; which of its kind is in Button::n.
    enum Do { kQuit, kOk, kToTypewriter, kToKeypad, kChar, kDelete, kShift, kCaps, kSpace, kKana, kMark, kScript, kRoma, kTab, kPad, kPadMode, kPadCase, kEnter, kPredict, kSign };
    struct Button {                                   // anything that can be pointed at and pressed
        Do what;
        int n;
        Layout* lyt;
        std::string pane, bound;                      // its picture, and where the pointer counts
        std::string stem, model;                      // its animations, and the pane they are made for
        Play play;
        bool over = false, lit = false;               // lit: switched on (shift, caps, the chosen view)
        bool off = false;                             // not there this time
    };

    void animate(Button& b, const char* which);
    void light(Button& b, bool on);
    void hover();
    void press(int i);
    void type(u32 c);
    void erase();
    void finish(bool ok);                             // OK or Quit
    void commit();                                    // the letters under way become letters like the others
    bool suggesting() const;                          // letters typed now go to the dictionary
    void ask();                                       // puts what has been typed to it
    void take(const std::u32string& word);            // a word goes into the line
    void take_word();                                 // ... what has been typed, as it shows
    std::u32string shown_word() const;                // as it shows: typed, or what the number keys make
    int dictionary() const;                           // eZiText's number of the language in use
    void romaji(char c);                              // one more letter towards a kana
    void put(const char32_t* kana);                   // ... which it has become
    void arrange();                                   // shows the panes of the view and mode that are up
    void marks(bool at_once = false);                 // which of the kana marks the last letter can take
    KeyLayout layout() const;                         // the typewriter's letters: the console's language's
    u32 ascii(int key) const;                         // what a key of the typewriter gives now
    void language_keys();                             // shows the keys this language has, and how they are marked
    std::u32string taps(int key) const;               // what presses of a key of the keypad go through
    void letters();                                   // what the keys show
    void remember();
    const std::u32string& chosen() const;             // of the words on offer, by number
    void show_text();
    std::vector<Button*> shown();                     // the buttons of the view that is up
    std::vector<std::vector<Button>*> lists() { return {&tools_, &typewriter_, &grid_, &tabs_, &keypad_}; }

    Shared& s_;
    std::unique_ptr<Layout> back_, bar_, one_line_, two_line_, keys_, pad_;
    Layout* box_ = nullptr;                           // whichever of the two boxes is in use
    const char* text_pane_ = "T_2l_TextBox";          // its typed line, and its prompt
    const char* title_pane_ = "T_title_text";
    bool korea_ = false;                              // a Korean console's keyboard
    bool two_lines_ = false, masked_ = false, page_ = false, groups_ = false, mail_ = false;
    float line_width_ = 0;                            // of the typed text's last line...
    int row_ = 0;                                     // ... and which line that is
    std::vector<Button> tools_, typewriter_, grid_, tabs_, keypad_;
    bool japan_ = false;                              // a Japanese console...
    bool jp_ = false;                                 // ... and a field that takes kana
    bool abc_ = false, kata_ = false;                 // the typewriter in place of the table; katakana
    int roma_ = 1;                                    // what the typewriter's letters make: 0 themselves, 1 hiragana, 2 katakana
    std::string pending_;                             // romaji not yet a kana
    Phase phase_ = kAway;
    int t_ = 0;                                       // frames in this phase
    int blink_ = 0;
    std::vector<u32> line_;
    int max_ = 10;
    bool confirmed_ = false, digits_ = false, dot_ = false;
    bool phone_ = false, shift_ = false, caps_ = false;
    int mode_ = 0;                                    // of the keypad: Abc, abc, ABC, 123; with kana あいう, アイウ, Abc, 123
    int tap_key_ = -1, tap_ = 0, tap_age_ = 0;        // the keypad letter under way: its key, which one, how old
    bool tap_upper_ = false;                          // and whether it began as a capital
    int erasing_ = 0;                                 // frames Backspace has been held
    int eraser_ = -1;                                 // whose remote holds it
    int key_held_ = 0;                                // frames a USB keyboard's Backspace has been down
    SignWindow signs_;                                // over a memo's keys
    CandidateBox bar_of_words_;
    LanguageWindow languages_;
    bool has_words_ = false;                          // there is a dictionary, and this is a memo
    std::u32string word_;                             // typed since the last word: letters, or the number keys' codes
    size_t choice_ = 0;                               // by number: which of the words on offer is meant
    bool memo_ = false;                               // a Western memo's keyboard, left as it was last
    std::vector<std::u32string> offers_;              // what the dictionary makes of it
    bool by_number_ = false;                          // word_ holds codes of number keys
};

}  // namespace mnw
