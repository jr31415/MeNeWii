#include "board_notes.h"

#include <algorithm>

namespace mnw {

namespace {
const char* const kLayout[3] = {"letterS_a", "letterS_b", "letterS_c"};
const char* const kAnim[3] = {"letters_a", "letters_b", "letters_c"};
constexpr int kShown = 6;                             // letters of the text a note has room for

// What a note says: the start of a memo's text, or of a letter's title.
std::string label(const Letter& l) {
    const std::string& all = l.kind == Letter::kMemo ? l.body : l.title;
    const std::vector<u32> chars = utf8_chars(all.substr(0, all.find_first_of("\r\n")));
    std::string out;
    for (size_t i = 0; i < chars.size() && i < kShown; i++) put_utf8(out, chars[i]);
    return chars.size() > kShown ? out + "..." : out;
}
}  // namespace

void BoardNotes::load(const Arc& board) {
    for (int k = 0; k < 3; k++) {
        lyt_[k].reset(new Layout(board, kLayout[k], s_.files.fonts));
        def_[k] = lyt_[k]->anim(std::string(kAnim[k]) + "_DefAnim");
        // Only the pin of this one: the red one, coming and going. The rest it holds still.
        new_[k] = lyt_[k]->anim_only(std::string(kAnim[k]) + "_NewAnim", {"Pin0", "Pin1", "Pin2"});
        paste_[k] = lyt_[k]->anim(std::string(kAnim[k]) + "_PasteLetter");
        // No Mii of the sender and nothing attached is shown.
        for (const char* n : {"Nigaoe", "N_Pic"}) if (Pane* q = lyt_[k]->pane(n)) q->gone = true;
    }
}

BoardNotes::Page BoardNotes::page(std::vector<Letter> letters, bool paste, int wait) const {
    Page out;
    const int n = (int)letters.size();
    for (int i = 0; i < n; i++) {
        const int after = (n - 1 - i) * 13 / 3;       // the newest first, a little over four frames apart
        Note note{std::move(letters[i]), "", 0, Play(), 0};
        note.label = label(note.letter);
        const Anim* a = paste_[std::min<u32>(note.letter.kind, 2)];
        if (paste && a) { note.wait = wait + after; note.play.once(a); }
        else note.blink = (90 - after * 2 % 90) % 90;              // lying there already: their pins out of step
        out.push_back(std::move(note));
    }
    return out;
}

void BoardNotes::show(std::vector<Letter> letters) { now_ = page(std::move(letters), false, 0); next_.clear(); }
void BoardNotes::bring(std::vector<Letter> letters, int wait) { next_ = page(std::move(letters), true, wait); }
void BoardNotes::arrive() { now_ = std::move(next_); next_.clear(); }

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
        if (!n.play.done()) n.play.apply(); else if (def_[k]) def_[k]->apply(0);
        if (new_[k]) new_[k]->apply((float)n.blink);
        lyt_[k]->set_text("T_Letter", n.label);
        lyt_[k]->draw(s_.proj, Mtx::translate(n.letter.x + dx, n.letter.y));
    }
}

}  // namespace mnw
