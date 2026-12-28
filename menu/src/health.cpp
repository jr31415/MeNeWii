#include "health.h"

namespace mnw {

HealthScreen::HealthScreen(Shared& s) : s_(s), lyt_(s.files.layout("health"), "it_Has_a", s.files.fonts) {
    in_ = lyt_.anim("it_Has_a_SeenIn", "G_All");
    push_ = lyt_.anim("it_Has_a_Push", "G_Push");
    out_ = lyt_.anim("it_Has_a_SeenOut");
    // One picture for every region and language; a region shows only the languages sold there.
    static const char* const kUs[] = {"US_ENG", "US_ENG", "US_ENG", "US_FRA", "US_SPA"};
    static const char* const kEu[] = {"EU_ENG", "EU_ENG", "EU_GER", "EU_FRA", "EU_SPA", "EU_ITA", "EU_NED"};
    int l = s.set.language, r = s.set.region;
    std::string mine = r == 0 ? "JPN" : r == 4 ? "KOR" : r == 5 ? "CHN" : r == 1 ? kUs[l >= 0 && l < 5 ? l : 1] : kEu[l >= 0 && l < 7 ? l : 1];
    for (const char* g : {"N_Has", "N_Push"}) for (int k : lyt_.at(g).kids) lyt_.panes[k].show(ends_with(lyt_.panes[k].name, ("_" + mine).c_str()));
    play_.once(in_);
}

bool HealthScreen::step() {
    play_.next();
    if (state_ == kIn && play_.done()) { state_ = kRead; wait_ = 0; }
    if (state_ == kRead && ++wait_ == 60) { state_ = kAsk; play_.start(push_); }
    else if (state_ == kAsk && (s_.down() & kA)) { state_ = kOut; s_.play("WIPL_SE_BT_PUSH"); play_.once(out_); }
    return state_ == kOut && play_.done();
}

}  // namespace mnw
