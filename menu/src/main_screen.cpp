#include "main_screen.h"

#include <algorithm>
#include <cmath>

#include "tr.h"

namespace mnw {

namespace {
const char* const kBar = "my_IplTop_c";
const char* const kBtn = "my_IplTop_e";
constexpr int kClockWait = 200;                       // frames until the clock replaces "Wii Menu"
constexpr float kTileW = 128, kTileH = 96;
}  // namespace

MainScreen::MainScreen(Shared& s, std::vector<Slot>& slots)
    : s_(s), slots_(slots),
      bar_(s.files.layout("board"), kBar, s.files.fonts), grid_(s.files.layout("chanSel"), "my_IplTop_a", s.files.fonts),
      noise_(s.files.layout("chanSel"), "my_IplTop_b", s.files.fonts), glow_(s.files.layout("chanSel"), "my_IplTop_d", s.files.fonts),
      clock_(s.files.layout("chanSel"), "my_Clock_a", s.files.fonts), btn_(s.files.layout("cmnBtn"), kBtn, s.files.fonts),
      sd_(s.files.layout("cmnBtn"), "mn_Sdcard_Btn", s.files.fonts), balloons_(s), shape_(s), disc_(s) {
    scroll_a_ = grid_.anim_only("my_IplTop_a", {"N_ChAll"});
    noise_a_ = noise_.anim("my_IplTop_b");
    glow_on_ = glow_.anim("my_IplTop_d_FocusOn"); glow_off_ = glow_.anim("my_IplTop_d_FocusOff");
    clk_change_ = clock_.anim("my_Clock_a_Change"); clk_min_ = clock_.anim("my_Clock_a_Min");
    arw_loop_ = btn_.anim(kBtn, "G_ArwRoop");
    arw_end_l_ = btn_.anim(kBtn, "G_ArwL_End"); arw_end_r_ = btn_.anim(kBtn, "G_ArwR_End");
    arw_ac_l_ = btn_.anim(kBtn, "G_ArwL_Ac"); arw_ac_r_ = btn_.anim(kBtn, "G_ArwR_Ac");
    signal_a_ = btn_.anim(kBtn, "G_BbsSignal");
    arrival_a_ = btn_.anim(kBtn, "G_BbsSignal_new");
    set_ = {btn_.anim(kBtn, "G_Set"), Play(), 6900, 6906, 6930, 6938, 7000, 7020};
    bbs_ = {btn_.anim(kBtn, "G_Bbs00"), Play(), 900, 906, 930, 938, 1000, 1020};
    arw_l_ = {btn_.anim(kBtn, "G_ArwL_Focus"), Play(), 10600, 10612, 10800, 10812, 0, 0};
    arw_r_ = {btn_.anim(kBtn, "G_ArwR_Focus"), Play(), 10600, 10612, 10800, 10812, 0, 0};
    sd_in_ = sd_.anim("mn_Sdcard_Btn_BtnL_In"); sd_over_ = sd_.anim("mn_Sdcard_Btn_BtnL_RollOver"); sd_out_ = sd_.anim("mn_Sdcard_Btn_BtnL_RollOut"); sd_on_ = sd_.anim("mn_Sdcard_Btn_BtnL_On");
    sd_hide_ = sd_.anim("mn_Sdcard_Btn_BtnL_Out");
    sd_flash_a_ = sd_.anim("mn_Sdcard_Btn_Insert", "Insert");       // each is for its own group of panes: the rest of
    sd_glow_a_ = sd_.anim("mn_Sdcard_Btn_On_Roop", "On_Roop");     // the file only stands still
    sd_glow_.start(sd_glow_a_);                       // for good: it shows on the picture of a card that is in
    lift_a_ = grid_.anim_only("my_IplTop_a", {"N_Ch"});

    grid_.anim("my_IplTop_a")->apply(0);
    btn_.anim(kBtn)->apply(0);
    sd_.at("Change").show(false);
    sd_.at("N").srt[Pane::X] = s.proj.wide ? -179 : -152; sd_.at("N").srt[Pane::Y] = -172;
    grid_.at("ChMask").show(false);
    grid_.at("Picture_16").show(false); grid_.at("ChangeTex16x9").show(false);
    if (s.proj.wide) for (int i = 0; i < 5; i++) {    // on a 16:9 screen the sheet has other holes; those two panes only keep the pictures
        grid_.set_texture(fmt("Picture_%02d", i), 0, "IplTopMask16x9.tpl");
        grid_.set_texture(fmt("Edge%d", i), 0, "IplTopMaskEdge16x9.tpl");
    }

    // Channel pictures and the clock are drawn where the screen file has empty panes for them.
    for (int d = 0; d < 5; d++) for (int i = 0; i < kPerPage; i++)
        if (Pane* q = grid_.pane(std::string("N_Ch_") + char('a' + d) + fmt("%02d", i + 1)))
            q->hook = [this, d, i](const Mtx& m, float a) { tile(page + d - 2, i, m, a); };
    for (int d = 0; d < 3; d++) if (Pane* q = grid_.pane(fmt("N_Clock%d", d))) {
        q->show(true);
        // The empty pane only says where the clock goes: its own narrowing on 16:9 screens must not apply twice.
        q->hook = [this, d](const Mtx& m, float a) { int p = page + d - 1; if (p >= 0 && p < kPages) clock_.draw(s_.proj, Mtx::translate(m.m[0][3], m.m[1][3]) * Mtx::scale(view_.m[0][0], view_.m[1][1]), a); };
    }
    for (const char* n : {"Num0", "Num1", "Num2", "Num3", "Num4", "Num5", "Num6", "Num7", "Num8", "Num9", "NumNull", "AM", "PM"}) if (Pane* q = clock_.pane(n)) q->show(false);
    clock_.set_text("T_WiiMenu", s.files.text(1));
    for (Slot& t : slots_) { t.noise = (float)(std::rand() % noise_a_->frames); if (t.icon && t.kind == Slot::kChannel) t.icon->shuffle(); }
    carry_load();
    start();
}

void MainScreen::start() {
    since_ = 0;
    clk_p_.start(clk_change_, 0, 0);
    set_up();
}

void MainScreen::back() {
    balloons_.clear();
    disc_.restart();
    for (Slot& t : slots_) {
        if (t.icon) { t.icon->seek(0); if (t.kind == Slot::kChannel) t.icon->shuffle(); }
        if (t.inside) for (Slot& i : *t.inside) if (i.icon) { i.icon->seek(0); i.icon->shuffle(); }
    }
    set_up();
}

void MainScreen::set_folder(int number, const std::string& name, std::vector<Slot>* outer, bool cycling) {
    put_back();
    balloons_.clear();
    if (number && !window_) window_.reset(new FolderWindow(s_));
    if (number && !folder_) outer_page_ = page;
    if (!number && folder_) page = outer_page_;
    folder_ = number;
    if (number) window_->open(name);
    outer_ = outer;
    cycling_ = cycling && number;
    closing_ = 0;
    settings_ = false;
    pages_ = kPages;
    chosen = 0;
    if (number) {
        // As many pages as are in use, and one more once the last of those is full.
        int filled = 0, last = -1;
        for (int k = 0; k < kFolderPlaces && k < (int)slots_.size(); k++)
            if (slots_[k].kind != Slot::kEmpty) last = k;
        for (int k = last < 0 ? 0 : last / kPerPage * kPerPage; k <= last; k++) filled += slots_[k].kind != Slot::kEmpty;
        pages_ = std::min(kFolderPlaces / kPerPage, (last < 0 ? 0 : last / kPerPage) + 1 + (filled == kPerPage));
        page = 0;
    }
    std::fill_n(over_, (int)kTargets, false);
    for (Play& p : glow_p_) p = Play();
    left_shown_ = cycling_ || page > 0;
    right_shown_ = cycling_ || page < pages_ - 1;
    end_l_.start(arw_end_l_, left_shown_ ? 10160 : 10110, left_shown_ ? 10160 : 10110);
    end_r_.start(arw_end_r_, right_shown_ ? 10160 : 10110, right_shown_ ? 10160 : 10110);
}

bool MainScreen::on_place(int i, const Pointer& p) {
    return folder_ ? window_->on_tile(i, p) : grid_.hit(fmt("N_Ch_c%02d", i + 1), p.x, p.y, s_.proj);
}

// The window behaves as the console's pop-up window does: nothing answers while it comes or goes, a
// button flashes before anything happens, and only a button sends it away.
MainScreen::Choice MainScreen::folder_step() {
    if (closing_) {
        if (closing_ == 1) {
            if (!window_->pressing()) { window_->close(); closing_ = 2; }
            return kNothing;
        }
        return window_->moving() ? kNothing : kLeaveFolder;
    }
    if (settings_) {
        if (window_->pressing()) return kNothing;
        settings_ = false;
        window_->release();
        return kFolderOptions;
    }
    if (window_->moving()) return kNothing;
    auto on = [&](int t) { return [this, t](const Pointer& p) { for (int k : under(p)) if (k == t) return true; return false; }; };
    if (s_.pressed(kA, on(kSet))) {
        window_->press(FolderWindow::kBack);
        s_.play("WIPL_SE_CANCEL");
        balloons_.drop();
        closing_ = 1;
        if (!cycling_) show_arrows(false, false);
    } else if (s_.pressed(kA, on(kFolderSet))) {
        window_->press(FolderWindow::kSettings);
        s_.play("WIPL_SE_DECIDE");
        balloons_.drop();
        settings_ = true;
    }
    return kNothing;
}

void MainScreen::reword() {
    clock_.set_text("T_WiiMenu", s_.files.text(1));
    disc_ = DiscTile(s_);                             // its pictures have parts in each language
}

void MainScreen::messages(int count) {
    btn_.set_text("T_BbsMark1", fmt("%d", std::min(count, 99)));
    // Frame 0: the envelope alone, in the middle. From 1 to 400: raised, with the number under it.
    if (count) signal_.start(signal_a_, 1, 401, true); else signal_.start(signal_a_, 0, 0);
}

void MainScreen::set_up() {
    put_back();
    noise_t_ = 0;
    loop_p_.start(arw_loop_, 10000, 10055, true);
    loop_p_.at = 10011;                               // the arrows have been moving since the screen was set up
    end_l_.start(arw_end_l_, 10110, 10110); end_r_.start(arw_end_r_, 10160, 10160);
    left_shown_ = page > 0; right_shown_ = page < pages_ - 1;
    if (left_shown_) end_l_.start(arw_end_l_, 10160, 10160);
    if (!right_shown_) end_r_.start(arw_end_r_, 10110, 10110);
    sd_p_.start(sd_in_, 45, 45);
    for (Btn* b : {&set_, &bbs_, &arw_l_, &arw_r_}) b->p.start(b->a, b->on0, b->on0);
    for (Play& p : glow_p_) p = Play();
    std::fill_n(over_, (int)kTargets, false);
}

// --- behaviour --------------------------------------------------------------------------
std::vector<int> MainScreen::under(const Pointer& p) {
    std::vector<int> v;
    if (left_shown_ && btn_.hit("B_ArwL", p.x, p.y, s_.proj)) v.push_back(kArwL);
    else if (right_shown_ && btn_.hit("B_ArwR", p.x, p.y, s_.proj)) v.push_back(kArwR);
    else if (folder_) {                               // nothing of the menu behind the window answers
        if (window_->on_button(FolderWindow::kBack, p)) v.push_back(kSet);
        else if (window_->on_button(FolderWindow::kSettings, p)) v.push_back(kFolderSet);
        else for (int i = 0; i < kPerPage; i++) if (window_->on_tile(i, p)) {
            if (slots_[page * kPerPage + i].kind != Slot::kEmpty) v.push_back(kTile0 + i);
            break;
        }
    }
    else if (btn_.hit("B_Set", p.x, p.y, s_.proj)) v.push_back(kSet);
    else if (btn_.hit("B_Bbs", p.x, p.y, s_.proj)) v.push_back(kBbs);
    else if (sd_.hit("Ac", p.x, p.y, s_.proj)) v.push_back(kSd);
    else for (int i = 0; i < kPerPage; i++) if (grid_.hit(fmt("N_Ch_c%02d", i + 1), p.x, p.y, s_.proj)) {
        if (slots_[page * kPerPage + i].kind != Slot::kEmpty) v.push_back(kTile0 + i);
        break;
    }
    return v;
}

void MainScreen::focus(int t, bool on) {
    over_[t] = on;
    if (on) s_.hover(t < kPerPage ? "WIPL_SE_CH_TARGETTING" : "WIPL_SE_BT_TARGETTING",
                     [&](const Pointer& p) { const std::vector<int> v = under(p); return std::find(v.begin(), v.end(), t) != v.end(); }, t < kPerPage);
    auto go = [&](Btn& b) { if (on) b.p.start(b.a, b.on0, b.on1); else b.p.start(b.a, b.off0, b.off1); };
    if (t < kPerPage) { if (on) glow_p_[t].once(glow_on_); }                              // step() lets it fade once it has lit up fully
    else if (t == kArwL) go(arw_l_);
    else if (t == kArwR) go(arw_r_);
    else if (t == kSet) { if (folder_) window_->hover(FolderWindow::kBack, on); else go(set_); }
    else if (t == kFolderSet) window_->hover(FolderWindow::kSettings, on);
    else if (t == kBbs) go(bbs_);
    else if (t == kSd) sd_p_.start(on ? sd_over_ : sd_out_);
}

void MainScreen::turn(int dir) {
    if (turning_ || page + dir < 0 || page + dir >= pages_) return;
    s_.play("WSD_SELECT");                           // the click, and three fainter ticks after it
    if (folder_) { page += dir; arrows(); return; }   // a window's pages change where they are
    turning_ = dir;
    if (dir > 0) scroll_.start(scroll_a_, 40, 60); else scroll_.start(scroll_a_, 0, 20);
}

int MainScreen::arrow_pressed() {
    auto on = [&](int t) { return [this, t](const Pointer& p) { for (int k : under(p)) if (k == t) return true; return false; }; };
    if (left_shown_ && s_.pressed(kA, on(kArwL))) { ac_l_.start(arw_ac_l_, 10700, 10726); return -1; }
    if (right_shown_ && s_.pressed(kA, on(kArwR))) { ac_r_.start(arw_ac_r_, 10700, 10726); return 1; }
    if ((s_.down() & kPrev) && left_shown_) return -1;         // - and + leave the arrows as they are
    if ((s_.down() & kNext) && right_shown_) return 1;
    return 0;
}

int MainScreen::neighbour(int slot, int dir) const {
    for (int k = 1; k < kSlots; k++) {
        const int at = (slot + kSlots + dir * k) % kSlots;
        if (slots_[at].kind != Slot::kEmpty) return at;
    }
    return slot;
}

void MainScreen::arrows() { show_arrows(cycling_ || page > 0, cycling_ || page < pages_ - 1); }

void MainScreen::show_arrows(bool l, bool r) {
    if (l != left_shown_) { left_shown_ = l; end_l_.start(arw_end_l_, l ? 10150 : 10100, l ? 10160 : 10110); }
    if (r != right_shown_) { right_shown_ = r; end_r_.start(arw_end_r_, r ? 10150 : 10100, r ? 10160 : 10110); }
}

void MainScreen::leave() {
    balloons_.clear();
    left_ = true;                                     // the glow is still there in the frame of the press
    std::fill_n(over_, (int)kTargets, false);
    show_arrows(false, false);
}

void MainScreen::come_back() { arrows(); }

void MainScreen::leave_for_board() {
    show_arrows(false, false);
    lift_.start(lift_a_, 70, 87);
    sd_p_.once(sd_hide_);
}

void MainScreen::come_back_from_board() {
    lift_.start(lift_a_, 100, 117);
    sd_p_.start(sd_in_, -2, 45);                       // its picture comes a moment after the sheet
    for (Btn* b : {&set_, &bbs_}) b->p.start(b->a, b->on0, b->on0);
    for (Play& p : glow_p_) p = Play();
    std::fill_n(over_, (int)kTargets, false);
}

MainScreen::Choice MainScreen::step(bool input, bool arrows_only, bool frozen) {
    for (Play* p : {&scroll_, &clk_p_, &loop_p_, &end_l_, &end_r_, &ac_l_, &ac_r_, &sd_p_, &sd_glow_, &sd_flash_, &lift_, &set_.p, &bbs_.p, &arw_l_.p, &arw_r_.p, &signal_, &arrival_}) p->next();
    for (Play& p : glow_p_) p.next();
    if (left_) { for (Play& p : glow_p_) p = Play(); left_ = false; }
    balloons_.step();
    disc_.step();
    if (folder_) window_->step();
    noise_t_++;
    const bool even = s_.clock.second != second_ && s_.clock.second % 2 == 0;            // an even second begins
    second_ = s_.clock.second;
    if (++since_ == kClockWait) clk_p_.start(clk_change_);
    else if (even && since_ > kClockWait + clk_change_->frames) { clk_p_.start(clk_min_); clk_p_.next(); }   // the colon blinks
    for (Slot& s : slots_) {
        if (s.icon) s.icon->advance();
        if (s.inside) for (Slot& i : *s.inside) if (i.icon) i.icon->advance();
    }
    if (turning_ && scroll_.done()) { page += turning_; turning_ = 0; scroll_.start(scroll_a_, 0, 0); arrows(); }
    // With a channel in hand, or one just let go, the pointers do nothing else.
    if (carry_.state != Carry::kIdle) { balloons_.drop(); carry_step(); return kNothing; }

    // Pointing.
    bool now[kTargets] = {};
    // A folder's window on its way, or a button of its flashing: nothing else is to be done with it.
    const bool busy = folder_ && (closing_ || settings_ || window_->moving());
    if (frozen || closing_ || settings_) std::copy_n(over_, (int)kTargets, now);
    else if (busy) {}
    else if (input || arrows_only) for (const Pointer& p : s_.ptr) if (p.on) for (int t : under(p))
        if (input ? !turning_ || t >= kPerPage : t == kArwL || t == kArwR) now[t] = true;
    for (int t = 0; t < kTargets; t++) if (now[t] != over_[t]) focus(t, now[t]);
    for (int t = 0; t < kPerPage; t++) if (!now[t] && glow_p_[t].a == glow_on_ && glow_p_[t].done()) glow_p_[t].once(glow_off_);

    std::string name;
    Balloons::Place at;
    for (int t = 0; t < kTargets && name.empty(); t++) {
        if (!now[t]) continue;
        if (t < kPerPage) {
            const Slot& s = slots_[page * kPerPage + t];
            name = s.ch ? s.ch->name : s.kind == Slot::kDisc ? s_.files.text(0) : "";
            Mtx m = tile_at(page * kPerPage + t);
            at = {m.m[0][3], m.m[1][3] - (48 * m.m[1][1] + 22), -244, 244, 19, 20, true};
        } else if (t == kSet) { if (!folder_) { name = s_.files.text(14); at.x = -232; at.y = -105; } }
        else if (t == kBbs) { name = s_.files.text(15); at.x = 233; at.y = -106; }
        else if (t == kSd) { name = s_.files.text(160); at = {-152, -122, -194, 274}; }
    }
    if (name.empty()) balloons_.drop(); else balloons_.point(name, at);

    // Choosing.
    if (arrows_only) {
        const int d = frozen ? 0 : arrow_pressed();
        if (d) s_.play("WSD_SELECT");
        return d < 0 ? kEarlier : d > 0 ? kLater : kNothing;
    }
    if (!input) return kNothing;
    if (busy) return folder_step();
    if (!turning_ && pick_up()) return kNothing;
    auto on = [&](int t) { return [this, t](const Pointer& p) { for (int k : under(p)) if (k == t) return true; return false; }; };
    if (!turning_) if (const int d = arrow_pressed()) {
        // Reached by "+" or "-", a folder's arrows go on past its first and last page to what is beside it.
        if (cycling_ && (page + d < 0 || page + d >= pages_)) { s_.play("WSD_SELECT"); return d < 0 ? kEarlier : kLater; }
        turn(d);
    }
    if (turning_) return kNothing;
    for (int i = 0; i < kPerPage; i++) if (over_[i] && s_.pressed(kA, on(i))) { chosen = page * kPerPage + i; balloons_.drop(); return kOpen; }
    if (folder_) return folder_step();
    if (s_.pressed(kA, on(kSet))) { s_.play("WIPL_SE_DECIDE"); set_.p.start(set_.a, set_.press0, set_.press1); return kOptions; }
    // A on an empty place: a folder can be made there.
    for (const Pointer& p : s_.ptr) {
        if (!p.on || !(p.down & kA) || (p.held & kB) || !under(p).empty()) continue;
        for (int i = 0; i < kPerPage; i++)
            if (slots_[page * kPerPage + i].kind == Slot::kEmpty && grid_.hit(fmt("N_Ch_c%02d", i + 1), p.x, p.y, s_.proj)) {
                chosen = page * kPerPage + i;
                return kNewFolder;
            }
    }
    if (s_.pressed(kA, on(kBbs))) { s_.play("WIPL_SE_DECIDE"); bbs_.p.start(bbs_.a, bbs_.press0, bbs_.press1); return kBoard; }
    if (s_.pressed(kA, on(kSd))) { s_.play("WIPL_SE_DECIDE"); sd_p_.start(sd_on_); return kSdMenu; }
    return kNothing;
}

Mtx MainScreen::tile_at(int slot) const {
    int i = slot % kPerPage;
    if (folder_ && !behind_) return window_->tile(i);
    return Mtx::translate(-192.0f + 128 * (i % 4), 145.0f - 96 * (i / 4));
}

// --- picture ----------------------------------------------------------------------------
// Today as the console writes it: each kind of console, and each of its languages, has its own way.
// Read off recordings of the Wii Menu.
std::string MainScreen::date_text(const Clock& c) const {
    const std::string day = s_.files.text(110 + (c.weekday + 6) % 7);
    const char* const w = day.c_str();
    const int m = c.month, d = c.day, language = s_.set.language;
    switch (s_.set.region) {
    case 0: return fmt("%d月%d日(%s)", m, d, w);                            // Japan
    case 4: return fmt("%d월 %d일(%s)", m, d, w);                           // Korea
    case 2:                                                                // Europe, with two digits each
        if (language == 2) return fmt("%02d.%02d. (%s)", d, m, w);         // German
        return fmt(language == 4 || language == 6 ? "%s %02d-%02d" : "%s %02d/%02d", w, d, m);      // Spanish, Dutch
    default:                                                               // America
        if (language == 4) return fmt("%s %02d-%02d", w, d, m);            // Spanish
        if (language == 3) return fmt("%s %02d-%02d", w, m, d);            // French
        return fmt("%s %d/%d", w, m, d);                                   // English alone has no leading noughts
    }
}

void MainScreen::clock_digits() {
    const Clock& c = s_.clock;
    // Europe counts to 24; America writes AM and PM after the time, Japan and Korea before it.
    // Noon is 12 o'clock, but in Japan 0 o'clock.
    const int region = s_.set.region;
    const bool half = region != 2;
    const int h = region == 2 ? c.hour : region == 0 ? c.hour % 12 : (c.hour + 11) % 12 + 1;
    auto num = [&](const char* pane, int d) { clock_.set_texture(pane, 0, d < 0 ? std::string("my_Clock_aa.tpl") : fmt("my_Clock_a%d.tpl", d)); };
    num("Clock3", h >= 10 ? h / 10 : -1); num("Clock2", h % 10); num("Clock1", c.minute / 10); num("Clock0", c.minute % 10);
    const bool before = region == 0 || region == 4;
    clock_.at("AM_PM").show(before);
    clock_.at("AM_PM_R").show(half && !before);
    for (const char* n : {"AM_PM", "AM_PM_R"}) clock_.set_texture(n, 0, c.hour < 12 ? "my_Clock_b0.tpl" : "my_Clock_b1.tpl");
}

void draw_minis(const Projection& p, const TileShape& shape, const std::vector<Slot>& inside, const Mtx& m, float alpha, int columns, int most,
                float x, float y, float dx, float dy, float scale, const int* clip) {
    int n = 0;
    auto edge = [](float v) { return (int)std::ceil(v - 7.0f / 12); };
    for (const Slot& s : inside) {
        if (s.kind != Slot::kChannel || !s.icon) continue;
        if (n == most) break;
        const Mtx at = m * Mtx::translate(x + dx * (n % columns), y - dy * (n / columns)) * Mtx::scale(scale, scale);
        n++;
        const float hw = kTileW / 2 * at.m[0][0] * p.kx, hh = kTileH / 2 * at.m[1][1] * p.ky;
        const float cx = p.cx + at.m[0][3] * p.kx, cy = p.cy - at.m[1][3] * p.ky;
        int x0 = edge(cx - hw), x1 = edge(cx + hw), y0 = edge(cy - hh), y1 = edge(cy + hh);
        if (clip) x0 = std::max(x0, clip[0]), y0 = std::max(y0, clip[1]), x1 = std::min(x1, clip[0] + clip[2]), y1 = std::min(y1, clip[1] + clip[3]);
        x0 = std::max(x0, 0); y0 = std::max(y0, 0); x1 = std::min(x1, gfx::kW); y1 = std::min(y1, gfx::kH);
        if (x1 <= x0 || y1 <= y0) continue;
        gfx::scissor(x0, y0, x1 - x0, y1 - y0);
        shape.clip(at);
        gfx::fill((float)x0, (float)y0, (float)(x1 - x0), (float)(y1 - y0), rgba(255, 255, 255, (int)(255 * alpha)));
        s.icon->draw(p, at, alpha);
        gfx::clip_end();
        shape.rim(at, alpha);
    }
    if (clip) gfx::scissor(clip[0], clip[1], clip[2], clip[3]);
    else gfx::scissor_off();
}

void MainScreen::tile(int pg, int i, const Mtx& m, float alpha) {
    if (pg < 0 || pg >= (behind_ ? kPages : pages_)) return;
    if (behind_) draw_slot(*outer_, pg * kPerPage + i, m, alpha, false);
    else draw_slot(slots_, pg * kPerPage + i, m, alpha, true);
}

void MainScreen::draw_slot(const std::vector<Slot>& of, int slot, const Mtx& m, float alpha, bool carried) {
    const Projection& p = s_.proj;
    float hw = kTileW / 2 * m.m[0][0] * p.kx, hh = kTileH / 2 * m.m[1][1] * p.ky, cx = p.cx + m.m[0][3] * p.kx, cy = p.cy - m.m[1][3] * p.ky;
    // The same pixels the tile's rectangle would cover: the GPU tests each one at 7/12 of it.
    auto edge = [](float v) { return (int)std::ceil(v - 7.0f / 12); };
    int x0 = edge(cx - hw), x1 = edge(cx + hw), y0 = edge(cy - hh), y1 = edge(cy + hh);
    const Slot& s = of[slot];
    if (s.kind == Slot::kDisc) { disc_at_ = m; disc_alpha_ = alpha; }        // the disc beside it may show when the tile does not
    if (x1 <= 0 || y1 <= 0 || x0 >= gfx::kW || y0 >= gfx::kH) return;
    gfx::scissor(x0, y0, x1 - x0, y1 - y0);
    if (s.kind == Slot::kDisc) disc_.draw(p, m, alpha);
    else if (s.kind == Slot::kEmpty || !s.icon || (carried && carry_.state == Carry::kHeld && slot == carry_.from)) { noise_a_->apply(std::fmod(noise_t_ + s.noise, (float)noise_a_->frames)); noise_.draw(p, m, alpha); }
    else {
        s.icon->draw(p, m, alpha);
        if (s.inside) {
            const int clip[4] = {x0, y0, x1 - x0, y1 - y0};
            draw_minis(p, shape_, *s.inside, m, alpha, 2, 4, -27, 13, 54, 39, 0.375f, clip);
        }
    }
    if (carried) carry_tile(slot, m, alpha);
    gfx::scissor_off();
}

void MainScreen::draw_folder(const Mtx& view, const Mtx& bar, bool arrows) {
    const Projection& p = s_.proj;
    {                                                 // the menu as it was
        behind_ = true;
        const int inner = page;
        page = outer_page_;
        for (const char* n : {"T_Day_a", "T_Day_b", "T_Day_c"}) bar_.set_text(n, date_text(s_.clock));
        bar_.at("N_TopBack").srt[Pane::X] = 0;
        signal_.apply();
        arrival_.apply();
        for (Play* q : {&loop_p_, &set_.p, &bbs_.p}) q->apply();
        bar_.draw(p, bar);
        buttons_part(false, bar);
        draw_sheet(view, bar);
        page = inner;
        behind_ = false;
    }
    const Mtx v = window_->draw(view);
    bool empty = true;
    for (int k = 0; k < kFolderPlaces && k < (int)slots_.size(); k++) empty = empty && slots_[k].kind == Slot::kEmpty;
    if (empty) window_->draw_hint(v, tr(Tr::kEmptyFolder, s_.set.language));
    else for (int i = 0; i < kPerPage; i++) {
        const Mtx at = v * window_->tile(i);
        shape_.clip(at);
        draw_slot(slots_, page * kPerPage + i, at, 1, true);
        gfx::clip_end();
        shape_.rim(at, 1);
    }
    for (int i = 0; i < kPerPage; i++) if (glow_p_[i].a) { glow_p_[i].apply(); glow_.draw(p, v * window_->tile(i)); }
    if (arrows) {
        for (Play* q : {&loop_p_, &end_l_, &end_r_, &arw_l_.p, &arw_r_.p, &ac_l_, &ac_r_}) q->apply();
        buttons_part(true, view);
    }
    carry_draw();
}

void MainScreen::draw(const Mtx& view, const Mtx& bar, bool arrows) {
    if (folder_) { draw_folder(view, bar, arrows); return; }
    const Projection& p = s_.proj;
    for (const char* n : {"T_Day_a", "T_Day_b", "T_Day_c"}) bar_.set_text(n, date_text(s_.clock));
    bar_.at("N_TopBack").srt[Pane::X] = 0;
    signal_.apply();
    arrival_.apply();
    for (Play* q : {&loop_p_, &end_l_, &end_r_, &set_.p, &bbs_.p, &arw_l_.p, &arw_r_.p, &ac_l_, &ac_r_}) q->apply();

    // The sheet with the channels casts its shadow on the buttons; only the arrows lie on top.
    bar_.draw(p, bar);
    buttons_part(false, bar);
    draw_sheet(view, bar);
    if (arrows) buttons_part(true, view);
}

void MainScreen::draw_sheet(const Mtx& view, const Mtx& bar) {
    const Projection& p = s_.proj;
    view_ = view;
    clock_digits();
    clk_p_.apply();
    scroll_.apply();
    lift_.apply();
    static const char* const kMask[] = {"Picture_04", "Picture_02", "Picture_00", "Picture_01", "Picture_03"};
    for (int d = 0; d < 5; d++) {                     // no holes and edges where there is no page
        bool there = page + d - 2 >= 0 && page + d - 2 < (behind_ ? kPages : pages_);
        grid_.at(kMask[d]).show(there); grid_.at(fmt("Edge%d", d)).show(there);
    }
    sd_.at("N_Btn_On").show(sd_inserted); sd_.at("N_Btn_Off").show(!sd_inserted);
    sd_p_.apply();
    sd_glow_.apply();
    if (sd_flash_.on) sd_flash_.apply();              // over whatever else the button is doing
    sd_.draw(p, bar);
    disc_alpha_ = 0;
    grid_.draw(p, view);
    for (int i = 0; i < kPerPage; i++) if (glow_p_[i].a && !turning_ && !behind_) { glow_p_[i].apply(); glow_.draw(p, view * tile_at(page * kPerPage + i)); }
    if (disc_alpha_ > 0) disc_.draw_beside(p, disc_at_, disc_alpha_);
    if (!behind_) carry_draw();                       // under the arrows, which are drawn after the sheet
}

// The layout with the two round buttons also holds the arrows: draws the one or the other.
void MainScreen::buttons_part(bool arrows, const Mtx& view) {
    for (const char* n : {"N_ArwL", "N_ArwR"}) btn_.at(n).show(arrows);
    for (const char* n : {"N_BtnL_a0", "N_BtnL_a1"}) btn_.at(n).show(!arrows);
    for (const char* n : {"N_BtnR_a0", "N_BtnR_a1"}) btn_.at(n).show(!arrows);
    btn_.draw(s_.proj, view);
}

void MainScreen::draw_arrows() {
    for (Play* q : {&loop_p_, &end_l_, &end_r_, &arw_l_.p, &arw_r_.p, &ac_l_, &ac_r_}) q->apply();
    buttons_part(true, Mtx());
}

}  // namespace mnw
