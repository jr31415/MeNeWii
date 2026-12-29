// The console's pop-up window, from its own layout/common/dlgwdw.ash: a message with one or two buttons
// over the darkened screen. It rises into place from below, and leaves upwards once a button has had its say.
// Without buttons it is a notice, which stays until whoever put it up takes it away.
#pragma once
#include "screen.h"

namespace mnw {

class Dialog {
public:
    explicit Dialog(Shared& s);
    bool load();                                      // false: the console's files lack something
    void forget() { plain_.reset(); }                 // the language has changed: loaded anew
    void open(const std::string& message, const std::string& left, const std::string& right);
    // One button: chosen() is then 1. A long message is written in smaller letters.
    void open(const std::string& message, const std::string& button, bool small = false);
    // A question above, and two answers on a band below, the screen not darkened: chosen() 0 the left, 1 the right.
    // Without a question, only the band. quits: which answer sounds as turning back.
    void ask(const std::string& question, const std::string& left, const std::string& right, int quits = 0);
    // Without a time the notice stays; with one it chimes, and leaves by itself after that many frames.
    void notice(const std::string& message, int frames = 0);
    void drop() { phase_ = kAway; }                   // gone at once
    // A window with pages. A button's press leaves it up: step() says true, and turn() writes the next
    // page on it or close() sends it away. left "": no left button, the other where it is.
    void open_pages(const std::string& message, const std::string& left, const std::string& right);
    void turn(const std::string& message, const std::string& left, const std::string& right);
    void close();
    float ink() const { return ink_; }                // how much of the words shows: less while a page turns
    Mtx place() const;                                // where the window is now, for pictures put into it
    bool active() const { return phase_ != kAway; }   // then it takes the input and is drawn over the screen
    bool step(bool input);                            // one frame; true once it has gone again
    int chosen() const { return chosen_; }            // the button that sent it away: 0 the left one, 1 the right or only one
    void draw();

private:
    enum Phase { kAway, kComing, kUp, kPressed, kGoing, kNotice, kFading, kHeld, kTurnOut, kTurnIn };

    // A window with buttons: with two of them, or with one, which the file has where the right one goes.
    struct Window {
        std::unique_ptr<Layout> lyt;
        const Anim *in = nullptr, *out = nullptr, *over[2] = {}, *off[2] = {}, *press[2] = {};
    };
    void load(Window& w, const std::string& name, int first);
    void open(Window& w, const std::string& message);

    Shared& s_;
    Window one_, two_, question_;
    Window* w_ = nullptr;                             // the one that is up
    int first_ = 0;                                   // its first button: 1 where there is only the right one
    int quits_ = 0;                                   // ... and the one that sounds as turning back
    std::unique_ptr<Layout> plain_;                   // the window without buttons
    const Anim *plain_in_ = nullptr, *plain_out_ = nullptr;
    int left_ = 0;                                    // frames a timed notice still stays
    Play window_, button_[2];
    Phase phase_ = kAway;
    int chosen_ = -1;
    bool on_[2] = {};                                 // a pointer is on that button
    void words(float how_much, bool left_too);
    void write(const std::string& left, const std::string& right);
    bool paged_ = false, left_new_ = false;
    float ink_ = 1;
    int turned_ = 0;                                  // frames of the page's turning
    std::string next_[3];
};

}  // namespace mnw
