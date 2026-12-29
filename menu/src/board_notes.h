// The notes and envelopes lying on a day of the Message Board.
#pragma once
#include "board_store.h"
#include "screen.h"

namespace mnw {

class BoardNotes {
public:
    explicit BoardNotes(Shared& s) : s_(s) {}
    void load(const Arc& board);
    void show(std::vector<Letter> letters);           // a day's notes, lying there
    // The notes of the page coming into view: pasted on one after another, the newest first.
    void bring(std::vector<Letter> letters, int wait);
    void arrive();                                    // that page is the one shown now
    void step();
    // Draws the page shown, and the one coming, each dx layout units to the side.
    void draw(float dx, float next_dx);

private:
    struct Note { Letter letter; std::string label; int wait; Play play; int blink; };
    using Page = std::vector<Note>;                   // the oldest first: it lies under the others
    Page page(std::vector<Letter> letters, bool paste, int wait) const;
    void draw(const Page& notes, float dx);
    Shared& s_;
    std::unique_ptr<Layout> lyt_[3];                  // a memo, a yellow envelope, a white one
    const Anim *def_[3] = {}, *new_[3] = {}, *paste_[3] = {};
    Page now_, next_;
};

}  // namespace mnw
