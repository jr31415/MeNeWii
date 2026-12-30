#include "board_notes.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "odh.h"

namespace mnw {

namespace {
const char* const kLayout[3] = {"letterS_a", "letterS_b", "letterS_c"};
const char* const kAnim[3] = {"letters_a", "letters_b", "letters_c"};
constexpr int kShown = 6;                             // letters of the text a note has room for
constexpr float kFarX = 230, kLow = -80, kHigh = 180; // no note is left beyond these

// What a note says: the start of a memo's text, or of a letter's title.
std::string label(const Letter& l) {
    const std::string& all = l.kind == Letter::kMemo ? l.body : l.title;
    const std::vector<u32> chars = utf8_chars(all.substr(0, all.find_first_of("\r\n")));
    std::string out;
    for (size_t i = 0; i < chars.size() && i < kShown; i++) put_utf8(out, chars[i]);
    return chars.size() > kShown ? out + "..." : out;
}
}  // namespace

namespace {
constexpr int kRgb565 = 4;                            // the graphics processor's number for it
bool read_photo(const Bytes& odh, OdhImage& out) { return !odh.empty() && decode_odh(odh, out, 512) && out.height <= 456; }
}  // namespace

Tex photo_texture(const Bytes& odh, int& w, int& h) {
    OdhImage img;
    if (!read_photo(odh, img)) return nullptr;
    w = img.width;
    h = img.height;
    return gfx::tex_native(kRgb565, w, h, View(img.texels));
}

Tex photo_stamp(const Bytes& odh) {
    constexpr int kWide = 64, kHigh = 48;
    OdhImage img;
    if (!read_photo(odh, img)) return nullptr;
    // Drawn small as the graphics processor does it: each pixel from the four nearest, none averaged.
    const int blocks = (img.width + 3) / 4;
    auto texel = [&](int x, int y) {
        x = std::max(0, std::min(img.width - 1, x));
        y = std::max(0, std::min(img.height - 1, y));
        const u8* p = &img.texels[((size_t)(y / 4 * blocks + x / 4) * 16 + y % 4 * 4 + x % 4) * 2];
        const int t = p[0] << 8 | p[1];
        return std::array<float, 3>{(float)((t >> 11) << 3 | t >> 13), (float)((t >> 5 & 63) << 2 | (t >> 9 & 3)), (float)((t & 31) << 3 | (t >> 2 & 7))};
    };
    Bytes small((size_t)kWide * kHigh * 2);
    for (int y = 0; y < kHigh; y++)
        for (int x = 0; x < kWide; x++) {
            const float u = (x + 0.5f) * img.width / kWide - 0.5f, v = (y + 0.5f) * img.height / kHigh - 0.5f;
            const int i = (int)std::floor(u), j = (int)std::floor(v);
            const float a = u - i, b = v - j;
            int c[3];
            for (int k = 0; k < 3; k++)
                c[k] = (int)((texel(i, j)[k] * (1 - a) + texel(i + 1, j)[k] * a) * (1 - b) + (texel(i, j + 1)[k] * (1 - a) + texel(i + 1, j + 1)[k] * a) * b + 0.5f);
            const int t = (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3;
            u8* p = &small[((size_t)(y / 4 * (kWide / 4) + x / 4) * 16 + y % 4 * 4 + x % 4) * 2];
            p[0] = (u8)(t >> 8);
            p[1] = (u8)t;
        }
    return gfx::tex_native(kRgb565, kWide, kHigh, View(small));
}

void BoardNotes::load(const Arc& board) {
    for (int k = 0; k < 3; k++) {
        lyt_[k].reset(new Layout(board, kLayout[k], s_.files.fonts));
        def_[k] = lyt_[k]->anim(std::string(kAnim[k]) + "_DefAnim");
        // Only the pin of this one: the red one, coming and going. The rest it holds still.
        new_[k] = lyt_[k]->anim_only(std::string(kAnim[k]) + "_NewAnim", {"Pin0", "Pin1", "Pin2"});
        paste_[k] = lyt_[k]->anim(std::string(kAnim[k]) + "_PasteLetter");
        in_[k] = lyt_[k]->anim(std::string(kAnim[k]) + "_FocusIn");
        out_[k] = lyt_[k]->anim(std::string(kAnim[k]) + "_FocusOut");
        take_[k] = lyt_[k]->anim(std::string(kAnim[k]) + "_SelectLetter");
        back_[k] = lyt_[k]->anim(std::string(kAnim[k]) + "_ExitLetter");
    }
}

BoardNotes::Page BoardNotes::page(std::vector<Letter> letters, bool paste, int wait) const {
    Page out;
    // The menu reads a day from its end, newest first, and lays each note over those before it: the
    // oldest is on top.
    std::reverse(letters.begin(), letters.end());
    const int n = (int)letters.size();
    for (int i = 0; i < n; i++) {
        const int after = i * 13 / 3;                 // the newest first, a little over four frames apart
        Note note{std::move(letters[i]), "", 0, Play(), 0, nullptr};
        if (note.letter.kind == Letter::kLetter) note.stamp = photo_stamp(note.letter.photo);
        note.label = label(note.letter);
        const Anim* a = paste_[std::min<u32>(note.letter.kind, 2)];
        if (paste && a) { note.wait = wait + after; note.play.once(a); }
        else note.blink = (90 - after * 2 % 90) % 90;              // lying there already: their pins out of step
        out.push_back(std::move(note));
    }
    return out;
}

void BoardNotes::show(std::vector<Letter> letters) { now_ = page(std::move(letters), false, 0); next_.clear(); pointed_ = taken_ = held_ = -1; }
void BoardNotes::add(Letter letter, int wait) {
    std::vector<Letter> one;
    one.push_back(std::move(letter));
    now_.push_back(std::move(page(std::move(one), true, wait)[0]));
}
void BoardNotes::bring(std::vector<Letter> letters, int wait) { next_ = page(std::move(letters), true, wait); }
void BoardNotes::arrive() { now_ = std::move(next_); next_.clear(); pointed_ = taken_ = held_ = -1; }

int BoardNotes::under(float sx, float sy) {
    auto on = [&](int i) {
        const Note& n = now_[i];
        const int k = (int)std::min<u32>(n.letter.kind, 2);
        if (n.wait || !lyt_[k]) return false;
        if (def_[k]) def_[k]->apply(0);
        return lyt_[k]->hit("B_Letter", sx, sy, s_.proj, Mtx::translate(n.letter.x, n.letter.y));
    };
    if (pointed_ >= 0 && on(pointed_)) return pointed_;          // the one lifted stays the one
    for (int i = (int)now_.size() - 1; i >= 0; i--) if (on(i)) return i;
    return -1;
}

int BoardNotes::point(int i) {
    if (i == pointed_) return i;
    if (pointed_ >= 0) now_[pointed_].play.once(out_[std::min<u32>(now_[pointed_].letter.kind, 2)]);
    pointed_ = i;
    if (i < 0) return i;
    // The one pointed at goes over all the others, and stays there.
    std::rotate(now_.begin() + i, now_.begin() + i + 1, now_.end());
    pointed_ = i = (int)now_.size() - 1;
    now_[i].play.once(in_[std::min<u32>(now_[i].letter.kind, 2)]);
    s_.hover("WIPL_SE_BOARD_FOCUS", [&](const Pointer& p) { return under(p.x, p.y) == i; });
    return i;
}

void BoardNotes::hold(int i) {
    held_ = i = point(i);                             // it is lifted, and lies on top
    from_x_ = now_[i].letter.x;
    from_y_ = now_[i].letter.y;
}

void BoardNotes::carry(float dx, float dy) {
    if (held_ < 0) return;
    now_[held_].letter.x = from_x_ + dx;
    now_[held_].letter.y = from_y_ + dy;
}

const Letter* BoardNotes::drop() {
    if (held_ < 0) return nullptr;
    Letter& l = now_[held_].letter;
    held_ = -1;
    if (l.x == from_x_ && l.y == from_y_) return nullptr;
    l.x = std::min(kFarX, std::max(-kFarX, l.x));
    l.y = std::min(kHigh, std::max(kLow, l.y));
    return &l;
}

void BoardNotes::take(int i) {
    taken_ = i;
    now_[i].play.once(take_[std::min<u32>(now_[i].letter.kind, 2)]);
}

void BoardNotes::put_back() {
    if (taken_ < 0) return;
    now_[taken_].play.once(back_[std::min<u32>(now_[taken_].letter.kind, 2)]);
    pointed_ = taken_;                                // still lifted until the pointer is seen elsewhere
    taken_ = -1;
}

void BoardNotes::step() {
    for (Page* p : {&now_, &next_})
        for (Note& n : *p) {
            if (n.wait) { n.wait--; continue; }
            n.play.next();
            n.blink = (n.blink + 1) % 90;             // unhurried: 50 frames orange, 40 red
        }
}

void BoardNotes::draw(float dx, float next_dx) {
    draw(now_, dx);
    draw(next_, next_dx);
}

void BoardNotes::draw(const Page& notes, float dx) {
    for (const Note& n : notes) {
        const int k = (int)std::min<u32>(n.letter.kind, 2);
        if (n.wait || !lyt_[k]) continue;
        if (def_[k]) def_[k]->apply(0);
        n.play.apply();                               // its last frame holds: lifted, put down, taken
        if (new_[k]) new_[k]->apply((float)n.blink);
        lyt_[k]->set_text("T_Letter", n.label);
        if (Pane* q = lyt_[k]->pane("Nigaoe")) {      // the sender's Mii
            const Tex face = faces_.icon(n.letter.face);
            q->gone = !face;
            q->vis = 1;                               // whatever the animations say
            if (face) lyt_[k]->set_texture("Nigaoe", 0, face);
        }
        if (Pane* q = lyt_[k]->pane("N_Pic")) {       // the photo, like a stamp
            q->gone = !n.stamp;
            q->vis = 1;
            if (n.stamp) lyt_[k]->set_texture("LetterPic", 0, n.stamp);
        }
        lyt_[k]->draw(s_.proj, Mtx::translate(n.letter.x + dx, n.letter.y));
    }
}

}  // namespace mnw
