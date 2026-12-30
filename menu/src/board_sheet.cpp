#include "board_sheet.h"

#include <algorithm>
#include <cmath>

#include "board_notes.h"
#include "keyboard.h"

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
constexpr float kLeap = 120;                          // farther than a hand goes in a frame
constexpr int kBelieve = 8;                           // frames after which it did go there
// The layout turns its pair of side arrows a quarter: the "right" one is above, the "left" one below.
const char* const kArrow[2] = {"N_ArwR", "N_ArwL"};
const char* const kArrowHit[2] = {"B_ArwR", "B_ArwL"};
constexpr int kShrink = 17, kSent = 51;               // frames a written sheet takes to go
constexpr int kFewest = 4;                            // ruled lines on a blank memo
// Writing: the typed line stands this far up, and the one above it stays in view.
constexpr float kTyping = 145, kCatchUp = 14;
constexpr float kFirstLine = 24.5f;                   // the middle of the first line, from the sheet's middle

// The text broken into lines as the console does it: at the last letter that fits, within a word or not.
std::vector<std::string> wrap(Layout& l, const std::string& text, std::vector<bool>* ended = nullptr) {
    std::vector<std::string> out(1);
    if (ended) ended->assign(1, false);
    const float room = l.at("T_Letter").srt[Pane::W];
    for (u32 c : utf8_chars(text)) {
        if (c == '\r') continue;
        if (c == '\n') {
            out.push_back("");
            if (ended) { ended->back() = true; ended->push_back(false); }
            continue;
        }
        std::string longer = out.back();
        put_utf8(longer, c);
        l.set_text("T_Letter", longer);
        if (!out.back().empty() && l.text_width("T_Letter") > room) {
            out.push_back("");
            put_utf8(out.back(), c);
            if (ended) ended->push_back(false);
        }
        else out.back() = std::move(longer);
    }
    return out;
}
}  // namespace

void BoardSheet::load(const Arc& board, const std::string& name, bool to_write) {
    lyt_.reset(new Layout(board, name, s_.files.fonts));
    letter_to_ = to_write && name == "my_LetterL";
    in_ = lyt_->anim(name + "_SelectLetter");
    if (!to_write && lyt_->pane("ReplyMask")) {
        veil_ = lyt_->anim_only(name + "_Reply", {"ReplyMask"});
        unveil_ = lyt_->anim_only(name + "_ReplyBack", {"ReplyMask"});
    }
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
    // A letter's sheet can show a photo: the envelope's stamp on it, large when pressed.
    if (lyt_->pane("Pic")) {
        frame_w_ = lyt_->at("Pic").srt[Pane::W];
        frame_h_ = lyt_->at("Pic").srt[Pane::H];
    }
    if (!to_write && lyt_->pane("Pic")) {
        const std::vector<std::string> picture = {"N_Pic", "Pic", "W_PicShade", "W_PicBase0", "W_PicBase1", "PicMask", "Wii"};
        zoom_in_ = lyt_->anim_only(name + "_SelectPic", picture);
        zoom_out_ = lyt_->anim_only(name + "_ExitPic", picture);
        photo_on_ = lyt_->anim_only(name + "_PicFocusIn", picture);
        photo_off_ = lyt_->anim_only(name + "_PicFocusOut", picture);
        lost_ = lyt_->anim_only(name + "_Lost", {"N_ArwL_End", "N_ArwR__End"});
        pic_veil_ = lyt_->anim_only(name + "_PicReply", {"ReplyMask"});        // over it large: a little fainter
        pic_unveil_ = lyt_->anim_only(name + "_PicReplyBack", {"ReplyMask"});
    }
    // No photo until a letter has one; being read, no Mii and none of the hints of an empty message.
    for (const char* n : {"N_Pic", "B_Pic", "PicMask", "SendPic"}) if (Pane* q = lyt_->pane(n)) q->gone = !letter_to_ || n[0] != 'S';
    for (const char* n : {"Nigaoe", "B_Nigaoe"}) if (Pane* q = lyt_->pane(n)) q->gone = !to_write;
    for (const char* n : {"T_2l_TextBox", "T_TouchLetter", "T_Nigaoe"}) if (lyt_->pane(n)) lyt_->set_text(n, "");
    if (to_write) {
        lyt_->set_text("T_Header", s_.files.text(133));
        lyt_->set_text("T_Nigaoe", s_.files.text(139));
        lyt_->set_text("T_TouchLetter", s_.files.text(letter_to_ ? 142 : 140));
        std::vector<std::string> moving = {"N_MemoRoot", "Nigaoe", "T_2l_TextBox", "N_Footer", "N_Body", "N_Header", "T_Nigaoe",
                                           "T_TouchLetter", "T_Letter", "Footer_s", "Body_s", "Header_s2", "Footer_s_00", "Header_s0"};
        if (letter_to_) {                             // the envelope and the window saying it is on its way
            moving.insert(moving.end(), {"SendPic", "N_SendMes", "W_SendMes", "T_SendMes", "LetterA_s", "LetterB_s", "LetterC_s",
                                         "LetterA", "LetterB", "LetterC", "T_Header", "N_Pic"});
            lyt_->set_text("T_SendMes", s_.files.text(143));
        }
        grow_ = lyt_->anim_only(name + "_mailin", moving);
        shrink_ = lyt_->anim_only(name + "_mailout", moving);
        sent_ = lyt_->anim_only(name + "_sendout", moving);
        dropped_ = lyt_->anim_only(name + "_returnin", moving);
        touched_ = lyt_->anim_only(name + "_touchletter", {"T_TouchLetter"});
    }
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
    writing_ = false;
    face_ = letter.face;
    reset();
    photo_ = false;
    if (zoom_in_) {
        place_photo(letter.photo);
        for (const char* n : {"N_Pic", "B_Pic", "PicMask"}) if (Pane* q = lyt_->pane(n)) q->gone = !photo_;
        if (photo_) {
            zoom_in_->apply(0);                       // as it lies on the sheet
            if (photo_off_) photo_off_->apply((float)(photo_off_->frames - 1));
        }
    }
    fly_.once(in_);
}

// The picture in its place, which takes the picture's shape and stays within its own.
void BoardSheet::place_photo(const Bytes& odh) {
    photo_ = false;
    if (!lyt_ || !lyt_->pane("Pic")) return;
    int w = 0, h = 0;
    const Tex photo = photo_texture(odh, w, h);
    if (!photo) return;
    photo_ = true;
    lyt_->set_texture("Pic", 0, photo);
    float wide = frame_w_, high = frame_h_;
    if (w > h) {
        high = frame_w_ * h / w;
        if (high > frame_h_) { wide = frame_w_ * (frame_h_ / high); high = frame_h_; }
    } else {
        wide = frame_h_ * w / h;
        if (wide > frame_w_) { high = frame_h_ * (frame_w_ / wide); wide = frame_w_; }
    }
    lyt_->at("Pic").srt[Pane::W] = wide;
    lyt_->at("Pic").srt[Pane::H] = high;
}

void BoardSheet::attach(const Bytes& odh) {
    if (!writing_) return;
    place_photo(odh);
    if (Pane* q = lyt_->pane("N_Pic")) q->gone = !photo_;
}

void BoardSheet::reset() {
    at_ = from_ = to_ = 0;
    moving_ = t_ = 0;
    shown_ = true; closing_ = false;
    veiled_ = quick_ = false;
    puller_ = -1;
    pulled_ = 0;
    over_[0] = over_[1] = false;
    zoomed_ = over_photo_ = false;
    zoom_p_ = photo_p_ = lost_p_ = Play();
    appear_p_.once(appear_);
    loop_p_.start(loop_);
    for (int i = 0; i < 2; i++) { focus_[i] = Play(); press_p_[i] = Play(); if (off_[i]) off_[i]->apply((float)(off_[i]->frames - 1)); }
}

void BoardSheet::write(bool dropped) {
    if (!lyt_) return;
    writing_ = true;
    face_.clear();
    photo_ = false;
    if (Pane* q = lyt_->pane("N_Pic")) q->gone = true;
    if (lyt_->pane("Nigaoe")) lyt_->set_texture("Nigaoe", 0, "th_mii_icon_a.tpl");   // "Mii", until one is picked
    touched_up_ = false;
    up_ = base_ = 0;
    blink_ = leave_ = 0;
    text_.assign(1, "");
    ended_.assign(1, false);
    lines_ = kFewest;
    reset();
    fly_.once(dropped && dropped_ ? dropped_ : grow_);
    touch_p_ = Play();
    if (touched_) touched_->apply(0);
}

void BoardSheet::address(const std::string& name) {
    if (!lyt_ || !letter_to_) return;
    std::string line = name.empty() ? std::string() : s_.files.text(141);
    const size_t at = line.find("xxxxxxxxxx");
    if (at != std::string::npos) line.replace(at, 10, name);
    lyt_->set_text("T_Header", line);
}

void BoardSheet::written(const std::string& body, float up, bool going) {
    if (!lyt_ || !writing_) return;
    text_ = wrap(*lyt_, body, &ended_);
    const int n = (int)text_.size();
    lines_ = std::max(kFewest, n);
    if (up_ == 0) base_ = at_;
    if (going) base_ = std::min(most(), std::max(0.0f, kRow * (n - 1) - kBelow));    // the end of it comes into view
    const float typing = kTyping + kRow * std::max(0, n - 2);
    if (up >= 1) at_ += std::min(kCatchUp, std::max(-kCatchUp, typing - at_));
    else at_ = base_ + (typing - base_) * up;
    from_ = to_ = at_;
    moving_ = 0;
    up_ = up;
    // "Write a memo" goes as the keyboard comes, and is back if nothing was written.
    const bool hidden = up > 0 || !body.empty();
    if (hidden == touched_up_) return;
    touched_up_ = hidden;
    if (hidden) touch_p_.once(touched_);
    else touch_p_.back(touched_);
}

void BoardSheet::veil(bool on) {
    const Anim* a = zoomed_ ? on ? pic_veil_ : pic_unveil_ : on ? veil_ : unveil_;
    if (!a) return;
    veiled_ = true;
    veil_p_.once(a);
}

void BoardSheet::leave(bool posted, bool quick) {
    closing_ = true;
    quick_ = quick;
    puller_ = -1;
    t_ = 0;
    leave_ = posted ? letter_to_ && sent_ ? sent_->frames : kSent : kShrink;
    fly_.once(posted ? sent_ : shrink_);
}

bool BoardSheet::on_paper(const Pointer& p) {
    if (!lyt_ || closing_) return false;
    lyt_->at("N_MemoRoot").srt[Pane::Y] = at_;
    if (lyt_->hit("B_2l_TextBox", p.x, p.y, s_.proj)) return true;
    Pane& body = lyt_->at("N_Body");
    bool hit = false;
    for (int i = 0; i < lines_ / piece_ && !hit; i++) {
        body.srt[Pane::Y] = body_y_ - kRow * piece_ * i;
        hit = lyt_->hit("B_Body", p.x, p.y, s_.proj);
    }
    body.srt[Pane::Y] = body_y_;
    return hit;
}

bool BoardSheet::on_photo(const Pointer& p) {
    if (!lyt_ || !photo_ || writing_ || closing_ || zoomed_ || !zoom_p_.done() || !p.on) return false;
    lyt_->at("N_MemoRoot").srt[Pane::Y] = at_;
    return lyt_->hit("B_Pic", p.x, p.y, s_.proj);
}

void BoardSheet::zoom(bool in) {
    zoomed_ = in;
    over_photo_ = false;
    photo_p_ = Play();
    zoom_p_.once(in ? zoom_in_ : zoom_out_);
    if (in) to_top();                                 // the arrows' work is over while it is up
    else if (lost_) { lost_p_ = Play(); appear_p_.once(appear_); }
}

bool BoardSheet::on_face(const Pointer& p) {
    if (!lyt_ || !writing_ || closing_ || !lyt_->pane("B_Nigaoe")) return false;
    lyt_->at("N_MemoRoot").srt[Pane::Y] = at_;
    return lyt_->hit("B_Nigaoe", p.x, p.y, s_.proj);
}

bool BoardSheet::face_place(float& x, float& y) {
    if (!lyt_ || face_.empty() || !lyt_->pane("Nigaoe")) return false;
    lyt_->at("N_MemoRoot").srt[Pane::Y] = at_;
    const Mtx m = lyt_->world("Nigaoe", s_.proj);
    x = m.m[0][3];
    y = m.m[1][3];
    return true;
}

void BoardSheet::to_top() {
    if (at_ == 0) return;
    from_ = at_;
    to_ = 0;
    moving_ = 1;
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
            leapt_ = 0;
        }
        return puller_ >= 0;
    }
    const Pointer& p = s_.ptr[puller_];
    if (!input || !(p.held & kB)) { puller_ = -1; return false; }
    // A remote aimed near the edge of what its camera sees can report a place far off for a moment,
    // and the speed goes with the square of the distance: a leap is only believed if it lasts.
    if (p.on) {
        const float dy = p.y - pull_y_;
        if (std::fabs(dy - pull_dy_) < kLeap || ++leapt_ > kBelieve) pull_dy_ = dy, leapt_ = 0;
    }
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
    // A sound that goes on for as long as it is held: it is stopped when the page is.
    Sounds* a = s_.sounds;
    if (!a || !a->playing(roll_)) roll_ = s_.play("WIPL_SE_MESSAGE_SCROLL");
}

void BoardSheet::step(bool input) {
    if (roll_ && (!shown_ || closing_ || !moving_)) {
        if (Sounds* a = s_.sounds) a->stop(roll_, 4);
        roll_ = 0;
    }
    if (!shown_) return;
    t_++;
    const bool growing = !zoom_p_.done();
    for (Play* p : {&fly_, &appear_p_, &loop_p_, &touch_p_, &focus_[0], &focus_[1], &press_p_[0], &press_p_[1], &veil_p_, &zoom_p_, &photo_p_, &lost_p_}) p->next();
    if (growing && zoom_p_.done() && zoomed_) lost_p_.once(lost_);             // the arrows go once it is up
    if (quick_) { t_++; fly_.next(); }
    blink_++;
    if (closing_ && t_ > (writing_ ? leave_ : kFly)) shown_ = false;
    if (moving_) {
        const float u = (float)moving_ / kPageFrames;
        const float gone = kPage * u * u * (3 - 2 * u), far = std::fabs(to_ - from_);
        at_ = from_ + (to_ > from_ ? 1 : -1) * std::min(gone, far);
        if (gone >= far || moving_ >= kPageFrames) { at_ = to_; moving_ = 0; }
        else moving_++;
    }
    if (zoomed_) { input = false; puller_ = -1; }
    const bool held = pull(input);                    // then the side arrows are left alone
    if (held) input = false;
    if (photo_) {
        bool now = false;
        if (input) for (const Pointer& p : s_.ptr) now = now || on_photo(p);
        if (now != over_photo_ && !zoomed_) {
            over_photo_ = now;
            if (now) s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return on_photo(p); });
            photo_p_.once(now ? photo_on_ : photo_off_);
        }
    }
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

void BoardSheet::draw_paper() {
    const Projection& p = s_.proj;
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
}

void BoardSheet::draw_writing() {
    const Projection& p = s_.proj;
    fly_.apply();
    touch_p_.apply();
    Pane& root = lyt_->at("N_MemoRoot");
    root.srt[Pane::Y] += at_;                         // (the animation has just set where it stands)
    draw_paper();
    if (const Tex face = faces_ && !face_.empty() ? faces_->icon(face_) : nullptr) lyt_->set_texture("Nigaoe", 0, face);
    for (const char* n : {"Nigaoe", "T_Nigaoe", "T_TouchLetter"}) lyt_->draw_only(n, p);
    if (photo_) lyt_->draw_only("N_Pic", p);
    if (letter_to_) for (const char* n : {"SendPic", "N_SendMes"}) lyt_->draw_only(n, p);
    // The lines, and after each that was ended by hand the console's sign for that, in grey. The
    // letters of a word under way are left out, to be written in red.
    Pane& letters = lyt_->at("T_Letter");
    std::vector<std::string> plain = text_, coloured(text_.size());
    for (size_t i = text_.size(), left = red_; i-- && left;) {
        const std::vector<u32> line = utf8_chars(text_[i]);
        const size_t take = std::min(left, line.size());
        left -= take;
        plain[i].clear();
        for (size_t k = 0; k < line.size(); k++) put_utf8(k < line.size() - take ? plain[i] : coloured[i], line[k]);
    }
    std::string all;
    for (size_t i = 0; i < plain.size(); i++) all += (i ? "\n" : "") + plain[i];
    // While written the letters are near black, without the layout's grey over them.
    const u32 top = letters.ctop, bottom = letters.cbottom;
    letters.ctop = letters.cbottom = 0xFFFFFFFF;
    // And they stand a little right of and above where a posted note has them (measured on the screen).
    constexpr float kNudgeX = 1, kNudgeY = 1.4f;
    letters.srt[Pane::X] += kNudgeX;
    letters.srt[Pane::Y] += kNudgeY;
    const float x = letters.srt[Pane::X];
    Mat* m = lyt_->material("T_Letter");
    float kept[8] = {};
    if (m) for (int i = 0; i < 8; i++) kept[i] = m->col[i + 4];
    auto ink = [&](int r, int g, int b) {
        if (m) for (int i = 0; i < 8; i += 4) { m->col[i + 4] = (float)r; m->col[i + 5] = (float)g; m->col[i + 6] = (float)b; }
    };
    // Words written after `before` on line i. A 16:9 screen narrows the pane, and so that distance.
    const float narrow = letters.srt[Pane::SX] * (letters.flags & 4 ? p.adjust() : 1);
    auto after = [&](size_t i, float before, const std::string& what) {
        lyt_->set_text("T_Letter", std::string(i, '\n') + what);
        letters.srt[Pane::X] = x + before * narrow;
        lyt_->draw_only("T_Letter", p);
        letters.srt[Pane::X] = x;
    };
    ink(20, 20, 20);
    lyt_->set_text("T_Letter", all);
    lyt_->draw_only("T_Letter", p);
    std::vector<float> widths;
    for (const std::string& line : text_) { lyt_->set_text("T_Letter", line); widths.push_back(lyt_->text_width("T_Letter")); }
    ink(255, 50, 50);
    for (size_t i = 0; i < coloured.size(); i++) {
        if (coloured[i].empty()) continue;
        lyt_->set_text("T_Letter", plain[i]);
        after(i, plain[i].empty() ? 0 : lyt_->text_width("T_Letter"), coloured[i]);
    }
    if (up_ > 0 && !closing_ && !rest_.empty()) {
        if (live_) ink(50, 100, 50); else ink(192, 192, 192);
        after(text_.size() - 1, widths.back(), rest_);
    }
    float caret = widths.back();                      // under the hand, a word's preview is as good as written
    if (past_ && !rest_.empty()) { lyt_->set_text("T_Letter", text_.back() + rest_); caret = lyt_->text_width("T_Letter"); }
    ink(200, 200, 200);
    for (size_t i = 0; i < ended_.size(); i++)
        if (ended_[i]) after(i, widths[i], "\xEE\x81\x96");
    if (m) for (int i = 0; i < 8; i++) m->col[i + 4] = kept[i];
    letters.ctop = top;
    letters.cbottom = bottom;
    letters.srt[Pane::X] -= kNudgeX;                  // (the cursor belongs where the posted note's letters are)
    letters.srt[Pane::Y] -= kNudgeY;
    if (up_ > 0 && !closing_) {
        const Mtx w = lyt_->world("T_Letter", p);
        const float left = w.m[0][0] * (caret - letters.srt[Pane::W] / 2) + w.m[0][3], y = at_ + kFirstLine - kRow * (text_.size() - 1);
        gfx::fill(p.cx + left * p.kx - 2.5f, p.cy - y * p.ky - 13, 4.5f * p.adjust(), 28 * p.ky, rgba(255, 0, 0, kCaretBlink[blink_ % 45]));
    }
    if (closing_ || up_ > 0) return;
    appear_p_.apply();
    loop_p_.apply();
    for (int i = 0; i < 2; i++) { focus_[i].apply(); press_p_[i].apply(); }
    for (int i = 0; i < 2; i++) lyt_->at(kArrow[i]).show(arrow_there(i));
    lyt_->draw_only("N_TopBtn", p);
}

void BoardSheet::draw() {
    if (!shown_) return;
    if (writing_) { draw_writing(); return; }
    const Projection& p = s_.proj;
    fly_.apply();
    photo_p_.apply();
    zoom_p_.apply();
    // From the note to the middle, and back: in step with the growing.
    const float near = std::min(1.0f, (float)t_ / kFly), away = closing_ ? near : 1 - near;
    Pane& root = lyt_->at("N_MemoRoot");
    root.srt[Pane::X] = x_ * away;
    root.srt[Pane::Y] = y_ * away + at_;
    draw_paper();
    lyt_->draw_only("T_Letter", p);
    if (Pane* q = lyt_->pane("Nigaoe")) {
        const Tex face = faces_ ? faces_->icon(face_) : nullptr;
        q->gone = !face;
        q->vis = 1;
        if (face) { lyt_->set_texture("Nigaoe", 0, face); lyt_->draw_only("Nigaoe", p); }
    }
    if (!closing_) {
        appear_p_.apply();
        loop_p_.apply();
        for (int i = 0; i < 2; i++) { focus_[i].apply(); press_p_[i].apply(); }
        lost_p_.apply();
        for (int i = 0; i < 2; i++) lyt_->at(kArrow[i]).show(arrow_there(i));
        lyt_->draw_only("N_TopBtn", p);
    }
    if (photo_) for (const char* n : {"PicMask", "N_Pic"}) lyt_->draw_only(n, p);
    if (closing_) return;
    if (veiled_) {
        veil_p_.apply();
        lyt_->draw_only("ReplyMask", p);
    }
}

}  // namespace mnw
