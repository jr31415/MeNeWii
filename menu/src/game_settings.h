// The settings of a disc's game, a panel over its channel's blurred screen: a grid of the settings
// there are, and behind "Launch with patches" the options of the Riivolution mods on the SD card, in
// pages. MeNeWii's own; its window and buttons are the console's, from layout/common/dlgwdw.ash.
#pragma once
#include "riivolution.h"
#include "screen.h"

namespace mnw {

class GameSettings {
public:
    explicit GameSettings(Shared& s);                 // throws Error if the console's files lack something
    void open(const riiv::Disc& disc);
    void drop() { phase_ = kAway; }                   // gone at once
    bool active() const { return phase_ != kAway; }   // then it takes the input and is drawn over the screen
    enum Event { kNone, kClosed, kLaunch };
    Event step();                                     // one frame
    float shown() const;                              // how far it has come, 0 to 1: the screen behind blurs with it
    void draw();

private:
    enum Page { kList, kPatches };
    enum Phase { kAway, kComing, kUp, kPressed, kGoing };
    enum Id { kBack, kPatchesButton, kPrevious, kNextPage, kLaunchButton, kOption };    // kOption + its index in the section
    struct Button {
        int id;
        float x, y, width, scale;                     // its middle in layout units; its width before scaling
        std::string label;
        float font;                                   // height of the label's letters
        bool over = false;
        Play focus, press;
    };

    void show(Page page);                             // makes the page's buttons
    void add(int id, float x, float y, float width, float scale, const std::string& label, float font = 31.45f);
    Mtx place(const Button& b);                       // fits the layout's button to this one, and says where it goes
    void chosen(int id);
    void turn(int by);
    std::string choice(const riiv::Option& o) const;
    void write(const std::string& text, float x, float y, float height, int column, float alpha, float rise);   // column: 0 left, 1 middle, 2 right
    void line(float y, float alpha, float rise) const;

    Shared& s_;
    Layout lyt_;
    const Anim *off_, *on_, *press_;                  // the right-hand button's
    std::vector<Button> buttons_;
    Page page_ = kList;
    Phase phase_ = kAway;
    Event leaving_ = kClosed;                         // what the panel's going means
    int t_ = 0, pressed_ = -1;
    riiv::Disc disc_;
    riiv::Mods mods_;
    bool read_ = false;                               // the card has been looked through
    std::vector<std::pair<int, int>> pages_;          // each page of options: its section and first option
    int at_ = 0;                                      // the page on show
    std::string trouble_;
};

}  // namespace mnw
