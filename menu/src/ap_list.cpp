#include "ap_list.h"
#include "files.h"
#include <cmath>

namespace mnw {

bool ApList::load() {
    if (lyt_) return true;
    try {
        std::unique_ptr<Layout> l(new Layout(s_.files.layout("setting"), "my_AP_a", s_.files.fonts));
        const std::string n = "my_AP_a_";
        in_ = l->anim(n + "ListAppear", "G_ListInOut");
        out_ = l->anim(n + "ListLost", "G_ListInOut");
        roll_[0] = l->anim(n + "ScrollUp", "G_ListUpDown");
        roll_[1] = l->anim(n + "ScrollDown", "G_ListUpDown");
        for (int r = 0; r < kRows; r++) {
            const std::string group = "G_AP" + std::to_string(r + 2);
            over_[r] = l->anim(n + "BtnFocusOn", group);
            off_[r] = l->anim(n + "BtnFocusOff", group);
        }
        for (int a = 0; a < 2; a++) {
            const std::string group = a ? "G_ArwB" : "G_ArwA";
            come_[a] = l->anim(n + "ArwAppear", group);
            go_[a] = l->anim(n + "ArwLost", group);
            arrow_over_[a] = l->anim(n + "ArwFocusOn", group);
            arrow_off_[a] = l->anim(n + "ArwFocusOff", group);
            arrow_press_[a] = l->anim(n + "ArwSelect", group);
        }
        if (!in_ || !out_ || !roll_[0] || !roll_[1]) return false;
        for (int k = 0; k < kPanes; k++)              // the names, where the console has them
            if (Pane* q = l->pane("T_Name" + std::to_string(k))) q->srt[Pane::Y] -= 1;
        lyt_ = std::move(l);
    } catch (const Error&) { return false; }
    return true;
}

void ApList::open(std::vector<Network> found) {
    if (!load()) return;
    found_ = std::move(found);
    top_ = rolling_ = 0;
    for (int r = 0; r < kRows; r++) { row_[r] = Play(); row_[r].start(off_[r], 1, 1); on_[r] = false; }
    for (int a = 0; a < 2; a++) { arrow_[a] = Play(); arrow_[a].start(go_[a], 20, 20); arrow_on_[a] = there_[a] = false; }
    roll_play_.start(roll_[1], 0, 0);                 // at rest
    window_.once(in_);
    phase_ = kUp;
    fill();
    arrows();
}

void ApList::close() {
    if (phase_ != kUp) return;
    window_.once(out_);
    phase_ = kGoing;
}

void ApList::fill() {
    for (int k = 0; k < kPanes; k++) {
        const std::string i = std::to_string(k);
        const int which = top_ + k - 2;               // the third pane is the first row
        const bool there = which >= 0 && which < (int)found_.size();
        if (Pane* q = lyt_->pane("N_AP" + i)) q->show(there);
        if (!there) continue;
        const Network& w = found_[which];
        lyt_->set_text("T_Name" + i, w.ssid);
        lyt_->set_texture("Lock" + i, 0, w.security ? "my_LockOn.tpl" : "my_LockOff.tpl");
        lyt_->set_texture("Denpa" + i, 0, "my_Denpa_a" + std::to_string(w.level) + ".tpl");
    }
}

void ApList::arrows() {
    const bool want[2] = {top_ > 0, top_ + kRows < (int)found_.size()};
    for (int a = 0; a < 2; a++) {
        if (want[a] == there_[a]) continue;
        there_[a] = want[a];
        arrow_on_[a] = false;
        arrow_[a].once(want[a] ? come_[a] : go_[a]);
    }
}

int ApList::step(bool input) {
    if (phase_ == kAway) return -1;
    window_.next();
    roll_play_.next();
    for (Play& p : row_) p.next();
    for (Play& p : arrow_) p.next();
    if (phase_ == kGoing) {
        if (window_.done()) phase_ = kAway;
        return -1;
    }
    if (rolling_) {
        if (!roll_play_.done()) return -1;
        top_ += rolling_;
        rolling_ = 0;
        roll_play_.start(roll_[1], 0, 0);             // back to rest, with the rows filled from the new top
        fill();
        arrows();
    }
    if (!input) return -1;
    for (int r = 0; r < kRows; r++) {
        const std::string bound = "B_AP" + std::to_string(r + 2);
        const bool there = top_ + r < (int)found_.size();
        const bool on = there && s_.any([&](const Pointer& p) { return lyt_->hit(bound, p.x, p.y, s_.proj); });
        if (on != on_[r]) {
            on_[r] = on;
            row_[r].once(on ? over_[r] : off_[r]);
            if (on) s_.play("WIPL_SE_BT_TARGETTING");
        }
        if (there && s_.pressed(kA, [&](const Pointer& p) { return lyt_->hit(bound, p.x, p.y, s_.proj); })) {
            s_.play("WIPL_SE_DECIDE");
            const int picked = top_ + r;
            close();
            return picked;
        }
    }
    for (int a = 0; a < 2; a++) {
        if (!there_[a]) continue;
        const std::string bound = a ? "B_ArwB" : "B_ArwA";
        const bool on = s_.any([&](const Pointer& p) { return lyt_->hit(bound, p.x, p.y, s_.proj); });
        if (on != arrow_on_[a]) {
            arrow_on_[a] = on;
            arrow_[a].once(on ? arrow_over_[a] : arrow_off_[a]);
            if (on) s_.play("WIPL_SE_BT_TARGETTING");
        }
        if (!s_.pressed(kA, [&](const Pointer& p) { return lyt_->hit(bound, p.x, p.y, s_.proj); })) continue;
        arrow_[a].once(arrow_press_[a]);
        s_.play("WIPL_SE_DECIDE");
        rolling_ = a ? 1 : -1;
        roll_play_.once(roll_[a]);
        for (int r = 0; r < kRows; r++)               // what was under the pointer moves away
            if (on_[r]) { on_[r] = false; row_[r].once(off_[r]); }
        break;
    }
    return -1;
}

void ApList::draw() {
    if (phase_ == kAway) return;
    window_.apply();
    roll_play_.apply();
    // At rest the rows' highlights go over it: it holds them off too.
    if (!rolling_) for (const Play& p : row_) p.apply();
    for (const Play& p : arrow_) p.apply();
    // Only the part of the screen the layout gives the list shows.
    const Pane& mask = lyt_->at("N_MaskSize");
    const Mtx m = lyt_->world("N_MaskSize", s_.proj);
    const float cx = s_.proj.cx + m.m[0][3] * s_.proj.kx, cy = s_.proj.cy - m.m[1][3] * s_.proj.ky;
    const float hw = mask.srt[Pane::W] / 2 * m.m[0][0] * s_.proj.kx, hh = mask.srt[Pane::H] / 2 * m.m[1][1] * s_.proj.ky;
    const int x0 = std::max(0, (int)std::floor(cx - hw)), x1 = std::min((int)gfx::kW, (int)std::ceil(cx + hw));
    const int y0 = std::max(0, (int)std::floor(cy - hh)), y1 = std::min((int)gfx::kH, (int)std::ceil(cy + hh));
    gfx::scissor(x0, y0, x1 - x0, y1 - y0);
    lyt_->draw(s_.proj);
    gfx::scissor_off();
}

}  // namespace mnw
