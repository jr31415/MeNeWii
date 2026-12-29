#include "pin_window.h"
#include "files.h"

namespace mnw {

namespace {
const char* const kName[3] = {"A", "B", "C"};
constexpr int kWait = 4;                 // the console takes this long to bring it up

// The animation as it ends, or as it begins, held.
void hold(Play& p, const Anim* a, bool end) {
    if (!a) return;
    const float f = end ? (float)(a->frames - 1) : 0;
    p.start(a, f, f);
}
}  // namespace

PinWindow::PinWindow(Shared& s) : s_(s) {}

bool PinWindow::load() {
    if (lyt_) return true;
    try {
        std::unique_ptr<Layout> l(new Layout(s_.files.layout("prntDlg"), "my_ParentalWindow_a", s_.files.fonts));
        const std::string n = "my_ParentalWindow_a_";
        in_ = l->anim(n + "DialogIn", "G_InOut");
        out_ = l->anim(n + "DialogOut", "G_InOut");
        words_ = l->anim(n + "BeforeAfter", "G_BrforeAfter");
        // "onbtn" puts the grey cover on OK and "offbtn" takes it off.
        const std::vector<std::string> ok = {"T_BtnB", "BtnB0", "BtnB1", "BtnB2", "BtnB0_Shade", "BtnB1_Shade", "BtnB2_Shade"};
        grey_ = l->anim_only(n + "onbtn", ok);
        ungrey_ = l->anim_only(n + "offbtn", ok);
        for (int b = 0; b < kButtons; b++) {
            const std::string group = std::string("G_FocusBtn") + kName[b];
            over_[b] = l->anim(n + "FocusBtn_on", group);
            off_[b] = l->anim(n + "FocusBtn_off", group);
            press_[b] = l->anim(n + "SelectBtn_Ac", group);
        }
        if (!in_ || !out_ || !words_ || !grey_ || !ungrey_) return false;
        l->set_text("T_Dialog", s_.files.text(327));
        l->set_text("T_Before", s_.files.text(328));
        l->set_text("T_BtnA", s_.files.text(37));
        l->set_text("T_BtnB", s_.files.text(46));
        if (Pane* q = l->pane("T_Dialog")) q->srt[Pane::Y] += 1.5f;     // where the console has it
        lyt_ = std::move(l);
    } catch (const Error&) { return false; }
    return true;
}

void PinWindow::open() {
    if (!load()) return;
    pin_.clear();
    for (int b = 0; b < kButtons; b++) { button_[b] = Play(); on_[b] = false; }
    hold(ok_, grey_, true);
    hold(field_, words_, false);
    wait_ = kWait;
    phase_ = kAsked;
}

void PinWindow::set_pin(const std::string& pin) {
    if (pin.empty() || pin == pin_) return;
    pin_ = pin;
    hold(ok_, ungrey_, true);
    hold(field_, words_, true);
}

void PinWindow::clear() {
    pin_.clear();
    for (int b = 0; b < kButtons; b++) { button_[b] = Play(); on_[b] = false; }
    hold(ok_, grey_, true);
    field_.back(words_);                              // the figures give way to the words
    phase_ = kUp;
}

void PinWindow::leave() {
    window_.once(out_);
    phase_ = kGoing;
}

PinWindow::Event PinWindow::step(bool input) {
    if (phase_ == kAway) return kNone;
    if (phase_ == kAsked) {
        if (!--wait_) { window_.once(in_); phase_ = kComing; }
        return kNone;
    }
    window_.next();
    ok_.next();
    field_.next();
    for (Play& p : button_) p.next();
    if (phase_ == kComing && window_.done()) phase_ = kUp;
    else if (phase_ == kQuitting && button_[kA].at >= button_[kA].to) leave();        // with the flash's last frame
    else if (phase_ == kGoing && window_.done()) phase_ = kAway;
    if (phase_ != kUp || !input) return kNone;
    for (int b = 0; b < kButtons; b++) {
        if (b == kB && pin_.empty()) continue;
        const std::string bound = std::string("B_Btn") + kName[b];
        const bool on = s_.any([&](const Pointer& p) { return lyt_->hit(bound, p.x, p.y, s_.proj); });
        if (on != on_[b]) {
            on_[b] = on;
            button_[b].once(on ? over_[b] : off_[b]);
            if (on) s_.play("WIPL_SE_BT_TARGETTING");
        }
        if (!s_.pressed(mnw::kA, [&](const Pointer& p) { return lyt_->hit(bound, p.x, p.y, s_.proj); })) continue;
        button_[b].once(press_[b]);
        s_.play(b == kA ? "WIPL_SE_CANCEL" : "WIPL_SE_DECIDE");
        if (b == kC) return kField;
        phase_ = b == kA ? kQuitting : kWaiting;
        return b == kA ? kQuit : kOk;
    }
    return kNone;
}

void PinWindow::draw() {
    if (phase_ == kAway || phase_ == kAsked) return;
    window_.apply();
    ok_.apply();
    field_.apply();
    for (const Play& p : button_) p.apply();          // last: they move what the others hold still
    lyt_->draw(s_.proj);
}

}  // namespace mnw
