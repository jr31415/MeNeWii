#include "disc_screen.h"

#include <algorithm>

namespace mnw {

namespace {
// The console moves these screens on two frames at a time, twice as fast as it does a channel's
// banner. For a disc it cannot read, one animation follows another: here the frame each begins in.
// The discs loop between spinning up and slowing down only while the drive is still reading. The first
// frame shown of the slowing down is its third, and it stays for two frames.
constexpr int kSpinUp = 142, kLost = kSpinUp + 52, kUnknown = kLost + 170, kLoop = kUnknown + 131;
}  // namespace

DiscScreen::DiscScreen(Shared& s)
    : lyt_(s.files.layout("diskBann"), "my_DiskCh_a", s.files.fonts), gc_(s.files.layout("gcBann"), "my_GCtop_a", s.files.fonts) {
    const std::string n = "my_DiskCh_a_";
    start_ = lyt_.anim(n + "Start");
    spin_up_ = lyt_.anim(n + "DiskStart");
    spin_ = lyt_.anim(n + "DiskLoop");
    lost_ = lyt_.anim(n + "DiskLost");
    unknown_ = lyt_.anim(n + "Unknown");
    unknown_loop_ = lyt_.anim(n + "UnknownLoop");
    turns_[kEmptied] = lyt_.anim(n + "DiskEject");
    turns_[kFromUnknown] = lyt_.anim(n + "UnknwnEject");
    turns_[kSpinning] = spin_up_;
    turns_[kInserted] = lyt_.anim(n + "DiskIn");
    gc_loop_ = gc_.anim("my_GCTop_a_BackLoop");
    lyt_.set_text("T_Bar", s.files.text(0));
    lyt_.set_text("T_Comment0", s.files.text(4));
    lyt_.set_text("T_Comment1", s.files.text(6));
}

const char* DiscScreen::tune(DiscInfo::State state) {
    return state == DiscInfo::kGameCube ? "WIPL_ME_GC_BANNER" : state == DiscInfo::kUnreadable ? "WIPL_ME_INVALID_DISC_BANNER" : "WIPL_ME_NO_DISC_BANNER";
}

int DiscScreen::tune_age(DiscInfo::State state) { return state == DiscInfo::kUnreadable ? kUnknown / 2 - 1 : 0; }

int DiscScreen::lost_age() { return kLost / 2 - 1; }

// The empty screen comes back over a game's banner at the pace of a channel; the others at the disc screen's.
int DiscScreen::turn_length(Turn how) { return how == kEmptied ? 22 : how == kFromUnknown ? 101 : how == kSpinning ? 1 << 30 : 71; }

bool DiscScreen::turn_round(int frame) { return 2 * frame >= 50 && (2 * frame - 50) % 15 == 0; }

void DiscScreen::draw_turn(const Projection& p, Turn how, int frame) {
    const Anim* a = turns_[how];
    int at = std::max(how == kEmptied ? frame : 2 * frame, 0);
    if (how == kSpinning && spin_ && at >= 50) { a = spin_; at = (at - 50) % spin_->frames; }
    if (!a) return;
    a->apply((float)std::min(at, a->frames - 1));
    lyt_.at("T_Comment0").show(true);
    lyt_.draw(p, Mtx(), 1);
}

void DiscScreen::draw(const Projection& p, DiscInfo::State state, int age, bool watched) {
    if (state == DiscInfo::kGameCube) {
        if (gc_loop_) gc_loop_->apply((float)(std::max(age, 0) % gc_loop_->frames));
        gc_.draw(p, Mtx(), 1);
        return;
    }
    const bool bad = state == DiscInfo::kUnreadable;
    const int f = 2 * (age + 1);
    auto play = [](const Anim* a, int at) { if (a) a->apply((float)std::min(at, a->frames - 1)); };
    lyt_.at("T_Comment0").show(!bad || watched);
    if (!bad || f < kSpinUp) play(start_, f);
    else if (f < kLost) play(spin_up_, f - kSpinUp);
    else if (f < kUnknown) play(lost_, std::max(f - kLost, 2));
    else if (f < kLoop) play(unknown_, f - kUnknown);
    else if (unknown_loop_) play(unknown_loop_, (f - kLoop) % unknown_loop_->frames);
    lyt_.draw(p, Mtx(), 1);
}

}  // namespace mnw
