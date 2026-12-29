#include "board_sheet.h"

#include <algorithm>
#include <cmath>

namespace mnw {

namespace {
constexpr int kFly = 17;                              // frames from the note to the middle of the screen
constexpr float kRow = 42;                            // one ruled line
constexpr float kBelow = 46;                          // of a memo n lines long, n - 1 rows less this are out of sight
constexpr float kPage = 300;                          // one press of an arrow moves it this far ...
constexpr int kPageFrames = 20;                       // ... over these, setting off and coming to rest gently
// Pulled with B: still this near to where it was taken hold of, then faster as the square of the
// distance (measured on the Wii Menu), with a sound every so often.
constexpr float kStill = 42, kPull = 4800, kPullSound = 128;
// The layout turns its pair of side arrows a quarter: the "right" one is above, the "left" one below.
const char* const kArrow[2] = {"N_ArwR", "N_ArwL"};
const char* const kArrowHit[2] = {"B_ArwR", "B_ArwL"};

// The text broken into lines as the console does it: at the last letter that fits, within a word or not.
std::vector<std::string> wrap(Layout& l, const std::string& text) {
    std::vector<std::string> out(1);
    const float room = l.at("T_Letter").srt[Pane::W];
    for (u32 c : utf8_chars(text)) {
        if (c == '\r') continue;
        if (c == '\n') { out.push_back(""); continue; }
        std::string longer = out.back();
        put_utf8(longer, c);
        l.set_text("T_Letter", longer);
        if (!out.back().empty() && l.text_width("T_Letter") > room) { out.push_back(""); put_utf8(out.back(), c); }
        else out.back() = std::move(longer);
    }
    return out;
}
}  // namespace

void BoardSheet::load(const Arc& board, const std::string& name) {
    lyt_.reset(new Layout(board, name, s_.files.fonts));
    in_ = lyt_->anim(name + "_SelectLetter");
    out_ = lyt_->anim(name + "_ExitLetter");
    appear_ = lyt_->anim_only(name + "_Appear", {"N_ArwL_End", "N_ArwR__End"});
    loop_ = lyt_->anim(name + "_Loop", "G_ArwRoop");
    static const char* const kSide[2] = {"G_ArwR_Focus", "G_ArwL_Focus"};
    static const char* const kAct[2] = {"G_ArwR_Ac", "G_ArwL_Ac"};
    for (int i = 0; i < 2; i++) {
        on_[i] = lyt_->anim(name + "_FocusOn", kSide[i]);
        off_[i] = lyt_->anim(name + "_FocusOff", kSide[i]);
        press_[i] = lyt_->anim(name + "_Select", kAct[i]);
    }
    // No Mii, nothing attached, and none of the hints of an empty message.
    for (const char* n : {"Nigaoe", "B_Nigaoe", "N_Pic", "B_Pic", "SendPic"}) if (Pane* q = lyt_->pane(n)) q->gone = true;
    for (const char* n : {"T_2l_TextBox", "T_TouchLetter", "T_Nigaoe"}) if (lyt_->pane(n)) lyt_->set_text(n, "");
    piece_ = std::max(1, (int)std::lround(lyt_->at("B_Body").srt[Pane::H] / kRow));
    body_y_ = lyt_->at("N_Body").srt[Pane::Y];
    foot_y_ = lyt_->at("N_Footer").srt[Pane::Y];
}

void BoardSheet::open(const Letter& letter) {
    if (!lyt_) return;
    const std::vector<std::string> lines = wrap(*lyt_, letter.body);
    std::string all;
    for (size_t i = 0; i < lines.size(); i++) all += (i ? "\n" : "") + lines[i];
    lines_ = ((int)lines.size() + piece_ - 1) / piece_ * piece_;   // the sheet is ruled to the end of its last piece
    lyt_->set_text("T_Letter", all);
    lyt_->set_text("T_Header", letter.title);
    x_ = letter.x; y_ = letter.y;
    at_ = from_ = to_ = 0;
    moving_ = t_ = 0;
    shown_ = true; closing_ = false;
    puller_ = -1;
    pulled_ = 0;
    over_[0] = over_[1] = false;
    fly_.once(in_);
    appear_p_.once(appear_);
    loop_p_.start(loop_);
    for (int i = 0; i < 2; i++) { focus_[i] = Play(); press_p_[i] = Play(); if (off_[i]) off_[i]->apply((float)(off_[i]->frames - 1)); }
}

void BoardSheet::close() {
    closing_ = true;
    puller_ = -1;
    t_ = 0;
    fly_.once(out_);
}

float BoardSheet::most() const { return std::max(0.0f, kRow * (lines_ - 1) - kBelow); }

bool BoardSheet::arrow_there(int which) const { return !closing_ && (which ? to_ < most() : to_ > 0); }

float BoardSheet::pull_speed() const { return std::fabs(pull_dy_) < kStill ? 0 : pull_dy_ * std::fabs(pull_dy_) / kPull; }

bool BoardSheet::pull(bool input) {
    if (puller_ < 0) {
        if (!input || closing_) return false;
        for (int i = 0; i < kPads && puller_ < 0; i++) {
            const Pointer& p = s_.ptr[i];
            if (!p.on || !(p.down & kB)) continue;
            puller_ = i;
            pull_x_ = p.x;
            pull_y_ = p.y;
            pull_dy_ = 0;
        }
        return puller_ >= 0;
    }
    const Pointer& p = s_.ptr[puller_];
    if (!input || !(p.held & kB)) { puller_ = -1; return false; }
    if (p.on) pull_dy_ = p.y - pull_y_;
    const float to = std::min(most(), std::max(0.0f, at_ + pull_speed()));
    pulled_ += to - at_;
    if (std::fabs(pulled_) > kPullSound) {
        s_.play("WIPL_SE_B_SCROLL");
        pulled_ -= pulled_ > 0 ? kPullSound : -kPullSound;
    }
    if (to != at_) { at_ = from_ = to_ = to; moving_ = 0; }
    return true;
}

bool BoardSheet::on_arrow(int which, const Pointer& p) { return arrow_there(which) && lyt_->hit(kArrowHit[which], p.x, p.y, s_.proj); }

void BoardSheet::scroll(int dir) {
    const float to = std::min(most(), std::max(0.0f, to_ + dir * kPage));
    if (moving_ || to == to_) return;
    from_ = at_;
    to_ = to;
    moving_ = 1;
    s_.play("WIPL_SE_MESSAGE_SCROLL");
}

void BoardSheet::step(bool input) {
    if (!shown_) return;
    t_++;
    for (Play* p : {&fly_, &appear_p_, &loop_p_, &focus_[0], &focus_[1], &press_p_[0], &press_p_[1]}) p->next();
    if (closing_ && t_ > kFly) shown_ = false;
    if (moving_) {
        const float u = (float)moving_ / kPageFrames;
        const float gone = kPage * u * u * (3 - 2 * u), far = std::fabs(to_ - from_);
        at_ = from_ + (to_ > from_ ? 1 : -1) * std::min(gone, far);
        if (gone >= far || moving_ >= kPageFrames) { at_ = to_; moving_ = 0; }
        else moving_++;
    }
    const bool held = pull(input);                    // then the side arrows are left alone
    if (held) input = false;
    for (int i = 0; i < 2; i++) {
        bool now = false;
        if (input) for (const Pointer& p : s_.ptr) now = now || (p.on && on_arrow(i, p));
        if (now == over_[i]) continue;
        over_[i] = now;
        if (now) s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return on_arrow(i, p); });
        focus_[i].once(now ? on_[i] : off_[i]);
    }
    if (!input || closing_ || moving_) return;
    int dir = (s_.down() & kUpKey) ? -1 : (s_.down() & kDownKey) ? 1 : 0;
    for (int i = 0; i < 2; i++) if (s_.pressed(kA, [&](const Pointer& p) { return on_arrow(i, p); })) { dir = i ? 1 : -1; press_p_[i].once(press_[i]); }
    if (dir) scroll(dir);
}

void BoardSheet::draw() {
    if (!shown_) return;
    const Projection& p = s_.proj;
    fly_.apply();
    // From the note to the middle, and back: in step with the growing.
    const float near = std::min(1.0f, (float)t_ / kFly), away = closing_ ? near : 1 - near;
    Pane& root = lyt_->at("N_MemoRoot");
    root.srt[Pane::X] = x_ * away;
    root.srt[Pane::Y] = y_ * away + at_;
    lyt_->draw_only("N_Header", p);
    Pane &body = lyt_->at("N_Body"), &foot = lyt_->at("N_Footer");
    const int pieces = lines_ / piece_;
    for (int i = 0; i < pieces; i++) {
        const float y = at_ - kRow * piece_ * i;
        if (y > 300 || y < -300) continue;            // out of sight either way
        body.srt[Pane::Y] = body_y_ - kRow * piece_ * i;
        lyt_->draw_only("N_Body", p);
    }
    body.srt[Pane::Y] = body_y_;
    foot.srt[Pane::Y] = foot_y_ - kRow * piece_ * (pieces - 1);
    lyt_->draw_only("N_Footer", p);
    lyt_->draw_only("T_Letter", p);
    if (closing_) return;
    appear_p_.apply();
    loop_p_.apply();
    for (int i = 0; i < 2; i++) { focus_[i].apply(); press_p_[i].apply(); }
    for (int i = 0; i < 2; i++) lyt_->at(kArrow[i]).show(arrow_there(i));
    lyt_->draw_only("N_TopBtn", p);
}

}  // namespace mnw
