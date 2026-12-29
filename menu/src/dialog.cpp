#include "dialog.h"

namespace mnw {

namespace {
const char* const kButton[2] = {"A", "B"};
constexpr int kTurn = 10;                             // frames for a page's words to go, and for the next ones to come
}  // namespace

Dialog::Dialog(Shared& s) : s_(s) {}

void Dialog::load(Window& w, const std::string& name, int first) {
    w.lyt.reset(new Layout(s_.files.layout("dlgWdw"), name, s_.files.fonts));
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
        load(question_, "my_DialogWindow_b", 0);
        // The animations for one button also move what they do not mean to: each takes its own group.
        plain_.reset(new Layout(s_.files.layout("dlgWdw"), "my_DialogWindow_a0", s_.files.fonts));
        for (const char* n : {"Wait_00", "N_Prog"})                 // nothing is being waited for
            if (Pane* p = plain_->pane(n)) p->show(false);
        plain_in_ = plain_->anim("my_DialogWindow_a0_DialogIn");
        plain_out_ = plain_->anim("my_DialogWindow_a0_DialogOut");
    } catch (const Error&) { plain_.reset(); }
    return plain_ && plain_in_ && two_.in && two_.out && one_.in && one_.out && question_.in && question_.out;
}

void Dialog::open(Window& w, const std::string& message) {
    w.lyt->set_text("T_Dialog", message);
    w_ = &w;
    for (int b = 0; b < 2; b++) { button_[b] = Play(); on_[b] = false; }
    chosen_ = -1;
    paged_ = false;
    quits_ = 0;
    words(1, true);
    phase_ = kComing;                                 // it starts to come in the same frame, as on the console
    window_.once(w.in);
    s_.play("WIPL_SE_INFO_WINDOW");
}

void Dialog::open(const std::string& message, const std::string& left, const std::string& right) {
    if (!load()) return;
    two_.lyt->set_text("T_BtnA", left);
    two_.lyt->set_text("T_BtnB", right);
    first_ = 0;
    if (Pane* p = two_.lyt->pane("N_BtnA0")) p->show(true);
    open(two_, message);
}

void Dialog::write(const std::string& left, const std::string& right) {
    first_ = left.empty() ? 1 : 0;
    if (Pane* p = two_.lyt->pane("N_BtnA0")) p->show(!left.empty());
    two_.lyt->set_text("T_BtnA", left);
    two_.lyt->set_text("T_BtnB", right);
}

void Dialog::open_pages(const std::string& message, const std::string& left, const std::string& right) {
    if (!load()) return;
    write(left, right);
    open(two_, message);
    paged_ = true;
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

void Dialog::ask(const std::string& question, const std::string& left, const std::string& right, int quits) {
    if (!load()) return;
    if (Pane* p = question_.lyt->pane("N_Top")) p->show(!question.empty());
    question_.lyt->set_text("T_BtnA", left);
    question_.lyt->set_text("T_BtnB", right);
    first_ = 0;
    open(question_, question);
    quits_ = quits;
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
        if (paged_) { phase_ = kHeld; return true; }
        window_.once(w_->out);
        phase_ = kGoing;
    } else if (phase_ == kGoing && window_.done()) {
        phase_ = kAway;
        return true;
    }
    if (phase_ == kTurnOut) {
        words(1 - (float)++turned_ / kTurn, false);
        if (turned_ < kTurn) return false;
        const bool had_left = first_ == 0;
        write(next_[1], next_[2]);
        w_->lyt->set_text("T_Dialog", next_[0]);
        for (int b = 0; b < 2; b++) { button_[b] = Play(); on_[b] = false; }
        w_->in->apply((float)(w_->in->frames - 1));
        left_new_ = !first_ && !had_left;
        words(0, left_new_);
        phase_ = kTurnIn;
        turned_ = 0;
        return false;
    }
    if (phase_ == kTurnIn) {
        words((float)++turned_ / kTurn, left_new_);
        if (turned_ >= kTurn) phase_ = kUp;
        return false;
    }
    if (phase_ != kUp || !input) return false;
    for (int b = first_; b < 2; b++) {
        const std::string bound = std::string("B_Btn") + kButton[b];
        const bool on = s_.any([&](const Pointer& p) { return w_->lyt->hit(bound, p.x, p.y, s_.proj); });
        if (on != on_[b]) {
            on_[b] = on;
            button_[b].once(on ? w_->over[b] : w_->off[b]);
            if (on) s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return w_->lyt->hit(bound, p.x, p.y, s_.proj); });
        }
        if (chosen_ < 0 && s_.pressed(kA, [&](const Pointer& p) { return w_->lyt->hit(bound, p.x, p.y, s_.proj); })) {
            chosen_ = b;
            phase_ = kPressed;
            button_[b].once(w_->press[b]);
            s_.play(b == quits_ ? "WIPL_SE_CANCEL" : "WIPL_SE_DECIDE");
        }
    }
    return false;
}

// The message's opacity, and the left button's when it is one that was not there before.
void Dialog::words(float how_much, bool left_too) {
    ink_ = how_much;
    if (!two_.lyt) return;
    if (Pane* p = two_.lyt->pane("T_Dialog")) p->alpha(255 * how_much);
    if (Pane* p = two_.lyt->pane("N_BtnA0")) { p->flags |= 2; p->alpha(left_too ? 255 * how_much : 255); }
}

void Dialog::turn(const std::string& message, const std::string& left, const std::string& right) {
    if (phase_ != kHeld) return;
    next_[0] = message; next_[1] = left; next_[2] = right;
    chosen_ = -1;
    turned_ = 0;
    phase_ = kTurnOut;
}

void Dialog::close() {
    if (phase_ != kHeld) return;
    window_.once(w_->out);
    phase_ = kGoing;
}

Mtx Dialog::place() const {
    if (!w_) return Mtx();
    const Pane* q = w_->lyt->pane("N_Dialog");
    return q ? Mtx::translate(q->srt[Pane::X], q->srt[Pane::Y]) * Mtx::scale(q->srt[Pane::SX], q->srt[Pane::SY]) : Mtx();
}

void Dialog::draw() {
    if (phase_ == kAway) return;
    window_.apply();                                  // first: the buttons' own go on top of its hold on them
    if (phase_ == kNotice || phase_ == kFading) { plain_->draw(s_.proj); return; }
    for (const Play& p : button_) p.apply();
    w_->lyt->draw(s_.proj);
}

}  // namespace mnw
