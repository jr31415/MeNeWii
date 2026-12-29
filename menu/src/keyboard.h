// The console's software keyboard, from its own layout/common/sofkeybd.ash: it slides up over a
// screen to fill in one line of text, with letters laid out like a typewriter's or on a telephone's
// keypad, or with just the figures for a number. What it does and when was measured on the console.
// A keyboard on a USB port types into it too: Enter is its OK and Escape its Quit.
#pragma once
#include "screen.h"

namespace mnw {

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
    };

    explicit Keyboard(Shared& s);
    bool load();                                      // false: the console's files lack something
    void forget() { keys_.reset(); }                  // the language has changed: loaded anew
    void open(const Field& field);                    // it comes up a moment later; it is heard at once
    bool active() const { return phase_ != kAway; }   // then it takes the input and is drawn over the screen
    bool step(bool input);                            // one frame; true once it has gone again
    bool confirmed() const { return confirmed_; }     // it went with OK: text() is the new line
    std::string text() const;
    void draw();

private:
    enum Phase { kAway, kAsked, kComing, kUp, kGoing };
    struct Button {                                   // anything that can be pointed at and pressed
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
    void commit();                                    // the keypad's letter under way becomes a letter like the others
    void letters();                                   // what the keys show
    void show_text();
    std::vector<Button*> shown();                     // the buttons of the view that is up

    Shared& s_;
    std::unique_ptr<Layout> back_, bar_, one_line_, two_line_, keys_, pad_;
    Layout* box_ = nullptr;                           // whichever of the two boxes is in use
    const char* text_pane_ = "T_2l_TextBox";          // its typed line, and its prompt
    const char* title_pane_ = "T_title_text";
    bool korea_ = false;                              // a Korean console's keyboard
    bool two_lines_ = false, masked_ = false;
    float line_width_ = 0;                            // of the typed text's last line...
    int row_ = 0;                                     // ... and which line that is
    std::vector<Button> tools_, typewriter_, keypad_;
    Phase phase_ = kAway;
    int t_ = 0;                                       // frames in this phase
    int blink_ = 0;
    std::vector<u32> line_;
    int max_ = 10;
    bool confirmed_ = false, digits_ = false, dot_ = false;
    bool phone_ = false, shift_ = false, caps_ = false;
    int mode_ = 0;                                    // of the keypad: Abc, abc, ABC, 123
    int tap_key_ = -1, tap_ = 0, tap_age_ = 0;        // the keypad letter under way: its key, which one, how old
    int erasing_ = 0;                                 // frames Backspace has been held
    int eraser_ = -1;                                 // whose remote holds it
    int key_held_ = 0;                                // frames a USB keyboard's Backspace has been down
};

}  // namespace mnw
