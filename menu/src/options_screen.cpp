#include "options_screen.h"

#include <algorithm>

namespace mnw {

namespace {
// Counted from the black frame before the fade in, as measured on the console: the two bars
// slide in once the picture is up, then the buttons appear, and then the screen listens.
constexpr int kBarIn = 21, kButtonsIn = 36, kReady = 53;
// How long after the press the screen begins to fade away.
constexpr int kAfterBack = 17, kAfterChoice = 39;
}  // namespace

OptionsScreen::OptionsScreen(Shared& s)
    : s_(s), bg_(s.files.layout("setupBg"), "it_BgSetUp_a", s.files.fonts), bar_(s.files.layout("setupBtn"), "it_Button_a", s.files.fonts),
      sel_(s.files.layout("setupSel"), "it_ObjSetUp_a", s.files.fonts) {
    sel_.set_text("T_Datamanage0_00", s.files.text(253));
    sel_.set_text("T_DataManage_01", s.files.text(253));
    sel_.set_text("T_Setting_00", s.files.text(316));
    bar_.set_text("T_Button_00", s.files.text(315));

    // The same animations serve all the big buttons of the layout; each button takes those of its two
    // groups of panes, the second being the flash laid over it.
    const char* const name[] = {"DataManage", "Setting"};
    std::vector<std::string> both;
    for (int b = 0; b < kBackButton; b++) {
        std::vector<std::string> panes;
        for (const char* n : {"_00", "_01"})
            if (const std::vector<std::string>* g = sel_.group(std::string("G_") + name[b] + n)) panes.insert(panes.end(), g->begin(), g->end());
        btn_[b].over = sel_.anim_only("it_ObjSetUp_a_SetUpFoucusIn", panes);
        btn_[b].off = sel_.anim_only("it_ObjSetUp_a_SetUpFoucusOut", panes);
        btn_[b].press = sel_.anim_only("it_ObjSetUp_a_SetUpFoucusFlash", panes);
        btn_[b].give_way = sel_.anim_only("it_ObjSetUp_a_SetUpOut", panes);
        both.insert(both.end(), panes.begin(), panes.end());
    }
    sel_in_ = sel_.anim_only("it_ObjSetUp_a_SetUpIn", both);
    bar_in_ = bar_.anim("it_Button_a_SeenIn");
    btn_[kBackButton].over = bar_.anim("it_Button_a_BtnFoucusIn", "G_SelectBtnA");
    btn_[kBackButton].off = bar_.anim("it_Button_a_BtnFoucusOut", "G_SelectBtnA");
    btn_[kBackButton].press = bar_.anim("it_Button_a_BtnFlash", "G_SelectBtnA");
}

void OptionsScreen::open() {
    t_ = 0;
    chosen_ = -1;
    for (Button& b : btn_) { b.p = Play(); b.on = false; }
}

bool OptionsScreen::under(int b, const Pointer& p) {
    if (b == kBackButton) return bar_.hit("B_Button_00", p.x, p.y, s_.proj);
    return sel_.hit(b == kDataButton ? "B_DataManage_00" : "B_Setting_00", p.x, p.y, s_.proj);
}

OptionsScreen::Choice OptionsScreen::step() {
    t_++;
    for (Button& b : btn_) b.p.next();
    if (chosen_ >= 0) {
        if (t_ - since_ != (chosen_ == kBackButton ? kAfterBack : kAfterChoice)) return kNothing;
        return chosen_ == kBackButton ? kBack : chosen_ == kDataButton ? kData : kSettings;
    }
    if (t_ < kReady) return kNothing;
    // The console moves an animation on in the very frame it starts it, except for the bar's button
    // under a pointer.
    auto start = [this](int b, const Anim* a, bool at_once) { btn_[b].p.once(a); if (at_once) btn_[b].p.next(); };
    for (int b = 0; b < kButtons; b++) {
        const bool on = s_.any([&](const Pointer& p) { return under(b, p); });
        if (on == btn_[b].on) continue;
        btn_[b].on = on;
        start(b, on ? btn_[b].over : btn_[b].off, b != kBackButton);
        if (on) s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return under(b, p); });
    }
    for (int b = 0; b < kButtons && chosen_ < 0; b++) {
        if (!s_.pressed(kA, [&](const Pointer& p) { return under(b, p); })) continue;
        chosen_ = b;
        since_ = t_;
        s_.play(b == kBackButton ? "WIPL_SE_CANCEL" : "WIPL_SE_DECIDE");
        start(b, btn_[b].press, true);
        if (b != kBackButton) start(1 - b, btn_[1 - b].give_way, true);
    }
    return kNothing;
}

void OptionsScreen::draw() {
    bg_.draw(s_.proj);
    // Each animation holds its last frame, so a button's own comes after the one that brought it in.
    if (bar_in_) bar_in_->apply((float)std::max(0, std::min(t_ - kBarIn, bar_in_->frames - 1)));
    if (sel_in_) sel_in_->apply((float)std::max(0, std::min(t_ - kButtonsIn, sel_in_->frames - 1)));
    for (Button& b : btn_) b.p.apply();
    bar_.draw(s_.proj);
    sel_.draw(s_.proj);                               // over the bar: a chosen button ends up as its title
}

}  // namespace mnw
