#include "dialog.h"

namespace mnw {

namespace {
const char* const kButton[2] = {"A", "B"};
}  // namespace

Dialog::Dialog(Shared& s) : s_(s) {}

void Dialog::load(Window& w, const std::string& name, int first) {
    w.lyt.reset(new Layout(s_.files.layout("dlgWdw"), name, s_.files.fonts));
    // The console has the buttons' words in the middle of them, lower than the file does.
    for (const char* n : {"T_BtnA", "T_BtnB"})
        if (Pane* p = w.lyt->pane(n)) p->srt[Pane::Y] = 1;
    w.in = w.lyt->anim(name + "_DialogIn");
    w.out = w.lyt->anim(name + "_DialogOut");
    for (int b = first; b < 2; b++) {
        const std::string n = kButton[b];
        w.over[b] = w.lyt->anim(name + "_FocusBtn_on", "G_FocusBtn" + n);
        w.off[b] = w.lyt->anim(name + "_FocusBtn_off", "G_FocusBtn" + n);
        w.press[b] = w.lyt->anim(name + "_SelectBtn_Ac", "G_SelectBtn" + n);
    }
}

bool Dialog::load() {
    if (plain_) return true;
    try {
        load(two_, "my_DialogWindow_a2", 0);
        load(one_, "my_DialogWindow_a1", 1);
        // The animations for one button also move what they do not mean to: each takes its own group.
        plain_.reset(new Layout(s_.files.layout("dlgWdw"), "my_DialogWindow_a0", s_.files.fonts));
        for (const char* n : {"Wait_00", "N_Prog"})                 // nothing is being waited for
            if (Pane* p = plain_->pane(n)) p->show(false);
        plain_in_ = plain_->anim("my_DialogWindow_a0_DialogIn");
        plain_out_ = plain_->anim("my_DialogWindow_a0_DialogOut");
    } catch (const Error&) { plain_.reset(); }
    return plain_ && plain_in_ && two_.in && two_.out && one_.in && one_.out;
}

void Dialog::open(Window& w, const std::string& message) {
    w.lyt->set_text("T_Dialog", message);
    w_ = &w;
    for (int b = 0; b < 2; b++) { button_[b] = Play(); on_[b] = false; }
    chosen_ = -1;
    phase_ = kComing;                                 // it starts to come in the same frame, as on the console
    window_.once(w.in);
    s_.play("WIPL_SE_INFO_WINDOW");
}

void Dialog::open(const std::string& message, const std::string& left, const std::string& right) {
    if (!load()) return;
    two_.lyt->set_text("T_BtnA", left);
    two_.lyt->set_text("T_BtnB", right);
    first_ = 0;
    open(two_, message);
}

void Dialog::open(const std::string& message, const std::string& button, bool small) {
    if (!load()) return;
    if (Pane* p = one_.lyt->pane("T_Dialog")) {       // the file's size, or the one the console fits a long message in
        p->fw = small ? 22 : 27.2f;
        p->fh = small ? 26 : 31.45f;
    }
    one_.lyt->set_text("T_BtnB", button);
    first_ = 1;
    open(one_, message);
}

void Dialog::notice(const std::string& message, int frames) {
    if (!load()) return;
    plain_->set_text("T_Dialog", message);
    phase_ = kNotice;
    chosen_ = -1;
    left_ = frames;
    if (frames) s_.play("WIPL_SE_INFO_WINDOW");
    window_.once(plain_in_);
}

bool Dialog::step(bool input) {
    if (phase_ == kAway) return false;
    window_.next();
    for (Play& p : button_) p.next();
    if (phase_ == kNotice && left_ && !--left_) {
        window_.once(plain_out_);
        phase_ = kFading;
    } else if (phase_ == kFading && window_.done()) {
        phase_ = kAway;
        return true;
    }
    if (phase_ == kComing && window_.done()) phase_ = kUp;
    else if (phase_ == kPressed && button_[chosen_].at >= button_[chosen_].to) {     // with the flash's last frame
        window_.once(w_->out);
        phase_ = kGoing;
    } else if (phase_ == kGoing && window_.done()) {
        phase_ = kAway;
        return true;
    }
    if (phase_ != kUp || !input) return false;
    for (int b = first_; b < 2; b++) {
        const std::string bound = std::string("B_Btn") + kButton[b];
        const bool on = s_.any([&](const Pointer& p) { return w_->lyt->hit(bound, p.x, p.y, s_.proj); });
        if (on != on_[b]) {
            on_[b] = on;
            button_[b].once(on ? w_->over[b] : w_->off[b]);
            if (on) s_.play("WIPL_SE_BT_TARGETTING");
        }
        if (chosen_ < 0 && s_.pressed(kA, [&](const Pointer& p) { return w_->lyt->hit(bound, p.x, p.y, s_.proj); })) {
            chosen_ = b;
            phase_ = kPressed;
            button_[b].once(w_->press[b]);
            s_.play(b == 0 ? "WIPL_SE_CANCEL" : "WIPL_SE_DECIDE");
        }
    }
    return false;
}

void Dialog::draw() {
    if (phase_ == kAway) return;
    window_.apply();                                  // first: the buttons' own go on top of its hold on them
    if (phase_ == kNotice || phase_ == kFading) { plain_->draw(s_.proj); return; }
    for (const Play& p : button_) p.apply();
    w_->lyt->draw(s_.proj);
}

}  // namespace mnw
