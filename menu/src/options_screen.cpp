#include "options_screen.h"

#include <algorithm>

namespace mnw {

namespace {
// Counted from the black frame before the fade in, as measured on the console: the two bars
// slide in once the picture is up, then the buttons appear, and then the screen listens.
constexpr int kBarIn = 21, kButtonsIn = 36, kReady = 53;
// How long after the press the screen begins to fade away.
constexpr int kAfterBack = 17, kAfterChoice = 39;
// Frames the console takes to be rid of the save data's screen before the buttons come back.
constexpr int kClosing = 2;
}  // namespace

OptionsScreen::OptionsScreen(Shared& s)
    : s_(s), bg_(s.files.layout("setupBg"), "it_BgSetUp_a", s.files.fonts), bar_(s.files.layout("setupBtn"), "it_Button_a", s.files.fonts),
      sel_(s.files.layout("setupSel"), "it_ObjSetUp_a", s.files.fonts) {
    sel_.set_text("T_Datamanage0_00", s.files.text(253));
    sel_.set_text("T_DataManage_01", s.files.text(253));
    sel_.set_text("T_Setting_00", s.files.text(316));
    for (const char* n : {"_00", "_01"}) {
        sel_.set_text(std::string("T_SaveData") + n, s.files.text(254));
        sel_.set_text(std::string("T_Channel") + n, s.files.text(255));
        sel_.set_text(std::string("T_Wii") + n, s.files.text(256));
        sel_.set_text(std::string("T_Cube") + n, s.files.text(257));
    }
    bar_.set_text("T_Button_00", s.files.text(315));

    // The same animations serve all the big buttons of a level; each button takes those of its two
    // groups of panes, the second being the flash laid over it.
    const char* const name[kLevels][2] = {{"DataManage", "Setting"}, {"SaveData", "Channel"}, {"Wii", "Cube"}};
    const char* const bound[kLevels][2] = {{"B_DataManage_00", "B_Setting_00"}, {"B_SaveData_00", "B_Channel_00"}, {"B_Wii_00", "B_Cube_00"}};
    const char* const set[kLevels] = {"SetUp", "DataChannel", "SaveData"};
    std::vector<std::string> first;
    for (int l = 0; l < kLevels; l++) {
        for (int k = 0; k < 2; k++) {
            std::vector<std::string> panes;
            for (const char* n : {"_00", "_01"})
                if (const std::vector<std::string>* g = sel_.group(std::string("G_") + name[l][k] + n)) panes.insert(panes.end(), g->begin(), g->end());
            auto anim = [&](const char* what) { return sel_.anim_only(std::string("it_ObjSetUp_a_") + set[l] + what, panes); };
            Button& b = btn_[l][k];
            b.in = anim("In");
            b.over = anim("FoucusIn");
            b.off = anim("FoucusOut");
            b.press = anim("FoucusFlash");
            b.give_way = anim("Out");
            b.home = anim("Back");
            b.bound = bound[l][k];
            if (!l) first.insert(first.end(), panes.begin(), panes.end());
        }
    }
    sel_in_ = sel_.anim_only("it_ObjSetUp_a_SetUpIn", first);
    bar_in_ = bar_.anim("it_Button_a_SeenIn", "G_BarIn");
    bar_over_ = bar_.anim("it_Button_a_BtnFoucusIn", "G_FocusBtnA");
    bar_off_ = bar_.anim("it_Button_a_BtnFoucusOut", "G_FocusBtnA");
    bar_press_ = bar_.anim("it_Button_a_BtnFlash", "G_SelectBtnA");
    alpha_in_ = bar_.anim("it_Button_a_AlphIn", "G_FocusBtnA");
    alpha_out_ = bar_.anim("it_Button_a_AlphOut", "G_FocusBtnA");
    wii_in_ = bar_.anim("it_Button_a_WiiAppear", "G_Wii");
    wii_out_ = bar_.anim("it_Button_a_WiiLost", "G_Wii");
}

void OptionsScreen::open() {
    t_ = 0;
    level_ = 0;
    chosen_ = -1;
    state_ = kListening;
    blink_ = 0;
    bar_on_ = false;
    bar_p_ = alpha_p_ = wii_p_ = Play();
    for (auto& level : btn_)
        for (Button& b : level) { b.p = Play(); b.on = false; }
    // The bar as it comes: its button whole and at rest, the logo there.
    for (const Anim* a : {bar_off_, alpha_in_, wii_in_})
        if (a) a->apply((float)(a->frames - 1));
    entrance();
    if (!s_.set.vwii) return;
    // A Wii U's menu has nothing but Data Management behind the button: it comes as though already
    // chosen, its title at the top and its two buttons on their way.
    for (const Anim* a : {sel_in_, btn_[0][0].press, btn_[0][1].give_way})
        if (a) a->apply((float)(a->frames - 1));
    level_ = 1;
    for (Button& b : btn_[level_]) start(b.p, b.in);
    state_ = kComing;
}

// The bars slide in, then the first two buttons come, each holding its place once there.
void OptionsScreen::entrance() {
    auto show = [this](const Anim* a, int from) {
        if (a && t_ <= from + a->frames) a->apply((float)std::max(0, std::min(t_ - from, a->frames - 1)));
    };
    show(bar_in_, kBarIn);
    if (!s_.set.vwii) show(sel_in_, kButtonsIn);
}

bool OptionsScreen::under(int b, const Pointer& p) {
    if (b == kBackButton) return bar_.hit("B_Button_00", p.x, p.y, s_.proj);
    return sel_.hit(btn_[level_][b].bound, p.x, p.y, s_.proj);
}

// The console moves an animation on in the very frame it starts it, except for the bar's button
// under a pointer. It applies one only while it runs, and the bar's animations depend on that: each
// also holds still what the others move.
void OptionsScreen::start(Play& p, const Anim* a, bool at_once) {
    p.once(a);
    if (at_once) p.next();
    p.apply();
}

void OptionsScreen::advance(Play& p) {
    if (!p.on) return;
    p.next();
    p.apply();
}

bool OptionsScreen::idle() const {
    for (const auto& level : btn_)
        for (const Button& b : level)
            if (b.p.on && b.p.at != b.p.to) return false;
    return true;
}

// One level up: the title becomes a button again beside its fellow, as these two leave.
void OptionsScreen::go_back() {
    for (int k = 0; k < 2; k++) {
        start(btn_[level_][k].p, btn_[level_][k].give_way);
        btn_[level_][k].on = false;
    }
    level_--;
    const int title = 0;                              // Data Management and Save Data are both on the left
    start(btn_[level_][title].p, btn_[level_][title].home);
    start(btn_[level_][1 - title].p, btn_[level_][1 - title].in);
    for (Button& b : btn_[level_]) b.on = false;
}

void OptionsScreen::open_data(DataScreen::Kind kind) {
    if (!data_[kind]) data_[kind].reset(new DataScreen(s_, kind));
    front_ = data_[kind].get();
    front_->open();
    state_ = kData;
}

OptionsScreen::Choice OptionsScreen::step() {
    t_++;
    entrance();                                       // before the buttons' own animations, which lie over it
    for (auto& level : btn_)
        for (Button& b : level) advance(b.p);
    advance(bar_p_);
    advance(alpha_p_);
    advance(wii_p_);

    // The Back button: under a pointer, and pressed. It serves whatever is in front.
    bool back = false;
    const bool buttons_listen = state_ == kListening && t_ >= kReady;
    const bool listens = t_ >= kReady && !blink_ && !(bar_p_.on && bar_p_.a == bar_press_) && (buttons_listen || (state_ == kData && front_->wants_back()));
    if (listens) {
        auto at = [this](const Pointer& p) { return under(kBackButton, p); };
        const bool on = s_.any(at);
        if (on != bar_on_) {
            bar_on_ = on;
            start(bar_p_, on ? bar_over_ : bar_off_, false);
            if (on) s_.hover("WIPL_SE_BT_TARGETTING", at);
        }
        if (s_.pressed(kA, at)) {
            back = true;
            since_ = t_;
            s_.play("WIPL_SE_CANCEL");
            start(bar_p_, bar_press_);
            bar_on_ = false;                          // pressed, it forgets the pointer, to light again later
        }
    }

    switch (state_) {
    case kListening:
        if (!buttons_listen) break;
        if (back) {
            state_ = kLeaving;
            break;
        }
        for (int k = 0; k < 2; k++) {
            Button& b = btn_[level_][k];
            auto at = [this, k](const Pointer& p) { return under(k, p); };
            const bool on = s_.any(at);
            if (on == b.on) continue;
            b.on = on;
            start(b.p, on ? b.over : b.off);
            if (on) s_.hover("WIPL_SE_BT_TARGETTING", at);
        }
        for (int k = 0; k < 2; k++) {
            auto at = [this, k](const Pointer& p) { return under(k, p); };
            if (!s_.pressed(kA, at)) continue;
            chosen_ = k;
            since_ = t_;
            state_ = kChosen;
            s_.play("WIPL_SE_DECIDE");
            start(btn_[level_][k].p, btn_[level_][k].press);
            start(btn_[level_][1 - k].p, btn_[level_][1 - k].give_way);
            for (Button& b : btn_[level_]) b.on = false;
            if (level_ == 2 || (level_ == 1 && k == 1)) start(wii_p_, wii_out_);       // the screen's tabs take its place
            break;
        }
        break;
    case kChosen:
        if (level_ == 0 && chosen_ == 1) {
            if (t_ - since_ == kAfterChoice) return kSettings;
        } else if (idle()) {
            if (level_ == 2) open_data(chosen_ ? DataScreen::kGameCube : DataScreen::kSaveData);
            else if (level_ == 1 && chosen_ == 1) open_data(DataScreen::kChannels);
            else {
                level_++;
                for (Button& b : btn_[level_]) start(b.p, b.in);
                state_ = kComing;
            }
        }
        break;
    case kComing:
        if (idle()) state_ = kListening;
        break;
    case kReturning:
        if (!idle()) break;
        state_ = kListening;
        if (wii_p_.a == wii_out_) start(wii_p_, wii_in_);          // the logo comes back last
        break;
    case kDataGone: {                                 // the chosen button comes back down beside its fellow
        if (t_ - since_ < kClosing) break;
        const int title = front_->kind() == DataScreen::kSaveData ? 0 : 1;
        start(btn_[level_][title].p, btn_[level_][title].home);
        start(btn_[level_][1 - title].p, btn_[level_][1 - title].in);
        state_ = kReturning;
        break;
    }
    case kLeaving:
        if (level_ == (s_.set.vwii ? 1 : 0)) {
            if (t_ - since_ == kAfterBack) return kBack;
        } else if (!bar_p_.on) {
            go_back();
            state_ = kReturning;
        }
        break;
    case kData:
        if (front_->step(!blink_, back, bar_p_.on && bar_p_.a == bar_press_)) {
            since_ = t_;
            state_ = kDataGone;
        }
        switch (front_->take_bar()) {
        case DataScreen::kBlink: blink_ = 3; break;
        case DataScreen::kHide: start(alpha_p_, alpha_out_); break;
        case DataScreen::kShow: start(alpha_p_, alpha_in_); bar_on_ = false; break;
        case DataScreen::kKeep: break;
        }
        break;
    }

    // The Back button goes and comes again, once it has done flashing. The menu takes these steps
    // one at a time, from a queue: the new words go in between.
    if (blink_ == 3 && !bar_p_.on) {
        blink_ = 1;
        blink_wait_ = 1;
    } else if (blink_ == 1 && blink_wait_ && !--blink_wait_) {
        start(alpha_p_, alpha_out_);
    } else if (blink_ == 1 && !blink_wait_ && !alpha_p_.on) {
        blink_ = 2;
        blink_wait_ = 2;
        if (state_ == kData) bar_.set_text("T_Button_00", s_.files.text(front_->bar_word()));
    } else if (blink_ == 2 && blink_wait_ && !--blink_wait_) {
        start(alpha_p_, alpha_in_);
        bar_on_ = false;
    } else if (blink_ == 2 && !blink_wait_ && !alpha_p_.on) {
        blink_ = 0;
    }
    return kNothing;
}

void OptionsScreen::draw() {
    bg_.draw(s_.proj);
    bar_.draw(s_.proj);
    sel_.draw(s_.proj);                               // over the bar: a chosen button ends up as its title
    if (state_ == kData) front_->draw();
}

}  // namespace mnw
