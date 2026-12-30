#include "sd_screen.h"

#include <cmath>

namespace mnw {

namespace {
constexpr int kSdPages = 20, kPerSdPage = 12;
constexpr float kTileW = 128, kTileH = 96;
constexpr int kWelcomeAfter = 5;                      // frames from the fade's end to the welcome
constexpr int kBoxAfterWelcome = 9;                   // and from the welcome's end to the box
const char* const kBar = "mn_SDcardMenu_b";
// The menu's own messages: the welcome's pages, and those the "?" brings up.
constexpr int kWelcome[] = {157, 158, 159, 202}, kHelpPages[] = {201, 158, 159};
constexpr int kMsgNext = 163, kMsgClose = 164, kMsgBack = 165, kWiiMenuName = 168, kHelpName = 166, kTitle = 160, kNoCard = 169, kReading = 170;
constexpr int kWithWait = 159, kWithHelp = 202;       // the pages with a picture in them
}  // namespace

SdScreen::SdScreen(Shared& s, int& music) : s_(s), balloons_(s), dialog_(s), view_(s, music), music_(music) {}

void SdScreen::load() {
    if (grid_) return;
    const Arc sel = s_.files.layout("sdChanSel"), buttons = s_.files.layout("sdButton");
    auto make = [&](const Arc& a, const char* name) { return std::unique_ptr<Layout>(new Layout(a, name, s_.files.fonts)); };
    std::unique_ptr<Layout> grid = make(sel, "mn_SDcardMenu_a");
    empty_ = make(sel, "mn_SDcardMenu_d");
    glow_ = make(sel, "my_IplTop_d");
    count_ = make(sel, "mn_SDcardMenu_page");
    box_ = make(sel, "mn_nocard");
    help_icon_ = make(sel, "help_btn");
    wait_icon_ = make(sel, "wait_icon");
    bar_ = make(buttons, kBar);

    scroll_ = grid->anim_only("mn_SDcardMenu_a", {"N_ChAll"});
    noise_ = empty_->anim("mn_SDcardMenu_d");
    glow_on_ = glow_->anim("my_IplTop_d_FocusOn");
    glow_off_ = glow_->anim("my_IplTop_d_FocusOff");
    wait_loop_ = wait_icon_->anim("wait_icon_wait_loop");
    box_in_ = box_->anim("mn_nocard_in");
    box_out_ = box_->anim("mn_nocard_out");
    load_in_ = box_->anim("mn_nocard_in_02");
    load_out_ = box_->anim("mn_nocard_out_02");
    spin_ = box_->anim("mn_nocard_wait", "G_Wait");

    auto part = [&](const std::string& file, const char* group) { return bar_->anim(std::string(kBar) + file, group); };
    arw_loop_ = part("_arw_wating_roop", "G_ArwRoop");
    for (int i = 0; i < 2; i++) {
        const std::string side = i ? "_arwr" : "_arwl";
        const char* const g = i ? "G_ArwR_Focus" : "G_ArwL_Focus";
        end_in_[i] = part(side + "_in", i ? "G_ArwR_End" : "G_ArwL_End");
        end_out_[i] = part(side + "_out", i ? "G_ArwR_End" : "G_ArwL_End");
        over_anim_[i] = part(side + "_rollover", g);
        off_anim_[i] = part(side + "_rollout", g);
        press_[i] = part(side + "_on", i ? "G_ArwR_Ac" : "G_ArwL_Ac");
    }
    for (int t : {(int)kHelp, (int)kWiiMenu}) {
        const std::string name = t == kHelp ? "_btn_help" : "_btn_wiimenu";
        const char* const g = t == kHelp ? "G_BR" : "G_BL";
        over_anim_[t] = part(name + "_rollover", g);
        off_anim_[t] = part(name + "_rollout", g);
        press_[t] = part(name + "_on", g);
    }

    if (Pane* q = grid->pane("ChMask")) q->show(false);
    for (const char* n : {"Picture_16", "ChangeTex16x9"}) if (Pane* q = grid->pane(n)) q->show(false);
    if (s_.proj.wide) for (int i = 0; i < 5; i++) {   // as on the first screen, the sheet has other holes there
        grid->set_texture(fmt("Picture_%02d", i), 0, "IplTopMask16x9.tpl");
        grid->set_texture(fmt("Edge%d", i), 0, "IplTopMaskEdge16x9.tpl");
    }
    for (int d = 0; d < 5; d++) for (int i = 0; i < kPerSdPage; i++)
        if (Pane* q = grid->pane(std::string("N_Ch_") + char('a' + d) + fmt("%02d", i + 1)))
            q->hook = [this, d, i](const Mtx& m, float a) { tile(page_ + d - 2, i, m, a); };
    for (int d = 0; d < 3; d++) if (Pane* q = grid->pane(fmt("N_Clock%d", d))) {     // where the clock is: the page's number
        q->show(true);
        q->hook = [this, d](const Mtx& m, float a) {
            const int p = page_ + d - 1;
            if (p < 0 || p >= kSdPages) return;
            count_->set_text("TextBox_00", fmt("%d", p + 1));
            count_->set_text("T_Page00", fmt("/%d", kSdPages));
            count_->draw(s_.proj, Mtx::translate(m.m[0][3], m.m[1][3]), a);
        };
    }
    bar_->set_text("T_page", s_.files.text(kTitle));
    box_->set_text("T_TimerMes", s_.files.text(kNoCard));
    box_->set_text("T_TimerMes_01", s_.files.text(kReading));
    grid_ = std::move(grid);
}

bool SdScreen::open() {
    try { load(); } catch (const std::exception&) { grid_.reset(); return false; }
    try { view_.load(); } catch (const std::exception&) { view_.forget(); }    // then channels do not open
    view_.drop();
    if (!scroll_ || !noise_ || !box_in_ || !load_in_ || !load_out_) { grid_.reset(); return false; }
    page_ = turning_ = 0;
    noise_t_ = 0;
    for (float& t : starts_) t = (float)(std::rand() % std::max(1, noise_->frames));
    scroll_p_.start(scroll_, 0, 0);
    loop_p_.start(arw_loop_);
    loop_p_.loop = true;
    left_shown_ = false;
    right_shown_ = true;
    end_p_[0].start(end_out_[0]);
    end_p_[0].at = end_p_[0].to;                      // the left arrow is away on the first page
    end_p_[0].on = false;
    end_p_[1].start(end_in_[1]);
    end_p_[1].at = end_p_[1].to;
    end_p_[1].on = false;
    for (int t = 0; t < kTargets; t++) { point_p_[t] = press_p_[t] = Play(); over_[t] = false; }
    for (Play& p : glow_p_) p = Play();
    box_state_ = kNoBox;
    box_p_ = spin_p_ = Play();
    wait_p_.start(wait_loop_);
    balloons_.clear();
    dialog_.drop();
    in_dialog_ = leaving_ = false;
    wait_ = settle_ = 0;
    forget_card();
    return true;
}

// --- the card ---------------------------------------------------------------------------
void SdScreen::forget_card() {
    if (job_ && !job_->done) s_.background([] {});     // it has the card: let it finish
    job_.reset();
    card_ = nullptr;
    places_.clear();
    icons_.clear();
    for (bool& a : asked_) a = false;
    over_tile_ = -1;
}

// Reads the names and places, or else the icons of the page shown or of one next to it.
void SdScreen::start_job(bool names) {
    if ((!names && !card_) || !s_.card_decrypt || (job_ && !job_->done)) return;
    int page = -1;
    if (!names) {
        for (int d : {0, 1, -1})
            if (page < 0 && page_ + d >= 0 && page_ + d < kSdPages && !asked_[page_ + d]) page = page_ + d;
        if (page < 0) return;
    }
    std::shared_ptr<Job> job = std::make_shared<Job>();
    job_ = job;
    Shared* s = &s_;
    Nand* card = card_;
    std::vector<std::pair<int, std::shared_ptr<Channel>>> wanted;
    if (names) page = page_;
    else for (int i = 0; i < kPerSdPage; i++) if (const std::shared_ptr<Channel>& c = places_[page * kPerSdPage + i]) wanted.push_back({page * kPerSdPage + i, c});
    asked_[page] = true;
    s_.background([s, job, card, names, page, wanted]() mutable {
        try {
            if (names) {
                card = s->open_card ? s->open_card() : nullptr;
                job->card = card;
                if (!card) { job->done = true; return; }
                job->places = SdChannels::read(*card, s->nand, s->card_decrypt, s->set.language);
                for (int i = 0; i < kPerSdPage; i++) if (const std::shared_ptr<Channel>& c = job->places[page * kPerSdPage + i]) wanted.push_back({page * kPerSdPage + i, c});
            }
            for (auto& w : wanted) {
                // A copy takes the icon's bytes: the screen is reading the names meanwhile.
                Channel c = *w.second;
                if (SdChannels::icon(*card, s->nand, s->card_decrypt, c)) job->icons.push_back({w.first, channel_icon(*s, c)});
            }
        } catch (const std::exception&) {}
        job->done = true;
    });
}

void SdScreen::take_job() {
    if (!job_ || !job_->done) return;
    if (job_->card) card_ = job_->card;
    if (!job_->places.empty()) {
        places_ = std::move(job_->places);
        icons_.assign(kSdPlaces, nullptr);
    }
    if (!icons_.empty()) for (auto& i : job_->icons) {
        icons_[i.first] = std::move(i.second);
        if (icons_[i.first]) icons_[i.first]->shuffle();
    }
    job_.reset();
}

// --- the welcome ------------------------------------------------------------------------
std::string SdScreen::welcome_path() { return "/title/00000001/00000002/data/iplsave.bin"; }

// The menu's own file says whether the welcome is still to be shown; it ends with an MD5 of the rest.
bool SdScreen::welcome_due() {
    if (welcomed_) return false;
    Bytes b;
    if (s_.nand.read(welcome_path(), b) && b.size() == 0x4C0 && View(b).tag(0, "RIPL")) return b[0x31F] != 0;
    return true;
}

void SdScreen::welcome_done() {
    welcomed_ = true;
    Bytes b;
    if (!s_.nand.read(welcome_path(), b) || b.size() != 0x4C0 || !View(b).tag(0, "RIPL") || !b[0x31F]) return;
    b[0x31F] = 0;
    md5(b.data(), 0x4B0, &b[0x4B0]);
    if (s_.save_file) s_.save_file(welcome_path(), b);
}

void SdScreen::page_dialog(int to) {
    const int count = help_ ? 3 : 4;
    dialog_page_ = to;
    const int message = help_ ? kHelpPages[to] : kWelcome[to];
    const std::string left = !help_ && !to ? "" : s_.files.text(kMsgBack), right = s_.files.text(to == count - 1 ? kMsgClose : kMsgNext);
    if (in_dialog_) dialog_.turn(s_.files.text(message), left, right);
    else {
        dialog_.open_pages(s_.files.text(message), left, right);
        in_dialog_ = dialog_.active();
    }
}

// --- behaviour --------------------------------------------------------------------------
bool SdScreen::under(int t, const Pointer& p) {
    static const char* const kBound[] = {"B_ArwL", "B_ArwR", "B_Help", "B_Wiimenu"};
    if (t == kArwL && !left_shown_) return false;
    if (t == kArwR && !right_shown_) return false;
    return bar_->hit(kBound[t], p.x, p.y, s_.proj);
}

void SdScreen::focus(int t, bool on) {
    over_[t] = on;
    point_p_[t].once(on ? over_anim_[t] : off_anim_[t]);
    if (on) s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return under(t, p); });
}

void SdScreen::turn(int dir) {
    if (turning_ || page_ + dir < 0 || page_ + dir >= kSdPages) return;
    turning_ = dir;
    s_.play("WSD_SELECT");
    if (dir > 0) scroll_p_.start(scroll_, 40, 60); else scroll_p_.start(scroll_, 0, 20);
}

// Nothing in the slot: the box says so, and stays. A card: it is read, with the box saying so.
void SdScreen::look() {
    if (!s_.card) {
        if (card_) forget_card();
        if (box_state_ != kNothing) { box_state_ = kNothing; box_p_.once(box_in_); spin_p_ = Play(); }
        return;
    }
    if (box_state_ == kNothing || (box_state_ == kNoBox && !box_p_.a)) {
        box_state_ = kLoading;
        box_p_.once(load_in_);
        spin_p_.start(spin_);
        spin_p_.loop = true;
        forget_card();
        start_job(true);
    } else if (box_state_ == kLoading && box_p_.done() && (!job_ || job_->done)) {
        box_state_ = kGoing;
        box_p_.once(load_out_);
    } else if (box_state_ == kGoing && box_p_.done()) box_state_ = kNoBox;       // box_p_ stays at its end: read
}

bool SdScreen::step(bool input) {
    for (Play* p : {&scroll_p_, &loop_p_, &end_p_[0], &end_p_[1], &box_p_, &spin_p_, &wait_p_}) p->next();
    for (Play& p : point_p_) p.next();
    for (Play& p : press_p_) p.next();
    for (Play& p : glow_p_) p.next();
    noise_t_++;
    balloons_.step();
    if (turning_ && scroll_p_.done()) {
        page_ += turning_;
        turning_ = 0;
        scroll_p_.start(scroll_, 0, 0);
        show_arrows(page_ > 0, page_ < kSdPages - 1);
    }
    if (leaving_) return false;

    if (in_dialog_) {
        if (dialog_.step(input) && dialog_.active()) {         // a button: the next page, the one before, or away
            const int count = help_ ? 3 : 4, to = dialog_page_ + (dialog_.chosen() == 1 ? 1 : -1);
            if (to >= 0 && to < count) page_dialog(to);
            else { dialog_.close(); if (!help_) { welcome_done(); settle_ = kBoxAfterWelcome; } }
        }
        in_dialog_ = dialog_.active();
        return false;
    }
    if (welcome_due()) {                              // it comes up a moment after the screen
        if (input && wait_++ >= kWelcomeAfter) { help_ = false; page_dialog(0); if (!in_dialog_) welcomed_ = true; }
        return false;
    }
    take_job();
    if (view_.active() && !s_.card) {                 // taken out with a channel open: back at once
        view_.drop();
        show_arrows(page_ > 0, page_ < kSdPages - 1);
        if (Sounds* a = s_.sounds) music_ = a->play("WIPL_BGM_MENU");
    }
    if (settle_) settle_--; else look();
    if (box_state_ != kLoading && !places_.empty()) {
        start_job(false);
        // Icons far from the page shown are let go.
        for (int pg = 0; pg < kSdPages; pg++)
            if (asked_[pg] && std::abs(pg - page_) > 2 && !job_) {
                asked_[pg] = false;
                for (int i = 0; i < kPerSdPage; i++) icons_[pg * kPerSdPage + i].reset();
            }
    }
    for (const std::shared_ptr<Picture>& i : icons_) if (i) i->advance();
    if (view_.active()) { step_view(input); return false; }

    bool now[kTargets] = {};
    if (input) for (const Pointer& p : s_.ptr) if (p.on) for (int t = 0; t < kTargets; t++) if (under(t, p) && (!turning_ || t >= kHelp)) now[t] = true;
    for (int t = 0; t < kTargets; t++) if (now[t] != over_[t]) focus(t, now[t]);
    if (now[kWiiMenu]) balloons_.point(s_.files.text(kWiiMenuName), {-229, -106});
    else if (now[kHelp]) balloons_.point(s_.files.text(kHelpName), {229, -114, -274, 248});
    else {
        int on = -1;
        if (input && !turning_) for (const Pointer& q : s_.ptr) if (q.on && on < 0) on = tile_under(q);
        point_tile(on);
    }
    for (int i = 0; i < kPerSdPage; i++) if (i != over_tile_ && glow_p_[i].a == glow_on_ && glow_p_[i].done()) glow_p_[i].once(glow_off_);
    if (!input) return false;

    auto pressed = [&](int t) { return s_.pressed(kA, [&](const Pointer& p) { return under(t, p); }); };
    if (!turning_) {
        const int d = pressed(kArwL) ? -1 : pressed(kArwR) ? 1 : (s_.down() & kPrev) ? -1 : (s_.down() & kNext) ? 1 : 0;
        if (d && page_ + d >= 0 && page_ + d < kSdPages) {
            if (over_[d > 0]) press_p_[d > 0].once(press_[d > 0]);
            turn(d);
        }
    }
    if (pressed(kHelp)) {
        s_.play("WIPL_SE_DECIDE");
        press_p_[kHelp].once(press_[kHelp]);
        balloons_.drop();
        help_ = true;
        page_dialog(0);
    } else if (pressed(kWiiMenu)) {
        s_.play("WIPL_SE_DECIDE");
        press_p_[kWiiMenu].once(press_[kWiiMenu]);
        leaving_ = true;
        return true;
    } else if (!turning_ && over_tile_ >= 0 && s_.pressed(kA, [&](const Pointer& p) { return tile_under(p) == over_tile_; })) open_view(over_tile_);
    return false;
}

void SdScreen::show_arrows(bool left, bool right) {
    const bool shown[2] = {left, right};
    bool* const was[2] = {&left_shown_, &right_shown_};
    for (int i = 0; i < 2; i++) if (shown[i] != *was[i]) { *was[i] = shown[i]; end_p_[i].once(shown[i] ? end_in_[i] : end_out_[i]); }
}

int SdScreen::neighbour(int place, int dir) const {
    for (int k = 1; k < kSdPlaces; k++) {
        const int at = (place + kSdPlaces + dir * k) % kSdPlaces;
        if (places_[at]) return at;
    }
    return place;
}

void SdScreen::open_view(int i) {
    const int place = page_ * kPerSdPage + i;
    if (!grid_ || icons_.empty() || !icons_[place]) return;
    try { view_.load(); } catch (const std::exception&) { view_.forget(); return; }
    view_place_ = place;
    view_.open(mats_[i]);
    view_.show(icons_[place], places_[place]->name);
    balloons_.clear();
    over_tile_ = -1;
    for (Play& p : glow_p_) p = Play();
    for (int t = 0; t < kTargets; t++) { over_[t] = false; point_p_[t] = Play(); }
    show_arrows(false, false);
}

void SdScreen::step_view(bool input) {
    const bool was = view_.shown();
    const bool back = view_.step(input);
    if (back) { show_arrows(page_ > 0, page_ < kSdPages - 1); return; }
    const bool several = neighbour(view_place_, 1) != view_place_;
    if (!was && view_.shown()) show_arrows(several, several);
    if (was && !view_.shown()) show_arrows(false, false);        // on the way out
    // The next channel's icon may still be coming off the card.
    if (view_.wants_channel()) {
        const int page = view_place_ / kPerSdPage;
        if (icons_[view_place_] || (asked_[page] && !job_)) view_.show(icons_[view_place_], places_[view_place_]->name);
    }
    bool now[kTargets] = {};
    if (input && view_.shown()) for (const Pointer& p : s_.ptr) if (p.on) for (int t : {(int)kArwL, (int)kArwR}) if (under(t, p)) now[t] = true;
    for (int t : {(int)kArwL, (int)kArwR}) if (now[t] != over_[t]) focus(t, now[t]);
    if (!input || !view_.shown() || view_.changing() || !several) return;
    auto pressed = [&](int t) { return s_.pressed(kA, [&](const Pointer& p) { return under(t, p); }); };
    const int d = pressed(kArwL) ? -1 : pressed(kArwR) ? 1 : (s_.down() & kPrev) ? -1 : (s_.down() & kNext) ? 1 : 0;
    if (!d) return;
    if (over_[d > 0]) press_p_[d > 0].once(press_[d > 0]);
    s_.play("WSD_SELECT");
    view_.change();
    view_place_ = neighbour(view_place_, d);
    if (view_place_ / kPerSdPage != page_) {          // the menu behind goes to its page, out of sight
        page_ = view_place_ / kPerSdPage;
        scroll_p_.start(scroll_, 0, 0);
    }
}

int SdScreen::tile_under(const Pointer& p) {
    if (places_.empty() || box_state_ != kNoBox) return -1;
    for (int i = 0; i < kPerSdPage; i++)
        if (grid_->hit(fmt("N_Ch_c%02d", i + 1), p.x, p.y, s_.proj)) return places_[page_ * kPerSdPage + i] ? i : -1;
    return -1;
}

// The channel pointed at glows, is named, and is announced as on the first screen.
void SdScreen::point_tile(int i) {
    if (i != over_tile_) {
        over_tile_ = i;
        if (i >= 0) {
            s_.hover("WIPL_SE_CH_TARGETTING", [&](const Pointer& p) { return tile_under(p) == i; }, true);
            glow_p_[i].once(glow_on_);
        }
    }
    if (i < 0) { balloons_.drop(); return; }
    const Mtx& m = mats_[i];
    balloons_.point(places_[page_ * kPerSdPage + i]->name, {m.m[0][3], m.m[1][3] - 70, -244, 244, 19, 20, true});
}

// --- picture ----------------------------------------------------------------------------
void SdScreen::tile(int page, int i, const Mtx& m, float alpha) {
    if (page < 0 || page >= kSdPages) return;
    if (page == page_ && !view_.active()) mats_[i] = m;
    const Projection& p = s_.proj;
    const float hw = kTileW / 2 * m.m[0][0] * p.kx, hh = kTileH / 2 * m.m[1][1] * p.ky, cx = p.cx + m.m[0][3] * p.kx, cy = p.cy - m.m[1][3] * p.ky;
    auto edge = [](float v) { return (int)std::ceil(v - 7.0f / 12); };
    const int x0 = edge(cx - hw), x1 = edge(cx + hw), y0 = edge(cy - hh), y1 = edge(cy + hh);
    if (x1 <= 0 || y1 <= 0 || x0 >= gfx::kW || y0 >= gfx::kH) return;
    gfx::scissor(x0, y0, x1 - x0, y1 - y0);
    if (Picture* icon = icons_.empty() ? nullptr : icons_[page * kPerSdPage + i].get()) icon->draw(p, m, alpha);
    else {
        noise_->apply(std::fmod(noise_t_ + starts_[i], (float)noise_->frames));
        empty_->draw(p, m, alpha);
    }
    gfx::scissor_off();
}

void SdScreen::draw() {
    if (!grid_) return;
    const Projection& p = s_.proj;
    scroll_p_.apply();
    static const char* const kMask[] = {"Picture_04", "Picture_02", "Picture_00", "Picture_01", "Picture_03"};
    for (int d = 0; d < 5; d++) {                     // no holes and edges where there is no page
        const bool there = page_ + d - 2 >= 0 && page_ + d - 2 < kSdPages;
        if (Pane* q = grid_->pane(kMask[d])) q->show(there);
        if (Pane* q = grid_->pane(fmt("Edge%d", d))) q->show(there);
    }
    loop_p_.apply();
    for (const Play& q : end_p_) q.apply();
    for (const Play& q : point_p_) q.apply();
    for (const Play& q : press_p_) q.apply();
    if (view_.active()) {
        view_.draw([&](const Mtx& view, const Mtx& bar) {
            bar_->draw_only("background", p, bar);
            grid_->draw(p, view);
            for (const char* n : {"N_BtnL", "N_BtnR", "N_T"}) bar_->draw_only(n, p, bar);
        });
        for (const char* n : {"N_ArwL", "N_ArwR"}) bar_->draw_only(n, p);       // no camera moves the arrows
        return;
    }
    bar_->draw_only("background", p);
    grid_->draw(p);
    for (int i = 0; i < kPerSdPage; i++) if (glow_p_[i].a && !turning_) { glow_p_[i].apply(); glow_->draw(p, mats_[i]); }
    for (const char* n : {"N_Top", "N_T"}) bar_->draw_only(n, p);
    balloons_.draw();
    if (box_state_ != kNoBox) {
        box_p_.apply();
        spin_p_.apply();
        box_->draw(p);
    }
    if (in_dialog_) {
        dialog_.draw();
        const int message = help_ ? kHelpPages[dialog_page_] : kWelcome[dialog_page_];
        if (message == kWithWait) {
            wait_p_.apply();
            wait_icon_->draw(p, dialog_.place() * Mtx::translate(0, 75), dialog_.ink());
        } else if (message == kWithHelp) help_icon_->draw(p, dialog_.place() * Mtx::translate(0, 109), dialog_.ink());
    }
}

}  // namespace mnw
