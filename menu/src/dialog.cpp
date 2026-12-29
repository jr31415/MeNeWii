#include "dialog.h"

namespace mnw {

namespace {
const char* const kButton[2] = {"A", "B"};
}  // namespace

Dialog::Dialog(Shared& s) : s_(s) {}

bool Dialog::load() {
    if (lyt_) return true;
    try {
        lyt_.reset(new Layout(s_.files.layout("dlgWdw"), "my_DialogWindow_a2", s_.files.fonts));
        // The console has the buttons' words in the middle of them, lower than the file does.
        for (const char* n : {"T_BtnA", "T_BtnB"})
            if (Pane* p = lyt_->pane(n)) p->srt[Pane::Y] = 1;
        // The animations for one button also move what they do not mean to: each takes its own group.
        plain_.reset(new Layout(s_.files.layout("dlgWdw"), "my_DialogWindow_a0", s_.files.fonts));
        for (const char* n : {"Wait_00", "N_Prog"})                 // nothing is being waited for
            if (Pane* p = plain_->pane(n)) p->show(false);
        plain_in_ = plain_->anim("my_DialogWindow_a0_DialogIn");
        in_ = lyt_->anim("my_DialogWindow_a2_DialogIn");
        out_ = lyt_->anim("my_DialogWindow_a2_DialogOut");
        for (int b = 0; b < 2; b++) {
            const std::string n = kButton[b];
            over_[b] = lyt_->anim("my_DialogWindow_a2_FocusBtn_on", "G_FocusBtn" + n);
            off_[b] = lyt_->anim("my_DialogWindow_a2_FocusBtn_off", "G_FocusBtn" + n);
            press_[b] = lyt_->anim("my_DialogWindow_a2_SelectBtn_Ac", "G_SelectBtn" + n);
        }
    } catch (const Error&) { lyt_.reset(); }
    return lyt_ && in_ && out_ && plain_in_;
}

void Dialog::open(const std::string& message, const std::string& left, const std::string& right) {
    if (!load()) return;
    lyt_->set_text("T_Dialog", message);
    lyt_->set_text("T_BtnA", left);
    lyt_->set_text("T_BtnB", right);
    for (int b = 0; b < 2; b++) { button_[b] = Play(); on_[b] = false; }
    chosen_ = -1;
    phase_ = kComing;                                 // it starts to come in the same frame, as on the console
    window_.once(in_);
    s_.play("WIPL_SE_INFO_WINDOW");
}

void Dialog::notice(const std::string& message) {
    if (!load()) return;
    plain_->set_text("T_Dialog", message);
    phase_ = kNotice;
    window_.once(plain_in_);
}

bool Dialog::step(bool input) {
    if (phase_ == kAway) return false;
    window_.next();
    for (Play& p : button_) p.next();
    if (phase_ == kComing && window_.done()) phase_ = kUp;
    else if (phase_ == kPressed && button_[chosen_].at >= button_[chosen_].to) {     // with the flash's last frame
        window_.once(out_);
        phase_ = kGoing;
    } else if (phase_ == kGoing && window_.done()) {
        phase_ = kAway;
        return true;
    }
    if (phase_ != kUp || !input) return false;
    for (int b = 0; b < 2; b++) {
        const std::string bound = std::string("B_Btn") + kButton[b];
        const bool on = s_.any([&](const Pointer& p) { return lyt_->hit(bound, p.x, p.y, s_.proj); });
        if (on != on_[b]) {
            on_[b] = on;
            button_[b].once(on ? over_[b] : off_[b]);
            if (on) s_.play("WIPL_SE_BT_TARGETTING");
        }
        if (chosen_ < 0 && s_.pressed(kA, [&](const Pointer& p) { return lyt_->hit(bound, p.x, p.y, s_.proj); })) {
            chosen_ = b;
            phase_ = kPressed;
            button_[b].once(press_[b]);
            s_.play(b == 0 ? "WIPL_SE_CANCEL" : "WIPL_SE_DECIDE");
        }
    }
    return false;
}

void Dialog::draw() {
    if (phase_ == kAway) return;
    window_.apply();                                  // first: the buttons' own go on top of its hold on them
    if (phase_ == kNotice) { plain_->draw(s_.proj); return; }
    for (const Play& p : button_) p.apply();
    lyt_->draw(s_.proj);
}

}  // namespace mnw
