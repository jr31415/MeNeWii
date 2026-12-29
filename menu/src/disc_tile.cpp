#include "disc_tile.h"

#include <algorithm>
#include <cmath>

namespace mnw {

namespace {
constexpr int kFade = 28;                             // frames over which a disc's picture comes or goes
constexpr int kSlideIn = 0, kSlideOut = 0;            // frames from there until the disc beside the tile moves
}  // namespace

DiscTile::DiscTile(Shared& s)
    : turning_(std::make_shared<Picture>(s.files.layout("diskThum"), "my_DiskCh_b", s.set.language, s.files.fonts)),
      gc_(s.files.layout("diskThum"), "my_GCIcon_a", s.files.fonts), side_(s.files.layout("diskThum"), "my_DiskCh_In", s.files.fonts) {
    restart();
    gc_loop_ = gc_.anim("my_GCIcon_a");
    in_ = side_.anim("my_DiskCh_In_DiskIn");
    out_ = side_.anim("my_DiskCh_In_DiskOut");
    gc_.at("N_DiscUpdateIcon").show(false);
    if (s.proj.wide) side_.set_texture("DiskIn", 0, "IplTopMask16x9.tpl");
}

void DiscTile::restart() {
    turning_->seek(5);                                // it has been turning since the screen was set up
    gc_t_ = 3;                                        // and the GameCube's background has been moving
    if (game_) game_->seek(0);
    t_ = 1000;
}

void DiscTile::show(std::shared_ptr<Picture> game) {
    game_ = std::move(game);
    gamecube_ = false;
    present_ = true;
    t_ = 0;
}

void DiscTile::show_gamecube() {
    game_.reset();
    gamecube_ = present_ = true;
    t_ = 0;
}

void DiscTile::clear() {
    if (!present_) return;
    present_ = false;
    t_ = 0;
}

void DiscTile::step() {
    if (t_ < 1000) t_++;
    turning_->advance();
    if (game_ && (!present_ || t_ > kFade)) game_->advance();    // its picture moves once it is all there
    gc_t_++;
}

// The disc's picture lies under the empty tile, which fades from it: the empty tile's opacity, of 255.
int DiscTile::cover() const {
    if (!game_ && !gamecube_) return 255;
    const float u = clamp01((float)t_ / kFade), s = u * u * (3 - 2 * u);
    return (int)(255 * (present_ ? 1 - s : s));
}

void DiscTile::draw(const Projection& p, const Mtx& m, float alpha) {
    const int c = cover();
    if (c < 255) {
        if (gamecube_) {
            if (gc_loop_) gc_loop_->apply(std::fmod(gc_t_, (float)gc_loop_->frames));
            gc_.draw(p, m, alpha);
        } else if (game_) game_->draw(p, m, alpha);
    }
    if (c > 0) turning_->draw(p, m, alpha * c / 255);
}

void DiscTile::draw_beside(const Projection& p, const Mtx& m, float alpha) {
    if (!game_ && !gamecube_) return;                 // there has been no disc
    const Anim* a = present_ ? in_ : out_;
    const int t = t_ - (present_ ? kSlideIn : kSlideOut);
    if (!a || (present_ && t < 0) || (!present_ && t >= a->frames)) return;
    a->apply((float)std::min(std::max(t, 0), a->frames - 1));
    side_.draw(p, m, alpha);
}

}  // namespace mnw
