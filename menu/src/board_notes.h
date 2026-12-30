// The notes and envelopes lying on a day of the Message Board.
#pragma once
#include "board_store.h"
#include "mii.h"
#include "screen.h"

namespace mnw {

// A letter's photo as the menu keeps it, decoded: null if there is none, or it cannot be read, or it is
// larger than the board shows. w, h: its size.
Tex photo_texture(const Bytes& odh, int& w, int& h);
// ... and as its envelope wears it: 64 x 48, whatever its shape, as the menu makes it.
Tex photo_stamp(const Bytes& odh);

class BoardNotes {
public:
    BoardNotes(Shared& s, MiiFaces& faces) : s_(s), faces_(faces) {}
    void load(const Arc& board);
    void show(std::vector<Letter> letters);           // a day's notes, lying there
    void add(Letter letter, int wait);                // one more, pasted onto the page shown
    // The notes of the page coming into view: pasted on one after another, the newest first.
    void bring(std::vector<Letter> letters, int wait);
    void arrive();                                    // that page is the one shown now
    void step();
    // The note of the page shown that a pointer at (sx, sy) is on, the one on top first; -1: none.
    int under(float sx, float sy);
    const Letter& letter(int i) const { return now_[i].letter; }
    void remove(int i) { now_.erase(now_.begin() + i); pointed_ = taken_ = held_ = -1; }
    // The pointer has come to rest on it (-1: on none). It goes on top: returns where it is now.
    int point(int i);
    // Picked up, a note goes where the hand goes: (dx, dy) is how far that has gone, layout units. Let
    // go, it lies there, brought within the board. drop returns it if it lies somewhere new.
    void hold(int i);
    void carry(float dx, float dy);
    const Letter* drop();
    void take(int i);                                 // it opens: its note fades into the view
    void put_back();                                  // ... and comes back
    // Draws the page shown, and the one coming, each dx layout units to the side.
    void draw(float dx, float next_dx);

private:
    struct Note { Letter letter; std::string label; int wait; Play play; int blink; Tex stamp; };
    using Page = std::vector<Note>;                   // as they lie: each over those before it
    Page page(std::vector<Letter> letters, bool paste, int wait) const;
    void draw(const Page& notes, float dx);
    Shared& s_;
    MiiFaces& faces_;
    std::unique_ptr<Layout> lyt_[3];                  // a memo, a yellow envelope, a white one
    const Anim *def_[3] = {}, *new_[3] = {}, *paste_[3] = {};
    const Anim *in_[3] = {}, *out_[3] = {}, *take_[3] = {}, *back_[3] = {};
    int pointed_ = -1, taken_ = -1, held_ = -1;
    float from_x_ = 0, from_y_ = 0;                   // where the one held lay
    Page now_, next_;
};

}  // namespace mnw
