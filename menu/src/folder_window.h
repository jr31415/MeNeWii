// An open folder: a window over the menu that lets it show through, with the folder's channels in it
// in four columns, its name in the menu's name tag above them and "Back" and "Settings" below. The
// window, its buttons, the darkened screen behind it and the way it comes and goes are the console's
// pop-up window's (layout/common/dlgwdw.ash); the shape of the places is the menu's own.
#pragma once
#include "screen.h"

namespace mnw {

class FolderWindow {
public:
    explicit FolderWindow(Shared& s);                 // throws Error if the console's files lack something
    static constexpr int kColumns = 4;
    enum Button { kBack, kSettings };                 // left and right

    Mtx tile(int i) const;                            // where the i-th channel of a page is, and how large
    bool on_tile(int i, const Pointer& p) const;
    bool on_window(const Pointer& p) const;
    bool on_button(Button b, const Pointer& p);
    void hover(Button b, bool on);
    void press(Button b);
    bool pressing() const;                            // a button is still flashing
    void release();                                   // ... and once it has had its say, it is as before
    bool moving() const { return !window_.done(); }   // coming or going: the pointers do nothing
    void step();

    void open(const std::string& name);               // rises from below, as the pop-up window does ...
    void close();                                     // ... and leaves upwards
    void rename(const std::string& name) { name_ = name; }

    // The window itself and the shade behind it, seen by `view`. What is in it is drawn over it, seen by
    // what this returns.
    Mtx draw(const Mtx& view);
    void draw_hint(const Mtx& view, const std::string& hint);      // in an empty one, where its places would be

private:
    Mtx place(Button b);

    Shared& s_;
    Layout lyt_;
    const Anim *off_[2], *on_[2], *press_[2];
    const Anim *in_, *out_;
    Play focus_[2], pressed_[2], window_;
    Balloons tag_;
    std::string name_;
};

}  // namespace mnw
