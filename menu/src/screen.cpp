#include "screen.h"

#include <algorithm>

namespace mnw {

TileShape::TileShape(Shared& s) : s_(s) {
    const Arc a = s.files.layout("chanSel");
    outside_ = load_picture(*a, s.proj.wide ? "IplTopMask16x9.tpl" : "IplTopMask4x3.tpl");
    edge_ = load_picture(*a, s.proj.wide ? "IplTopMaskEdge16x9.tpl" : "IplTopMaskEgde4x3.tpl");     // so spelled in the file
}
void TileShape::clip(const Mtx& at) const {
    const Projection& p = s_.proj;
    const float w = 128 * at.m[0][0] * p.kx, h = 96 * at.m[1][1] * p.ky;
    if (outside_) gfx::clip_begin(*outside_, p.cx + at.m[0][3] * p.kx - w / 2, p.cy - at.m[1][3] * p.ky - h / 2, w, h);
}
void TileShape::rim(const Mtx& at, float alpha) const {
    if (!edge_) return;
    const Projection& p = s_.proj;
    const float w = 64 * at.m[0][0] * p.kx, h = 48 * at.m[1][1] * p.ky;
    const float cx = p.cx + at.m[0][3] * p.kx, cy = p.cy - at.m[1][3] * p.ky;
    for (int k = 0; k < 4; k++) {                     // a quarter of the tile, turned to each corner
        const bool right = k & 1, low = k & 2;
        const float uv[4] = {right ? 1.0f : 0.0f, low ? 1.0f : 0.0f, right ? 0.0f : 1.0f, low ? 0.0f : 1.0f};
        gfx::image(*edge_, right ? cx : cx - w, low ? cy : cy - h, w, h, rgba(170, 170, 170, (int)(255 * clamp01(alpha))), uv);
    }
}

Balloons::Balloons(Shared& s) : s_(s), lyt_(s.files.layout("chanSel"), "my_IplTopBalloon_a", s.files.fonts), inout_(lyt_.anim("my_IplTopBalloon_a_BalloonInOut")) {}

void Balloons::point(const std::string& text, const Place& at) {
    if (text == now_ && (text.empty() || (!items_.empty() && !items_.back().leaving && items_.back().at.x == at.x && items_.back().at.y == at.y))) return;
    drop();
    now_ = text;
    if (!text.empty()) items_.push_back({text, at, 0, Play(), false});
}
void Balloons::drop() {
    now_.clear();
    for (Item& i : items_) if (!i.leaving) {
        i.leaving = true;
        if (i.age < i.at.delay) i.play.stop();        // was never shown
        else i.play.start(inout_, i.play.at, 0);
    }
}
void Balloons::step() {
    for (size_t k = 0; k < items_.size();) {
        Item& i = items_[k];
        if (++i.age == i.at.delay && !i.leaving) i.play.start(inout_); else i.play.next();
        if (i.age == i.at.sound && !i.leaving) s_.play("WIPL_SE_BALLOON");
        if (i.leaving && i.play.done()) items_.erase(items_.begin() + k); else k++;
    }
}
void Balloons::draw(const Mtx& view) {
    for (Item& i : items_) {
        if (i.age < i.at.delay) continue;
        lyt_.set_text("T_Balloon", i.text);
        // On a 16:9 screen the tag is narrowed with the rest, but it keeps its smallest width on the screen. The
        // menu keeps tags on the screen in two ways: by their visible width at a tile, by their full width at a button.
        const float a = s_.proj.adjust();
        const float w = std::max(160.0f / a, lyt_.text_width("T_Balloon") + 40);
        const float half = i.at.tile ? w * a / 2 : w / 2, more = 60 * (i.at.tile ? 1 - a : 1 / a - 1);
        for (const char* n : {"W_Base", "W_Shade"}) lyt_.at(n).srt[Pane::W] = w;
        i.play.apply();
        lyt_.draw(s_.proj, view * Mtx::translate(std::min(std::max(i.at.x, i.at.left - more + half), i.at.right + more - half), i.at.y));
    }
}

Cursors::Cursors(Shared& s) : s_(s) {
    Arc a = s.files.layout("cursor");
    for (int i = 1; i <= 4; i++) {
        open_.emplace_back(new Layout(a, fmt("P%d_Def", i), s.files.fonts));
        shut_.emplace_back(new Layout(a, fmt("P%d_Cat", i), s.files.fonts));
    }
    try { arrow_.reset(new Layout(a, "my_BScroll_a", s.files.fonts)); } catch (const Error&) {}
}
void Cursors::draw() {
    for (int i = kPads - 1; i >= 0; i--) {
        const Pointer& p = s_.ptr[i];
        const Pull& q = pull[i];
        if (q.on && arrow_) {
            arrow_->at("BArwBase").show(!q.moving);
            arrow_->at("N_BArw").show(q.moving);
            // As long as the menu draws it: a little past the pull, within limits.
            arrow_->at("W_BArw").srt[Pane::H] = std::min(128.0f, std::max(32.0f, 1.6f * std::fabs(q.dy) / s_.proj.ky));
            arrow_->at("N_BArw").srt[Pane::SY] = q.dy < 0 ? 1.0f : -1.0f;
            arrow_->draw(s_.proj, Mtx::translate((q.x - s_.proj.cx) / s_.proj.kx, (s_.proj.cy - q.y) / s_.proj.ky));
            continue;
        }
        if (!p.on) continue;
        Layout& l = *(grab[i] ? shut_ : open_)[std::min(i, 3)];
        for (const char* n : {"N_Rot", "N_SRot"}) l.at(n).srt[Pane::RZ] = p.roll;
        l.draw(s_.proj, Mtx::translate((p.x - s_.proj.cx) / s_.proj.kx, (s_.proj.cy - p.y) / s_.proj.ky));
    }
}

}  // namespace mnw
