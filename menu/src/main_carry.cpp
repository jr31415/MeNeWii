// Moving a channel about the grid: held B, then A, picks it up; letting either go sets it down. It
// goes only into an empty place; anywhere else it returns to where it was. Resting on an arrow turns
// the pages. Timings and sounds as the Wii Menu has them, from its program and from recordings.
#include <cmath>

#include "main_screen.h"

namespace mnw {

namespace {
constexpr int kTurnAfter = 15;                        // frames on an arrow until the page turns
// Frames from letting go until the menu takes the pointers again.
constexpr int kSetFrames = 46, kBackFrames = 33;
constexpr int kFlashFades = 33;                       // ... until the white over a channel set down starts to go
constexpr int kGreyStays = 22;                        // ... until the grey goes from the others, after a return
}

void MainScreen::carry_load() {
    const Arc arc = s_.files.layout("chanSel");
    shade_.reset(new Layout(arc, "my_TVShade_a", s_.files.fonts));
    mask_.reset(new Layout(arc, "my_TVMask_a", s_.files.fonts));
    flash_.reset(new Layout(arc, "my_TVApear_a", s_.files.fonts));
    shade_in_ = shade_->anim("my_TVShade_a_Apear"); shade_out_ = shade_->anim("my_TVShade_a_Lost");
    mask_in_ = mask_->anim("my_TVMask_a_Apear"); mask_out_ = mask_->anim("my_TVMask_a_Lost");
    flash_in_ = flash_->anim("my_TVApear_a_Apear"); flash_out_ = flash_->anim("my_TVApear_a_Lost");
    // One pane of the file lies far off the screen. On a 16:9 screen the menu puts that one's picture
    // on the two it does use.
    if (s_.proj.wide) for (const char* n : {"4x3", "4x3_dummy"}) shade_->set_texture(n, 0, "IplTopTVShade16x9.tpl");
}

void MainScreen::carry_aim(int id, float pitch) const {        // a sound from where the channel is held
    if (Sounds* s = s_.sounds) s->aim(id, carry_.x / (320 / s_.proj.kx), pitch);
}

bool MainScreen::pick_up() {
    for (int i = 0; i < kPads; i++) {
        const Pointer& p = s_.ptr[i];
        if (!p.on || !(p.held & ~p.classic & kB) || !(p.down & ~p.classic & kA)) continue;
        for (int t : under(p)) {
            if (t >= kPerPage) continue;
            const int slot = page * kPerPage + t;
            if (slots_[slot].kind != Slot::kChannel) return true;     // the Disc Channel stays where it is
            carry_ = Carry();
            carry_.state = Carry::kHeld;
            carry_.pad = i;
            carry_.from = slot;
            for (int k = 0; k < kSlots; k++) carry_.dim[k] = k != slot && slots_[k].kind != Slot::kEmpty;
            carry_.x = (p.x - s_.proj.cx) / s_.proj.kx;
            carry_.y = (s_.proj.cy - p.y) / s_.proj.ky;
            balloons_.clear();
            mask_p_.once(mask_in_);
            shade_p_.once(shade_in_);
            // Nothing but the arrows and the places answers to a pointer while a channel is held.
            for (int k = 0; k < kTargets; k++) if (over_[k]) {
                if (k < kPerPage) { over_[k] = false; glow_p_[k] = Play(); } else focus(k, false);
            }
            glow(t, true);
            const int id = s_.play("WIPL_SE_CH_HOLD");
            carry_aim(id);
            if (Sounds* s = s_.sounds) { carry_.drag = s->play("WIPL_SE_CH_DRAG", 0); carry_aim(carry_.drag); }
            return true;
        }
    }
    return false;
}

// A place takes the channel, or lights up for it, if it is empty or the one it came from.
bool MainScreen::takes(int slot) const { return slot == carry_.from || slots_[slot].kind == Slot::kEmpty; }

void MainScreen::glow(int t, bool on) {
    over_[t] = on;
    if (on) glow_p_[t].once(glow_on_);                // step() lets it fade once it has lit up fully
}

void MainScreen::carry_step() {
    carry_.age++;
    for (Play* p : {&mask_p_, &shade_p_, &flash_p_}) p->next();
    if (carry_.state != Carry::kHeld) {
        const bool set = carry_.state == Carry::kSet;
        if (set && carry_.age == kFlashFades) flash_p_.once(flash_out_);
        if (!set && carry_.age == kGreyStays) mask_p_.once(mask_out_);
        if (carry_.age >= (set ? kSetFrames : kBackFrames)) carry_ = Carry();
        return;
    }

    const Pointer& p = s_.ptr[carry_.pad];
    if (p.on) {                                       // off the screen, it stays where it was last
        const float x = (p.x - s_.proj.cx) / s_.proj.kx, y = (s_.proj.cy - p.y) / s_.proj.ky;
        const float speed = std::hypot(x - carry_.x, y - carry_.y), half = 320 / s_.proj.kx;
        carry_.x = x; carry_.y = y;
        // The faster it goes, the louder its noise, and past a certain speed the higher.
        if (speed > 30) carry_.pitch = speed / 30;
        if (Sounds* s = s_.sounds; s && s_.fresh) s->volume(carry_.drag, std::min(1.0f, 2 * speed / half));
        carry_aim(carry_.drag, carry_.pitch);
    } else if (Sounds* s = s_.sounds) s->volume(carry_.drag, 0);

    // The places under the pointer; the arrows, which show themselves but make no sound here.
    bool now[kTargets] = {};
    int target = -1;
    if (p.on) {
        for (int i = 0; i < kPerPage; i++) if (!turning_ && takes(page * kPerPage + i) && grid_.hit(fmt("N_Ch_c%02d", i + 1), p.x, p.y, s_.proj)) {
            now[i] = true;
            if (target < 0) target = page * kPerPage + i;
        }
        for (int t : under(p)) if (t == kArwL || t == kArwR) now[t] = true;
    }
    for (int i = 0; i < kPerPage; i++) if (now[i] != over_[i]) {
        glow(i, now[i]);
        if (now[i]) { s_.play("WIPL_SE_CH_TARGETTING"); s_.shake(carry_.pad, true); }
    }
    for (int t = 0; t < kPerPage; t++) if (!now[t] && glow_p_[t].a == glow_on_ && glow_p_[t].done()) glow_p_[t].once(glow_off_);
    for (int t : {(int)kArwL, (int)kArwR}) {
        if (now[t] == over_[t]) continue;
        over_[t] = now[t];
        Btn& b = t == kArwL ? arw_l_ : arw_r_;
        if (now[t]) b.p.start(b.a, b.on0, b.on1); else b.p.start(b.a, b.off0, b.off1);
        carry_.arrow[t - kArwL] = now[t] ? 0 : -1;
    }

    if ((p.held & ~p.classic & (kA | kB)) != (kA | kB)) carry_.let_go = true;
    if (turning_) return;                             // let go during a turn, it comes down after it
    if (carry_.let_go) { set_down(target); return; }
    for (int side = 0; side < 2; side++) {
        const bool there = side ? right_shown_ : left_shown_;
        if (carry_.arrow[side] < 0 || !there || ++carry_.arrow[side] < kTurnAfter) continue;
        carry_.arrow[side] = 0;
        if (side) ac_r_.start(arw_ac_r_, 10700, 10726); else ac_l_.start(arw_ac_l_, 10700, 10726);
        for (int i = 0; i < kPerPage; i++) { over_[i] = false; glow_p_[i] = Play(); }
        turn(side ? 1 : -1);
        break;
    }
}

void MainScreen::set_down(int target) {
    if (Sounds* s = s_.sounds) s->stop(carry_.drag);
    const bool set = target >= 0;
    carry_.state = set ? Carry::kSet : Carry::kBack;
    carry_.age = 0;
    carry_.to = target;
    shade_p_.once(shade_out_);
    for (int i = 0; i < kPerPage; i++) { over_[i] = false; glow_p_[i] = Play(); }
    if (set) {
        mask_p_.once(mask_out_);
        flash_p_.once(flash_in_);
        if (target != carry_.from) move_channel(carry_.from, target);
    }
    carry_aim(s_.play(set ? "WIPL_SE_CH_SET" : "WIPL_SE_CH_NOT_MOVE"));
}

// The two places trade what they hold, and the menu's record of the places is written at once.
void MainScreen::move_channel(int from, int to) {
    std::swap(slots_[from], slots_[to]);
    std::swap(slots_[from].noise, slots_[to].noise);  // the picture of an empty place belongs to the place
    std::vector<u64> places(kSlots, kPlaceEmpty);
    for (int k = 0; k < kSlots; k++) {
        if (slots_[k].kind == Slot::kDisc) places[k] = kPlaceDisc;
        else if (slots_[k].kind == Slot::kChannel) places[k] = slots_[k].ch->id;
    }
    Bytes b;
    if (s_.nand.read(kMenuRecord, b) && record_places(b, places) && s_.save_file) s_.save_file(kMenuRecord, b);
}

void MainScreen::put_back() {
    if (carry_.state == Carry::kHeld) if (Sounds* s = s_.sounds) s->stop(carry_.drag);
    if (carry_.state != Carry::kIdle) for (int i = 0; i < kTargets; i++) { over_[i] = false; if (i < kPerPage) glow_p_[i] = Play(); }
    carry_ = Carry();
}

// What goes on a tile, within it: the grey over the others, the white over one just set down.
void MainScreen::carry_tile(int slot, const Mtx& m, float alpha) {
    if (carry_.state == Carry::kIdle) return;
    if (carry_.dim[slot] && slot != carry_.to) { mask_p_.apply(); mask_->draw(s_.proj, m, alpha); }
    if (carry_.state == Carry::kSet && slot == carry_.to) { flash_p_.apply(); flash_->draw(s_.proj, m, alpha); }
}

// The little tile that goes with the pointer.
void MainScreen::carry_draw() {
    // It appears a frame after its channel has left the place, and fades once let go.
    if (carry_.state == Carry::kIdle || (carry_.state == Carry::kHeld && !carry_.age) || (carry_.state != Carry::kHeld && carry_.age > shade_out_->frames)) return;
    shade_p_.apply();
    shade_->draw(s_.proj, Mtx::translate(carry_.x, carry_.y));
}

}  // namespace mnw
