// "Add a Mii": the window of the console's Miis that grows out of a sheet's button, ten to a page, from
// the menu's own layout/common/faceSel.ash. How it behaves was read in koopthekoopa/wii-ipl
// (iplFaceSelect.cpp); the timings were measured on the Wii Menu.
#pragma once
#include "mii.h"
#include "screen.h"

namespace mnw {

class MiiSelect {
public:
    MiiSelect(Shared& s, MiiFaces& faces) : s_(s), faces_(faces) {}
    void load();                                      // the window's files, ahead of need
    // Reads the console's Miis (RFL_DB.dat) afresh. False if it has none, or the menu lacks the window.
    bool read();
    // What asked for it: a memo or letter's sheet, the card of a friend being added, or a friend's face.
    enum Way { kSheet, kNewFriend, kChange };
    void open(Way way = kSheet);                      // grows out of the button
    void close();                                     // goes back into it
    bool shown() const { return shown_; }
    // One frame. The place among the Miis of the one just pressed, or -1.
    int step(bool input);
    void draw();
    // A Mii as it goes with a message: its 74 bytes, marked as the console marks them.
    const Bytes& mii(int i) const { return miis_[i]; }
    static std::string name(const Bytes& mii);        // UTF-8

private:
    static constexpr int kFaces = 10;
    bool more(int dir) const;                         // is there a Mii on a page that way?
    void ask(int page);                               // has its faces made
    bool made(int page);                              // ... all of them?
    void fill(const char* which, int page);           // puts a page's faces on one of the three sets of places
    void turn(int dir);
    bool over(int target, const Pointer& p);
    void show_page_number();

    Shared& s_;
    MiiFaces& faces_;
    std::vector<Bytes> miis_;
    std::unique_ptr<Layout> lyt_;
    std::unique_ptr<Balloons> names_;
    const Anim* way_[3][2] = {};                      // by way: in, out
    const Anim *in_ = nullptr, *out_ = nullptr, *left_ = nullptr, *right_ = nullptr, *number_ = nullptr, *loop_ = nullptr;
    const Anim *on_[kFaces] = {}, *off_[kFaces] = {};
    // The two arrows, left and right: come onto, left, pressed, appearing, going.
    const Anim* arrow_[2][5] = {};
    Play fly_, turn_, number_p_, loop_p_, face_p_[kFaces], arrow_p_[2], press_p_[2], there_p_[2];
    bool shown_ = false, closing_ = false, over_[kFaces + 2] = {}, arrow_there_[2] = {};
    int page_ = 0, turning_ = 0, t_ = 0;
    bool loading_ = false;                            // a page turn waiting for its faces
};

}  // namespace mnw
