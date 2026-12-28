#include "disc_screen.h"

#include <algorithm>

namespace mnw {

DiscScreen::DiscScreen(Shared& s) : lyt_(s.files.layout("diskBann"), "my_DiskCh_a", s.files.fonts), start_(lyt_.anim("my_DiskCh_a_Start")) {
    lyt_.set_text("T_Bar", s.files.text(0));
    lyt_.set_text("T_Comment0", s.files.text(4));
    lyt_.set_text("T_Comment1", s.files.text(6));
}

// The discs fade in, turn and come to rest, once. The console moves this screen on two frames at a
// time, twice as fast as it does a channel's banner.
void DiscScreen::draw(const Projection& p, int age) {
    if (start_) start_->apply((float)std::min(2 * (age + 1), start_->frames - 1));
    lyt_.draw(p, Mtx(), 1);
}

}  // namespace mnw
