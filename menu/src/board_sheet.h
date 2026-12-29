// A message opened from the Message Board: it grows out of its note, and scrolls if it is long.
// Memos and e-mail are read on one sheet, letters from a Wii on another with the same parts.
#pragma once
#include "board_store.h"
#include "screen.h"

namespace mnw {

class BoardSheet {
public:
    explicit BoardSheet(Shared& s) : s_(s) {}
    void load(const Arc& board, const std::string& layout);
    void open(const Letter& letter);                  // starts growing out of its place on the board
    void close();                                     // ... and goes back into it
    bool shown() const { return shown_; }
    // One frame. Pointing: the arrows answer the pointers and the direction keys.
    void step(bool input);
    void draw();

private:
    void scroll(int dir);
    bool on_arrow(int which, const Pointer& p);       // 0 up, 1 down
    bool arrow_there(int which) const;

    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    const Anim *in_ = nullptr, *out_ = nullptr, *appear_ = nullptr, *loop_ = nullptr;
    const Anim *on_[2] = {}, *off_[2] = {}, *press_[2] = {};
    Play fly_, appear_p_, loop_p_, focus_[2], press_p_[2];
    bool shown_ = false, closing_ = false, over_[2] = {};
    int lines_ = 1, t_ = 0;
    int piece_ = 1;                                   // ruled lines to one piece of the sheet's body
    float x_ = 0, y_ = 0;                             // where its note lies
    float body_y_ = 0, foot_y_ = 0;
    float at_ = 0, from_ = 0, to_ = 0;                // how far it is scrolled, layout units
    int moving_ = 0;                                  // frames of the scroll under way
};

}  // namespace mnw
