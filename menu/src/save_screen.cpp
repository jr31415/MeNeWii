#include "save_screen.h"

#include <algorithm>

namespace mnw {

namespace {
// The menu's messages.
constexpr u32 kMsgBlocksOpen = 156, kMsgMove = 167, kMsgCopy = 178, kMsgErase = 189, kMsgBlank = 242,
              kMsgNoCard = 289, kMsgWii = 317, kMsgSdCard = 318;
constexpr int kZoom = 12;                             // frames the window takes to reach the middle
constexpr float kEdge = 244;                          // name tags stay this side of the picture's edges

// An animation is over in the frame that shows its last picture: what follows it starts in the next.
bool finished(const Play& p) { return !p.on || p.at == p.to; }

Tex tpl_texture(const Bytes& file, int index) {
    View d(file);
    const size_t entry = d.r32(8) + 8 * (size_t)index, head = d.r32(entry);
    const int h = d.r16(head), w = d.r16(head + 2), fmt = (int)d.r32(head + 4);
    return gfx::tex_native(fmt, w, h, d.from(d.r32(head + 8)));
}
}  // namespace

SaveScreen::SaveScreen(Shared& s)
    : s_(s), base_(s.files.layout("wiiMem"), "it_ObjCubeEdit_a", s.files.fonts),
      win_(s.files.layout("wiiMem"), "081210_sys4_mn_DataDetail_a", s.files.fonts), balloons_(s) {
    auto base = [this](const char* name, const char* group) { return base_.anim(std::string("it_ObjCubeEdit_a_") + name, group); };
    data_in_ = base("DataIn", "G_DataAll");
    data_out_ = base("DataOut", "G_DataAll");
    select_in_ = base("SelectIn", "G_Select");
    tab_over_[kWiiTab] = base("SelectWiiFoucusIn", "G_SelectWii");
    tab_off_[kWiiTab] = base("SelectWiiFoucusOut", "G_SelectWii");
    // The tabs change over with the flash named after the one being left: its overlay takes the
    // look of the other state over, and stays.
    tab_flash_[kWiiTab] = base("SelectSdFlash", "G_Select");
    tab_over_[kSdTab] = base("SelectSdIn", "G_SelectSd");
    tab_off_[kSdTab] = base("SelectSdOut", "G_SelectSd");
    tab_flash_[kSdTab] = base("SelectWiiFlash", "G_Select");
    text_in_ = base("ErrorTxtIn", "G_ErrorTxt");
    text_out_ = base("ErrorTxtOut", "G_ErrorTxt");
    move_[0] = base("ArwL1", "G_Arw");                // [0] towards the page before, [1] the one after
    move_[1] = base("AwrR1", "G_Arw");
    loop_ = base("Loop", "G_ArwRoop");
    const char* const side[] = {"L", "R"};
    for (int i = 0; i < 2; i++) {
        const std::string a = std::string("G_Arw") + side[i];
        appear_[i] = base_.anim("it_ObjCubeEdit_a_Appear", a + "_End");
        lost_[i] = base_.anim("it_ObjCubeEdit_a_Lost", a + "_End");
        over_[i] = base_.anim("it_ObjCubeEdit_a_FocusOn", a + "_Focus");
        off_[i] = base_.anim("it_ObjCubeEdit_a_FocusOff", a + "_Focus");
        press_[i] = base_.anim("it_ObjCubeEdit_a_Select", a + "_Ac");
    }
    auto win = [this](const char* name, const char* group) { return win_.anim(std::string("081210_sys4_mn_DataDetail_a_") + name, group); };
    win_in_ = win("SeenIn", "G_Mask");
    win_out_ = win("SeenOut", "G_Mask");
    const char* const button[] = {"Move", "Copy", "Del"};
    for (int i = 0; i < 3; i++) {
        btn_over_[i] = win((std::string(button[i]) + "FoucusIn").c_str(), (std::string("G_") + button[i]).c_str());
        btn_off_[i] = win((std::string(button[i]) + "FoucusOut").c_str(), (std::string("G_") + button[i]).c_str());
        btn_flash_[i] = win((std::string(button[i]) + "Flash").c_str(), (std::string("G_") + button[i] + "Flash").c_str());
    }

    base_.set_text("T_SelectWii_00", s.files.text(kMsgWii));
    base_.set_text("T_SelectWii_01", s.files.text(kMsgWii));
    base_.set_text("T_SelectSd_00", s.files.text(kMsgSdCard));
    base_.set_text("T_SelectSd_01", s.files.text(kMsgSdCard));
    win_.set_text("T_Move_00", s.files.text(kMsgMove));
    win_.set_text("T_Copy_00", s.files.text(kMsgCopy));
    win_.set_text("T_Del_00", s.files.text(kMsgErase));
    for (const char* n : {"Mask_00", "N_Window", "N_Wait", "T_Block_01", "Banner_01", "BaseMove_off", "BaseMove_off_00", "T_Move_off", "T_Move_off_00"})
        if (Pane* q = win_.pane(n)) q->show(false);

    Arc a = s.files.layout("wiiMem");
    for (Box& b : boxes_) {
        b.lyt.reset(new Layout(a, "it_ObjDataEdit_b", s.files.fonts));
        b.in = b.lyt->anim("it_ObjCubeEdit_b_SaveDataIn", "G_Data");
        b.out = b.lyt->anim("it_ObjCubeEdit_b_SaveDataOut", "G_Data");
        b.on = b.lyt->anim("it_ObjCubeEdit_b_SaveDataFoucusIn", "G_Data");
        b.off = b.lyt->anim("it_ObjCubeEdit_b_SaveDataFoucusOut", "G_Data");
    }
    try {
        const Bytes tpl = s.files.file("corrupt_texture.tpl");
        broken_banner_ = tpl_texture(tpl, 0);
        broken_icon_ = tpl_texture(tpl, 1);
    } catch (const Error&) {}
}

void SaveScreen::open() {
    state_ = kComing;
    tab_ = kWiiTab;
    page_ = 0;
    t_ = 0;
    open_ = -1;
    blink_ = closing_ = message_ = false;
    saves_.clear();
    balloons_.clear();
    for (Box& b : boxes_) {
        b.fade = b.point = Play();
        b.over = false;
        b.save = -1;
        b.lyt->at("N_Data_00").show(false);
    }
    for (int i = 0; i < 2; i++) tab_over_on_[i] = arrow_shown_[i] = arrow_on_[i] = false;
    select_p_ = text_p_ = move_p_ = loop_p_ = Play();
    for (Play* p : {&tab_p_[0], &tab_p_[1], &arrow_p_[0], &arrow_p_[1], &point_p_[0], &point_p_[1], &press_p_[0], &press_p_[1], &win_p_}) *p = Play();
    for (const char* n : {"N_ArwL", "N_ArwR", "N_Capa_00", "N_Error"}) base_.at(n).show(false);
    base_.set_text("T_Error_00", "");
    // The tab of the console's own memory is the one that is up.
    if (const Anim* a = base_.anim("it_ObjCubeEdit_a_WiiSwitch", "G_Switch")) a->apply((float)(a->frames - 1));
    if (select_in_) select_in_->apply(0);
    data_p_.once(data_in_);
    data_p_.apply();
    read();
}

void SaveScreen::read() {
    std::shared_ptr<Job> job = std::make_shared<Job>();
    job_ = job;
    Shared* s = &s_;
    const bool card = tab_ == kSdTab;
    s_.background([s, job, card] {
        try {
            if (!card) {
                for (u64 id : list_saves(s->nand)) job->saves.push_back(load_save(s->nand, id));
                job->free = free_blocks(s->nand);
            }
        } catch (const Error&) {}
        job->done = true;
    });
}

void SaveScreen::run(Play& p, const Anim* a, bool backwards) {
    if (backwards) p.back(a); else p.once(a);
    p.next();
    p.apply();
}

int SaveScreen::pages_after() const { return saves_.empty() ? 0 : ((int)saves_.size() - 1) / kPerPage - page_; }

void SaveScreen::place_boxes() {
    for (int i = 0; i < kPerPage; i++) {
        const Mtx m = base_.world(fmt("N_Data_b_%02d", i), s_.proj);
        boxes_[i].x = m.m[0][3];
        boxes_[i].y = m.m[1][3];
        Pane& own = boxes_[i].lyt->at("N_Data_00");
        own.srt[Pane::X] = boxes_[i].x;
        own.srt[Pane::Y] = boxes_[i].y;
    }
}

void SaveScreen::fill_page() {
    for (int i = 0; i < kPerPage; i++) {
        Box& b = boxes_[i];
        const int n = page_ * kPerPage + i;
        b.save = n < (int)saves_.size() ? n : -1;
        b.icons.clear();
        if (b.save < 0) continue;
        const Save& s = saves_[b.save];
        for (size_t at = 0; at + 0x1200 <= s.icons.size(); at += 0x1200) b.icons.push_back(gfx::tex_native(5, 48, 48, View(s.icons.data() + at, 0x1200)));
        b.clock.start(s.speed, s.flags);
    }
}

void SaveScreen::boxes_in() {
    place_boxes();
    fill_page();
    for (Box& b : boxes_) {
        b.lyt->at("N_Data_00").show(true);
        b.point = Play();
        b.over = false;
        run(b.fade, b.in);
    }
}

void SaveScreen::boxes_out() {
    balloons_.drop();
    for (Box& b : boxes_) {
        b.save = -1;
        run(b.fade, b.out);
    }
}

bool SaveScreen::boxes_idle() const {
    for (const Box& b : boxes_) if (!finished(b.fade)) return false;
    return true;
}

void SaveScreen::arrows() {
    for (int i = 0; i < 2; i++) {
        const bool can = state_ == kNormal && (i ? pages_after() > 0 : page_ > 0);
        if (can == arrow_shown_[i]) continue;
        arrow_shown_[i] = can;
        if (can) {
            base_.at(i ? "N_ArwR" : "N_ArwL").show(true);
            run(point_p_[i], off_[i]);
            point_p_[i].at = point_p_[i].to;
            point_p_[i].apply();
            run(arrow_p_[i], appear_[i]);
            if (!loop_p_.on && loop_) { loop_p_.start(loop_); loop_p_.loop = true; loop_p_.to = (float)loop_->frames; }
        } else {
            run(arrow_p_[i], lost_[i]);
        }
    }
}

void SaveScreen::scroll(int dir, bool pressed) {
    balloons_.drop();
    for (Box& b : boxes_) b.over = false;
    s_.play("WSD_SELECT");
    run(move_p_, move_[dir > 0]);
    if (pressed) run(press_p_[dir > 0], press_[dir > 0]);
    page_ += dir;
    state_ = kScrolling;
    for (Box& b : boxes_) b.save = -1;                // the page comes in bare, and is filled where it stops
}

void SaveScreen::open_window(int i) {
    const Save& s = saves_[boxes_[i].save];
    open_ = i;
    balloons_.clear();
    s_.play("WIPL_SE_DECIDE");
    win_.at("Mask_00").show(true);
    win_.at("N_Window").show(true);
    win_.at("Banner_00").show(true);
    win_.at("BlockLine").show(true);
    if (Pane* q = win_.pane("BaseMove_off")) q->show(s.no_move);
    if (Pane* q = win_.pane("BaseMove_off_00")) q->show(s.no_copy);
    win_.set_text("T_Title_00", s.broken ? "???" : s.title);
    win_.set_text("T_Title_01", s.broken ? "" : s.sub);
    win_.set_text("T_Block_00", std::to_string(s.blocks));
    banner_ = s.broken ? broken_banner_ : gfx::tex_native(5, 192, 64, View(s.banner));
    if (banner_) win_.set_texture("Banner_00", 0, banner_);
    for (int k = 0; k < 3; k++) {
        btn_on_[k] = false;
        btn_p_[k] = btn_flash_p_[k] = Play();
        if (btn_off_[k]) btn_off_[k]->apply((float)(btn_off_[k]->frames - 1));
        if (btn_flash_[k]) btn_flash_[k]->apply(0);
    }
    from_x_ = boxes_[i].x;
    from_y_ = boxes_[i].y;
    t_ = 0;
    closing_ = false;
    run(win_p_, win_in_);
    Pane& w = win_.at("N_Window");
    w.srt[Pane::X] = from_x_;
    w.srt[Pane::Y] = from_y_;
    blink_ = true;
    state_ = kOpening;
}

void SaveScreen::close_window() {
    run(win_p_, win_out_);
    blink_ = true;
    state_ = kClosing;
}

void SaveScreen::step_window(bool input) {
    static const char* const kBound[] = {"B_Move_00", "B_Copy_00", "B_Del_00"};
    for (int k = 0; k < 3; k++) {
        auto under = [&](const Pointer& p) { return win_.hit(kBound[k], p.x, p.y, s_.proj); };
        const bool on = input && s_.any(under);
        if (on != btn_on_[k]) {
            btn_on_[k] = on;
            run(btn_p_[k], on ? btn_over_[k] : btn_off_[k]);
            if (on) s_.hover("WIPL_SE_BT_TARGETTING", under);
        }
        if (input && s_.pressed(kA, under)) {
            s_.play("WIPL_SE_DECIDE");
            run(btn_flash_p_[k], btn_flash_[k]);
        }
    }
}

bool SaveScreen::step(bool input, bool back, bool flashing) {
    t_++;
    for (Play* p : {&data_p_, &select_p_, &tab_p_[0], &tab_p_[1], &text_p_, &move_p_, &loop_p_, &arrow_p_[0], &arrow_p_[1],
                    &point_p_[0], &point_p_[1], &press_p_[0], &press_p_[1], &win_p_, &btn_p_[0], &btn_p_[1], &btn_p_[2],
                    &btn_flash_p_[0], &btn_flash_p_[1], &btn_flash_p_[2]})
        if (p->on) { p->next(); p->apply(); }
    for (Box& b : boxes_) {
        for (Play* p : {&b.fade, &b.point})
            if (p->on) { p->next(); p->apply(); }
        if (b.save >= 0) b.clock.step();
    }
    balloons_.step();

    switch (state_) {
    case kComing:
        if (finished(data_p_)) { run(select_p_, select_in_); state_ = kIn; }
        break;
    case kIn:
        if (finished(select_p_) && job_->done) {
            saves_ = std::move(job_->saves);
            boxes_in();
            state_ = kBoxesIn;
        }
        break;
    case kBoxesIn:
        if (boxes_idle()) state_ = kNormal;
        break;
    case kMessageGoing:                               // the words go, then the tabs change over
        if (finished(text_p_)) { run(select_p_, tab_flash_[tab_]); state_ = kTab; }
        break;
    case kTab: {                                      // the old page going, the tab changing over
        // The new page comes as soon as the old has gone; only the words wait for the tabs.
        const bool message = tab_ == kSdTab && !s_.card;
        if (!job_->done || !boxes_idle() || (message && !finished(select_p_))) break;
        saves_ = std::move(job_->saves);
        if (message) {
            base_.set_text("T_Error_00", s_.files.text(kMsgNoCard));
            base_.at("N_Error").show(true);
            run(text_p_, text_in_);
            message_ = true;
            state_ = kMessage;
        } else {
            boxes_in();
            state_ = kBoxesIn;
        }
        break;
    }
    case kScrolling:
        place_boxes();
        if (finished(move_p_)) {
            if (move_[0]) move_[0]->apply(0);
            base_.at("N_DataAll_00").srt[Pane::X] = 0;
            place_boxes();
            fill_page();
            state_ = kNormal;
        }
        break;
    case kOpening:
    case kClosing:
        break;
    case kWindow:
        if (back) closing_ = true;
        if (closing_) { if (!flashing) close_window(); }
        else step_window(input);
        break;
    case kNormal:
    case kMessage:
    case kLeaving:
        break;
    }

    if (state_ == kMessage && tab_ == kSdTab && s_.card && finished(text_p_)) {
        run(text_p_, text_out_);
        message_ = false;
        read();
        state_ = kTab;
    }

    if (state_ == kOpening) {
        Pane& w = win_.at("N_Window");
        const float f = clamp01((float)(t_ - 1) / kZoom);
        w.srt[Pane::X] = from_x_ * (1 - f);
        w.srt[Pane::Y] = from_y_ * (1 - f);
        if (finished(win_p_) && t_ > kZoom) state_ = kWindow;
    } else if (state_ == kClosing && finished(win_p_)) {
        win_.at("Mask_00").show(false);
        win_.at("N_Window").show(false);
        open_ = -1;
        state_ = kNormal;
    }

    if ((state_ == kNormal || state_ == kMessage) && back) {
        for (int i = 0; i < 2; i++) if (arrow_shown_[i]) { arrow_shown_[i] = false; run(arrow_p_[i], lost_[i]); }
        run(data_p_, data_out_);
        if (message_) run(text_p_, text_out_); else boxes_out();
        message_ = false;
        state_ = kLeaving;
    } else if (state_ == kNormal || state_ == kMessage) {
        // The two tabs: the one that is up takes no notice.
        for (int k = 0; k < 2; k++) {
            if (k == tab_) continue;
            auto under = [&](const Pointer& p) { return base_.hit(k ? "B_SelectSd_00" : "B_SelectWii_00", p.x, p.y, s_.proj); };
            const bool on = input && s_.any(under);
            if (on != tab_over_on_[k]) {
                tab_over_on_[k] = on;
                if (on) { run(tab_p_[k], tab_over_[k]); s_.hover("WIPL_SE_BT_TARGETTING", under); }
                else run(tab_p_[k], tab_off_[k], true);
            }
            if (input && s_.pressed(kA, under)) {
                s_.play("WIPL_SE_BT_PUSH");
                tab_ = k;
                page_ = 0;
                tab_over_on_[k] = false;
                tab_p_[k] = Play();
                base_.at("N_Capa_00").show(false);
                if (message_) {
                    run(text_p_, text_out_);
                    state_ = kMessageGoing;
                } else {
                    run(select_p_, tab_flash_[k]);
                    boxes_out();
                    state_ = kTab;
                }
                message_ = false;
                read();
                break;
            }
        }
    }

    if (state_ == kNormal) {
        for (int i = 0; i < kPerPage; i++) {
            Box& b = boxes_[i];
            auto under = [&](const Pointer& p) { return b.lyt->hit("B_Data_00", p.x, p.y, s_.proj); };
            const bool on = input && s_.any(under);
            if (on != b.over) {
                b.over = on;
                run(b.point, on ? b.on : b.off);
                if (on) s_.hover("WIPL_SE_BT_TARGETTING", under);
            }
        }
        int pointed = -1;
        for (int i = 0; i < kPerPage; i++) if (boxes_[i].over && boxes_[i].save >= 0) pointed = i;
        if (pointed >= 0) {
            const Box& b = boxes_[pointed];
            const Save& s = saves_[b.save];
            Balloons::Place at;
            at.x = b.x;
            at.y = b.y - 55;
            at.left = -kEdge;
            at.right = kEdge;
            balloons_.point(s.broken ? "???" : s.title, at);
        } else {
            balloons_.point("", Balloons::Place());
        }
        for (int i = 0; i < 2; i++) {
            auto under = [&](const Pointer& p) { return arrow_shown_[i] && base_.hit(i ? "B_ArwR" : "B_ArwL", p.x, p.y, s_.proj); };
            const bool on = input && s_.any(under);
            if (on != arrow_on_[i]) {
                arrow_on_[i] = on;
                if (arrow_shown_[i]) run(point_p_[i], on ? over_[i] : off_[i]);
                if (on) s_.hover("WIPL_SE_BT_TARGETTING", under);
            }
        }
        if (input) {
            const bool left = page_ > 0, right = pages_after() > 0;
            if (left && (s_.pressed(kA, [&](const Pointer& p) { return base_.hit("B_ArwL", p.x, p.y, s_.proj); }))) scroll(-1, true);
            else if (right && (s_.pressed(kA, [&](const Pointer& p) { return base_.hit("B_ArwR", p.x, p.y, s_.proj); }))) scroll(1, true);
            else if (left && (s_.down() & kPrev)) scroll(-1, false);
            else if (right && (s_.down() & kNext)) scroll(1, false);
            else if (pointed >= 0 && s_.pressed(kA, [&](const Pointer& p) { return boxes_[pointed].lyt->hit("B_Data_00", p.x, p.y, s_.proj); }))
                open_window(pointed);
        }
    }
    arrows();
    // "Blocks Open" shows with the memory's own page.
    const bool count = tab_ == kWiiTab && job_->free >= 0 && (state_ == kNormal || state_ == kOpening || state_ == kWindow || state_ == kClosing || state_ == kScrolling);
    if (count) {
        std::string label = s_.files.text(kMsgBlocksOpen);
        while (!label.empty() && label.back() == ' ') label.pop_back();
        base_.set_text("T_Capa_00", label + " " + std::to_string(job_->free) + s_.files.text(kMsgBlank));
        base_.at("N_Capa_00").show(true);
        base_.at("T_Capa_00").show(true);
    }
    if (state_ == kLeaving && finished(data_p_) && boxes_idle()) return true;
    return false;
}

void SaveScreen::draw() {
    base_.draw(s_.proj);
    for (Box& b : boxes_) {
        Pane& icon = b.lyt->at("DataBanner_00");
        const bool has = b.save >= 0 && state_ != kLeaving && state_ != kTab;
        const Tex t = !has ? nullptr : saves_[b.save].broken || b.icons.empty() ? broken_icon_ : b.icons[std::min<size_t>(b.clock.frame(), b.icons.size() - 1)];
        icon.show(t != nullptr);
        if (t) b.lyt->set_texture("DataBanner_00", 0, t);
        b.lyt->draw(s_.proj);
    }
    balloons_.draw();
    for (const char* n : {"N_ArwL", "N_ArwR"}) base_.draw_only(n, s_.proj);
    win_.draw(s_.proj);
}

}  // namespace mnw
