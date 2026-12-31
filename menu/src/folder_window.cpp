#include "folder_window.h"

#include <cmath>

#include "tr.h"

namespace mnw {

namespace {
const char* const kWindow = "my_DialogWindow_a2";
constexpr float kOpacity = 0.92f;                     // of the window: the menu shows through it
// In layout units. The window's picture is clear for 15 units in from the top and bottom.
constexpr float kHigh = 420, kNarrow = 0.86f, kHalfWide = 222, kHalfSeen = kHigh / 2 - 15;
constexpr float kScale = 0.74f;                       // of a tile, against one of the menu's
constexpr float kAcross = 102, kDown = 78, kTopRow = 74;
constexpr float kTagY = 146;
constexpr float kButtonY = -151, kButtonX = 100, kButtonWide = 200, kButtonScale = 0.82f;
const char* const kSide[2] = {"A", "B"};
}  // namespace

FolderWindow::FolderWindow(Shared& s) : s_(s), lyt_(s.files.layout("dlgWdw"), kWindow, s.files.fonts), tag_(s) {
    const std::string n = kWindow;
    for (int b = 0; b < 2; b++) {
        on_[b] = lyt_.anim(n + "_FocusBtn_on", std::string("G_FocusBtn") + kSide[b]);
        off_[b] = lyt_.anim(n + "_FocusBtn_off", std::string("G_FocusBtn") + kSide[b]);
        press_[b] = lyt_.anim(n + "_SelectBtn_Ac", std::string("G_SelectBtn") + kSide[b]);
        if (!on_[b] || !off_[b] || !press_[b]) throw Error("the dialog window's animations are missing");
        for (const char* p : {"N_Btn%s0", "N_Btn%s", "B_Btn%s", "T_Btn%s"}) lyt_.at(fmt(p, kSide[b]));
    }
    for (const char* p : {"Shade", "N_Dialog", "W_Shade", "N_Base", "T_Dialog"}) lyt_.at(p);
    in_ = lyt_.anim(n + "_DialogIn");
    out_ = lyt_.anim(n + "_DialogOut");
    if (!in_ || !out_) throw Error("the dialog window's animations are missing");
    in_->apply((float)(in_->frames - 1));
    Pane& dialog = lyt_.at("N_Dialog");
    dialog.srt[Pane::X] = dialog.srt[Pane::Y] = 0;
    // The window is nine pieces, three by three, the corners 16 by 32, with its shadow 28 less high than
    // they are together; only the height is changed here, and the width as it is drawn.
    lyt_.at("W_Shade").srt[Pane::H] = kHigh - 28;
    for (int i = 0; i < 7; i++) {
        Pane& q = lyt_.at(fmt("Picture_%02d", i));
        if (i == 3) q.srt[Pane::H] = kHigh - 64;
        else q.srt[Pane::Y] = i < 3 ? kHigh / 2 - 32 : -(kHigh / 2 - 16);
    }
}

Mtx FolderWindow::tile(int i) const {
    const float adjust = s_.proj.adjust();
    const float x = kAcross * (i % kColumns - (kColumns - 1) / 2.0f), y = kTopRow - kDown * (i / kColumns);
    return Mtx::translate(x * adjust, y) * Mtx::scale(kScale * adjust, kScale);
}

bool FolderWindow::on_tile(int i, const Pointer& p) const {
    const Mtx at = tile(i);
    const float x = (p.x - s_.proj.cx) / s_.proj.kx, y = (s_.proj.cy - p.y) / s_.proj.ky;
    return std::fabs(x - at.m[0][3]) < 64 * at.m[0][0] && std::fabs(y - at.m[1][3]) < 48 * at.m[1][1];
}

bool FolderWindow::on_window(const Pointer& p) const {
    const float x = (p.x - s_.proj.cx) / s_.proj.kx, y = (s_.proj.cy - p.y) / s_.proj.ky;
    return std::fabs(x) < kHalfWide * s_.proj.adjust() && std::fabs(y) < kHalfSeen;
}

bool FolderWindow::on_button(Button b, const Pointer& p) {
    const Mtx at = place(b);
    return lyt_.hit(std::string("B_Btn") + kSide[b], p.x, p.y, s_.proj, at);
}

void FolderWindow::hover(Button b, bool on) { focus_[b].once(on ? on_[b] : off_[b]); }
void FolderWindow::press(Button b) { pressed_[b].once(press_[b]); }
void FolderWindow::step() {
    for (int b = 0; b < 2; b++) { focus_[b].next(); pressed_[b].next(); }
    window_.next();
    // Kept up each frame, as a name tag is for what the pointer rests on.
    if (!name_.empty()) tag_.point(name_, {0, kTagY, -274, 274, 1, 100000});
    tag_.step();
}

bool FolderWindow::pressing() const {
    for (const Play& p : pressed_) if (p.on && p.at < p.to) return true;      // until the flash's last frame
    return false;
}
void FolderWindow::release() { pressed_[0] = pressed_[1] = Play(); }

void FolderWindow::open(const std::string& name) {
    tag_.clear();
    name_ = name;
    release();
    focus_[0] = focus_[1] = Play();
    window_.once(in_);
}
void FolderWindow::close() { window_.once(out_); }

// The pop-up window's two buttons, each made as wide as is wanted and put to its side under the channels.
Mtx FolderWindow::place(Button b) {
    const char* const side = kSide[b];
    off_[b]->apply((float)(off_[b]->frames - 1));
    lyt_.at(fmt("N_Btn%s_Ac", side)).alpha(0);
    focus_[b].apply();
    pressed_[b].apply();
    for (const char* n : {"N_Btn%s0", "N_Btn%s"}) { Pane& p = lyt_.at(fmt(n, side)); p.srt[Pane::X] = p.srt[Pane::Y] = 0; }
    const float middle = kButtonWide - 64;
    for (const char* kind : {"Btn%s%d", "Btn%s%d_Shade", "Btn%s_Ac%d"})
        for (int piece = 0; piece < 3; piece++)
            if (Pane* p = lyt_.pane(fmt(kind, side, piece))) {
                if (piece == 1) p->srt[Pane::W] = middle;
                else p->srt[Pane::X] = (piece ? 1 : -1) * middle / 2;
            }
    lyt_.at(fmt("T_Btn%s", side)).srt[Pane::W] = kButtonWide - 16;
    lyt_.at(fmt("B_Btn%s", side)).srt[Pane::W] = kButtonWide + 6;
    const Mtx m = lyt_.world(fmt("N_Btn%s", side), s_.proj);
    const float x = (b == kBack ? -kButtonX : kButtonX) * s_.proj.adjust();
    return Mtx::translate(x - kButtonScale * m.m[0][3], kButtonY - kButtonScale * m.m[1][3]) * Mtx::scale(kButtonScale, kButtonScale);
}

Mtx FolderWindow::draw(const Mtx& view) {
    const Projection& p = s_.proj;
    // The window's own way of coming and going says how dark the shade is and how far off its place the
    // window stands. Its contents are drawn by the caller, so the offset is taken off the layout.
    window_.apply();
    float& off = lyt_.at("N_Dialog").srt[Pane::Y];
    const Mtx seen = view * Mtx::translate(0, off);
    off = 0;
    lyt_.draw_only("Shade", p, Mtx());
    const Mtx narrow = seen * Mtx::scale(kNarrow, 1);
    lyt_.draw_only("W_Shade", p, narrow);
    lyt_.draw_only("N_Base", p, narrow, kOpacity);
    for (const Button b : {kBack, kSettings}) {
        const Mtx at = seen * place(b);
        lyt_.set_text(std::string("T_Btn") + kSide[b], tr(b == kBack ? Tr::kBack : Tr::kPanelTitle, s_.set.language));
        lyt_.draw_only(std::string("N_Btn") + kSide[b] + "0", p, at);
    }
    tag_.draw(seen);
    return seen;
}

void FolderWindow::draw_hint(const Mtx& view, const std::string& hint) {
    Pane& q = lyt_.at("T_Dialog");                    // the pop-up window's own words, in its middle
    lyt_.set_text("T_Dialog", hint);
    q.srt[Pane::X] = q.srt[Pane::Y] = 0;
    lyt_.draw_only("T_Dialog", s_.proj, view * Mtx::translate(0, -4) * Mtx::scale(0.8f * s_.proj.adjust(), 0.8f));
}

}  // namespace mnw
