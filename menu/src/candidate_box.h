// The keyboard's bar of words from the dictionary, above the keys of a memo, with the button that
// opens and shuts it (fs_VK_predictInput_a in sofkeybd.ash). It shows what it is given; a word
// pointed at is offered to be shown on the page, and one pressed is taken.
#pragma once
#include <string>
#include <vector>

#include "screen.h"

namespace mnw {

class CandidateBox {
public:
    explicit CandidateBox(Shared& s) : s_(s) {}
    void load(const Arc& keys);                       // the keyboard's archive; throws what Layout throws
    void reset(bool on);                              // as the keyboard comes up: open or shut at once
    void set_words(std::vector<std::u32string> words);       // from the first
    void bare() { bare_ = on_; }                      // empty, and with both arrows, as after it opens
    int pointed() const { return pointed_; }          // the word last pointed at since the words came; -1
    bool on() const { return on_; }                   // words are wanted
    enum Act { kNothing, kTurned, kPicked };          // kTurned: opened or shut, see on()
    Act step(bool input);
    const std::u32string& picked() const { return picked_; }
    // The word last pointed at, and whether it is pointed at still; empty after new words.
    const std::u32string& preview() const { return preview_; }
    bool preview_live() const { return live_ >= 0; }
    void draw(const Mtx& at, float alpha);

private:
    static constexpr int kPanes = 20;
    enum State { kNormal, kFocusIn, kRollOver, kFocusOut, kPushed, kStates };
    // A button's animations, and which of them it is in.
    struct Anm {
        const Anim* a[kStates] = {};
        State state = kNormal;
        Play play;
        void start(State s) { state = s; if (a[s]) play.start(a[s], 0, (float)a[s]->frames); }
        void over(bool on);
        void next();
    };
    void place();                                     // the words' panes, for how far the bar is along
    float width_of(int i) const { return widths_[i]; }
    float margin() const;
    float squeeze() const;                            // what a 16:9 screen does to widths
    int next_page(int from) const;                    // -1: there is none
    int previous_page(int from) const;
    void scroll_to(int word);
    bool can_go(int dir) const;

    Shared& s_;
    std::unique_ptr<Layout> lyt_;
    const Anim *open_ = nullptr, *shut_ = nullptr, *stand_ = nullptr, *button_push_[2] = {};
    Play window_, button_;
    Anm text_[kPanes], arrow_[2], toggle_[2];         // toggle: 0 the button that opens, 1 the one that shuts
    bool on_ = false;
    int swap_ = 0;                                    // frames until the button shows its other face
    bool shown_on_ = false;                           // which face it has
    std::vector<std::u32string> words_;
    std::vector<float> widths_;
    int base_ = 0;                                    // the first word of the page
    float offset_ = 0, to_offset_ = 0;                // sliding to another page
    int slide_ = 0, to_base_ = 0;
    int first_ = 0, last_ = -1;                       // the words that have panes
    bool more_ = false;                               // some are past the right end
    int live_ = -1, pointed_ = -1;                    // the word pointed at, and last pointed at
    bool bare_ = false;
    std::u32string preview_, picked_;
};

}  // namespace mnw
