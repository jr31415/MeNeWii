#include "keyboard.h"

#include <algorithm>
#include <cctype>

namespace mnw {

namespace {
// Frames after the press until it starts to move; it comes and goes the same way, up 200 pixels
// while it fades in.
constexpr int kWaitIn = 2, kWaitOut = 1, kMove = 29;
const float kCome[kMove + 1] = {0, .012f, .028f, .047f, .070f, .102f, .137f, .172f, .216f, .259f, .303f, .350f, .400f, .448f, .500f, .550f,
                                .598f, .646f, .695f, .739f, .783f, .825f, .860f, .895f, .926f, .950f, .969f, .985f, .996f, 1};
constexpr float kRise = 200;
// The text cursor swells and fades; this is its opacity, frame by frame.
const u8 kBlink[45] = {0, 0, 0, 5, 10, 17, 26, 36, 47, 60, 73, 88, 102, 116, 130, 143, 156, 167, 178, 187, 194, 199, 203, 203, 203, 201, 196, 190, 182, 173,
                       162, 150, 137, 123, 109, 95, 80, 67, 54, 42, 31, 21, 14, 7, 2};
constexpr int kEraseFirst = 36, kEraseEvery = 9;      // Backspace held down
constexpr int kTapTime = 90;                          // the keypad takes a letter as final this long after the last press

// The typewriter's keys 0 to 49: what they give as they are and with Shift. 41 to 43 are Japan's.
const char32_t kPlain[] = U"1234567890-qwertyuiopasdfghjkl:zxcvbnm,.=123[]'`/@";
const char32_t kShifted[] = U"!\\#$%^&*()_QWERTYUIOPASDFGHJKL;ZXCVBNM<>+123{}\"?~¦";
// The keypad's keys, 0 to 10 without 9, and what their presses go through.
const char32_t* const kTaps[] = {U".,?@-_!1", U"abc2", U"def3", U"ghi4", U"jkl5", U"mno6", U"pqrs7", U"tuv8", U"wxyz9", U"", U" 0"};
const char* const kLabels[] = {".,?@", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", ("\xE2\x90\xA3" "0")};
const char* const kDigits[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "", "0"};
const char* const kModes[] = {"Abc", "abc", "ABC", "123"};
enum { kQuit, kOk, kToTypewriter, kToKeypad };        // the bar's buttons

bool letter(u32 c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
std::string utf8(u32 c) { std::string s; put_utf8(s, c); return s; }
}  // namespace

Keyboard::Keyboard(Shared& s) : s_(s) {}

bool Keyboard::load() {
    if (keys_) return true;
    try {
        const Arc a = s_.files.layout("sofKeybd");
        auto make = [&](const char* name) { return std::unique_ptr<Layout>(new Layout(a, name, s_.files.fonts)); };
        back_ = make("fs_vk_bg_a");
        bar_ = make("fs_vk_toolbar_a");
        one_line_ = make("fs_vk_textbox_b");
        two_line_ = make("fs_vk_textbox_a");
        box_ = one_line_.get();
        pad_ = make("fs_vk_cellphone_a");
        keys_ = make("fs_vk_ascii_keytop_a");
        for (const char* n : {"N_KeyChange_USEU", "N_KeyChange_JP", "N_VK_grid", "N_modeSelect_all", "N_modeSelect_kr", "P_key_41", "P_key_42", "P_key_43", "P_key_LF",
                              "P_SHIFTMark", "P_CAPSMark", "P_key_HENKAN"})
            if (Pane* p = keys_->pane(n)) p->show(false);
        for (const char* n : {"N_CP_onlyEU", "N_CP_onlyJP", "N_CP_LF_all", "W_CPkey_09", "P_CPkey_dakuten"})
            if (Pane* p = pad_->pane(n)) p->show(false);
        for (const char* n : {"N_CHN", "N_separateBarAll", "N_separateBarKOR"}) {
            if (Pane* p = one_line_->pane(n)) p->show(false);
            if (Pane* p = two_line_->pane(n)) p->show(false);
        }
        // A Korean console has a line and a prompt of its own in the box of one line.
        korea_ = s_.set.region == 4;
        if (Pane* p = one_line_->pane(korea_ ? "N_JPNUSAEUR" : "N_KOR")) p->show(false);
        for (const char* n : {"T_title_textJPN", "T_title_textCHN", korea_ ? "T_title_text" : "T_title_textKOR"})
            if (Pane* p = one_line_->pane(n)) p->show(false);
        if (Pane* p = two_line_->pane("N_txt_scrl")) p->show(false);            // nothing here is long enough to scroll
        // The console has the typed line a pixel further up and along than the file does, and the
        // Korean one four pixels up.
        if (Pane* p = one_line_->pane(korea_ ? "T_2l_TextBoxKOR" : "T_2l_TextBox")) { p->srt[Pane::X] += 1 / s_.proj.kx; p->srt[Pane::Y] += korea_ ? 4 : 1; }
        bar_->set_text("T_BT_cancel", s_.files.text(37));
        bar_->set_text("T_BT_confirm", s_.files.text(46));

        auto button = [](Layout* l, const std::string& pane, const std::string& bound, const std::string& stem, const std::string& model) {
            Button b;
            b.lyt = l; b.pane = pane; b.bound = bound; b.stem = stem; b.model = model;
            return b;
        };
        tools_.clear();
        for (const char* n : {"BT_cancel", "BT_confirm", "kyChng_QWERTY", "kyChng_CP"}) {
            const std::string name = n;
            tools_.push_back(button(bar_.get(), "P_" + name, "B_" + name, "fs_vk_toolbar_a", name[0] == 'B' ? "P_BT_cancel" : "P_kyChng_QWERTY"));
        }
        typewriter_.clear();
        for (int i = 0; i < 50; i++) {
            if (i >= 41 && i <= 43) continue;
            const std::string n = fmt("key_%02d", i);
            typewriter_.push_back(button(keys_.get(), "P_" + n, "B_" + n, "fs_vk_ascii_keytop_a", "P_key_00"));
        }
        for (const char* n : {"key_DELETE", "key_SHIFT", "key_CAPS", "key_SPACE"})
            typewriter_.push_back(button(keys_.get(), std::string("P_") + n, std::string("B_") + n, "fs_vk_ascii_keytop_a", std::string("P_") + n));
        keypad_.clear();
        for (int i = 0; i <= 10; i++) {
            if (i == 9) continue;
            const std::string n = fmt("CPkey_%02d", i);
            keypad_.push_back(button(pad_.get(), "W_" + n, "B_" + n, "fs_vk_cellphone_a", "W_CPkey_00"));
        }
        keypad_.push_back(button(pad_.get(), "W_CPkey_DELETE", "B_CPkey_DELETE", "fs_vk_cellphone_a", "W_CPkey_00"));
        for (int i = 0; i < 4; i++) {
            const std::string n = fmt("ChngTag_%02d", i);
            keypad_.push_back(button(pad_.get(), "W_" + n, "B_" + n, "fs_vk_cellphone_a", "W_ChngTag_00"));
            pad_->set_text("T_" + n, kModes[i]);
        }
        keypad_.push_back(button(pad_.get(), "W_CPkey_11", "B_CPkey_11", "fs_vk_cellphone_a", "W_CPkey_00"));
        pad_->set_text("T_CPkey_11", ".");
    } catch (const Error&) { keys_.reset(); }
    return keys_ != nullptr;
}

void Keyboard::animate(Button& b, const char* which) {
    // These run to the very end of their last frame, where their keys are.
    if (const Anim* a = b.lyt->anim_as(b.stem + "_" + which, {{b.model, b.pane}})) b.play.start(a, 0, (float)a->frames);
}

void Keyboard::light(Button& b, bool on) {
    if (b.lit == on) return;
    b.lit = on;
    animate(b, on ? "toggle-on" : "toggle-off");
}

void Keyboard::open(const Field& f) {
    if (!load()) return;
    two_lines_ = f.two_lines;
    masked_ = f.masked;
    box_ = (two_lines_ ? two_line_ : one_line_).get();
    const bool own = korea_ && !two_lines_;
    text_pane_ = own ? "T_2l_TextBoxKOR" : "T_2l_TextBox";
    title_pane_ = own ? "T_title_textKOR" : "T_title_text";
    line_ = utf8_chars(f.text);
    max_ = f.max;
    digits_ = f.digits;
    dot_ = f.dot;
    confirmed_ = false;
    shift_ = caps_ = false;
    phone_ = digits_;
    mode_ = digits_ ? 3 : 0;
    tap_key_ = -1;
    erasing_ = 0;
    eraser_ = -1;
    key_held_ = 0;
    for (auto* list : {&tools_, &typewriter_, &keypad_})
        for (Button& b : *list) {
            b.over = false;
            b.lit = false;
            b.off = false;
            animate(b, "normal");
            b.play.apply();
        }
    // The number pad has no other view to go to and no other modes. A Korean console has no keypad
    // for letters.
    for (const char* n : {"P_keyChange", "P_kyChng_QWERTY", "P_kyChng_CP"})
        if (Pane* p = bar_->pane(n)) p->show(!digits_ && !korea_);
    tools_[kToTypewriter].off = tools_[kToKeypad].off = digits_ || korea_;
    for (int i = 0; i < 4; i++) {
        if (Pane* p = pad_->pane(fmt("W_ChngTag_%02d", i))) p->show(!digits_);
        keypad_[11 + i].off = digits_;
    }
    if (Pane* p = pad_->pane("W_CPkey_11")) p->show(dot_);          // the last of the keypad's buttons
    keypad_[15].off = !dot_;
    if (!digits_) {
        light(tools_[kToTypewriter], true);
        light(keypad_[11 + mode_], true);
    }
    box_->set_text(title_pane_, f.prompt);
    letters();
    show_text();
    phase_ = kAsked;
    t_ = 0;
    s_.play("WIPL_SE_SK_OPEN");
}

std::string Keyboard::text() const {
    std::string s;
    for (u32 c : line_) put_utf8(s, c);
    return s;
}

std::vector<Keyboard::Button*> Keyboard::shown() {
    std::vector<Button*> out;
    for (Button& b : tools_) out.push_back(&b);
    for (Button& b : phone_ ? keypad_ : typewriter_) out.push_back(&b);
    return out;
}

void Keyboard::letters() {
    for (int i = 0; i < 50; i++) {
        if (i >= 41 && i <= 43) continue;
        u32 c = shift_ ? (u32)kShifted[i] : (u32)kPlain[i];
        if (letter(c)) c = (u32)(shift_ != caps_ ? kShifted[i] : kPlain[i]);
        keys_->set_text(fmt("T_key_%02d", i), utf8(c));
    }
    const bool upper = mode_ == 2 || (mode_ == 0 && (line_.empty() || tap_key_ >= 0));
    for (int i = 0; i <= 10; i++) {
        if (i == 9) continue;
        std::string s = mode_ == 3 ? kDigits[i] : kLabels[i];
        if (mode_ != 3 && !upper) for (char& c : s) c = (char)std::tolower((unsigned char)c);
        pad_->set_text(fmt("T_CPkey_%02d", i), s);
    }
}

void Keyboard::show_text() {
    std::string s, line;
    row_ = 0;
    line_width_ = 0;
    for (size_t i = 0; i < line_.size(); i++) {
        if (tap_key_ >= 0 && i + 1 == line_.size()) break;          // the letter under way is drawn in its own colour
        const u32 letter = masked_ ? (u32)'*' : line_[i];
        std::string longer = line;
        put_utf8(longer, letter);
        box_->set_text(text_pane_, longer);
        if (two_lines_ && !line.empty() && box_->text_width(text_pane_) > box_->at(text_pane_).srt[Pane::W]) {
            s += '\n';
            row_++;
            longer.clear();
            put_utf8(longer, letter);
        }
        put_utf8(s, letter);
        line = longer;
    }
    box_->set_text(text_pane_, line);
    line_width_ = box_->text_width(text_pane_);
    box_->set_text(text_pane_, s);
    Pane* prompt = box_->pane("N_Title_text_ALL");
    if (!prompt) prompt = box_->pane(title_pane_);
    if (prompt) { prompt->show(line_.empty()); prompt->alpha(255); }
}

void Keyboard::commit() {
    if (tap_key_ < 0) return;
    tap_key_ = -1;
    if ((int)line_.size() > max_) {
        line_.pop_back();
        s_.play("WIPL_SE_CHAR_DELETE_ERROR");
    }
    letters();
    show_text();
}

void Keyboard::type(u32 c) {
    if ((int)line_.size() >= max_) { s_.play("WIPL_SE_CHAR_DELETE_ERROR"); return; }
    line_.push_back(c);
    s_.play("WIPL_SE_CHAR_INPUT");
    if (shift_) {
        shift_ = false;
        light(typewriter_[typewriter_.size() - 3], false);
    }
    letters();
    show_text();
}

void Keyboard::erase() {
    if (line_.empty()) { s_.play("WIPL_SE_CHAR_DELETE_ERROR"); return; }
    line_.pop_back();
    tap_key_ = -1;
    s_.play("WIPL_SE_CHAR_DELETE");
    letters();
    show_text();
}

void Keyboard::finish(bool ok) {
    commit();
    animate(tools_[ok ? kOk : kQuit], "pushed");
    confirmed_ = ok;
    phase_ = kGoing;
    t_ = 0;
    s_.play("WIPL_SE_CHAR_DECIDE");
}

void Keyboard::press(int i) {
    if (i == kQuit || i == kOk) { finish(i == kOk); return; }
    const std::vector<Button*> all = shown();
    Button& b = *all[i];
    animate(b, "pushed");
    if (i < 4) {
        switch (i) {
        case kToTypewriter: case kToKeypad:
            if (phone_ == (i == kToKeypad)) break;
            commit();
            phone_ = i == kToKeypad;
            light(tools_[kToTypewriter], !phone_);
            light(tools_[kToKeypad], phone_);
            s_.play(phone_ ? "WIPL_SE_SK_SWITCH_TO_KETAI" : "WIPL_SE_SK_SWITCHING_01");
            break;
        }
        return;
    }
    const int k = i - 4;
    if (!phone_) {
        const int last = (int)typewriter_.size();
        Button& shift = typewriter_[last - 3];
        Button& caps = typewriter_[last - 2];
        if (k == last - 4) { erase(); return; }
        if (k == last - 3) {                          // Shift, and Shift again: Caps
            if (shift_) caps_ = true;
            shift_ = !shift_;
            light(shift, shift_);
            light(caps, caps_);
            s_.play("WIPL_SE_SK_SWITCHING_02");
        } else if (k == last - 2) {
            caps_ = !caps_;
            light(caps, caps_);
            s_.play("WIPL_SE_SK_SWITCHING_02");
        } else if (k == last - 1) type(' ');
        else {
            const int n = k < 41 ? k : k + 3;
            u32 c = shift_ ? (u32)kShifted[n] : (u32)kPlain[n];
            if (letter(c)) c = (u32)(shift_ != caps_ ? kShifted[n] : kPlain[n]);
            type(c);
        }
        letters();
        return;
    }
    if (k == 10) { erase(); return; }
    if (k == 15) { type('.'); return; }
    if (k > 10) {                                     // a mode
        commit();
        light(keypad_[11 + mode_], false);
        mode_ = k - 11;
        light(keypad_[11 + mode_], true);
        s_.play("WIPL_SE_SK_SWITCHING_02");
        letters();
        return;
    }
    const int key = k < 9 ? k : 10;
    if (mode_ == 3) { type((u8)kDigits[key][0]); return; }
    const std::u32string round = kTaps[key];
    const bool again = tap_key_ == key && tap_age_ < kTapTime;
    u32 c;
    if (again) {
        tap_ = (tap_ + 1) % (int)round.size();
        c = (u32)round[tap_];
        if (letter(c) && line_.back() >= 'A' && line_.back() <= 'Z') c += 'A' - 'a';
        line_.back() = c;
    } else {
        commit();
        tap_ = 0;
        c = (u32)round[0];
        if (letter(c) && (mode_ == 2 || (mode_ == 0 && line_.empty()))) c += 'A' - 'a';
        line_.push_back(c);
        tap_key_ = key;
    }
    tap_age_ = 0;
    s_.play("WIPL_SE_CHAR_INPUT");
    letters();
    show_text();
}

void Keyboard::hover() {
    const std::vector<Button*> all = shown();
    std::vector<bool> under(all.size(), false);
    for (const Pointer& p : s_.ptr) {
        if (!p.on) continue;
        for (size_t i = 0; i < all.size(); i++)
            if (!all[i]->off && all[i]->lyt->hit(all[i]->bound, p.x, p.y, s_.proj)) { under[i] = true; break; }
    }
    for (size_t i = 0; i < all.size(); i++) {
        Button& b = *all[i];
        if (under[i] == b.over) continue;
        b.over = under[i];
        // The chosen view and mode stay as they are: there is nothing to choose.
        const bool chosen = b.lit && ((i >= kToTypewriter && i <= kToKeypad) || (phone_ && i >= 4 + 11));
        if (chosen) continue;
        const bool typed = !phone_ && i >= 4;
        if (b.over) {
            animate(b, b.lit && typed ? "toggleon_focus-in" : "focus-in");
            b.lyt->raise(b.pane);
            s_.play("WIPL_SE_CHAR_FOCUS");
        } else animate(b, b.lit && typed ? "toggleon_focus-out" : "focus-out");
    }
}

bool Keyboard::step(bool input) {
    if (phase_ == kAway) return false;
    t_++;
    blink_++;
    for (auto* list : {&tools_, &typewriter_, &keypad_}) for (Button& b : *list) b.play.next();
    if (tap_key_ >= 0 && ++tap_age_ >= kTapTime) commit();
    if (phase_ == kAsked && t_ >= kWaitIn) { phase_ = kComing; t_ = 0; }
    else if (phase_ == kComing && t_ >= kMove) { phase_ = kUp; t_ = 0; }
    else if (phase_ == kGoing && t_ >= kWaitOut + kMove) { phase_ = kAway; return true; }
    if (phase_ != kUp || !input) return false;

    hover();
    const std::vector<Button*> all = shown();
    const int back = phone_ ? 4 + 10 : 4 + (int)typewriter_.size() - 4;          // where Backspace is in `all`
    for (int n = 0; n < kPads && phase_ == kUp; n++) {
        const Pointer& p = s_.ptr[n];
        if (!p.on || !(p.down & kA)) continue;
        for (size_t i = 0; i < all.size(); i++) {
            if (all[i]->off || !all[i]->lyt->hit(all[i]->bound, p.x, p.y, s_.proj)) continue;
            press((int)i);
            if ((int)i == back) { eraser_ = n; erasing_ = 0; }
            break;
        }
    }
    if (eraser_ >= 0 && phase_ == kUp) {
        const Pointer& p = s_.ptr[eraser_];
        if (!p.on || !(p.held & kA) || !all[back]->lyt->hit(all[back]->bound, p.x, p.y, s_.proj)) eraser_ = -1;
        else if (++erasing_ >= kEraseFirst && (erasing_ - kEraseFirst) % kEraseEvery == 0) erase();
    }

    for (u32 c : s_.typed) {
        if (phase_ != kUp) break;
        if (c == '\r') finish(true);
        else if (c == 27) finish(false);
        else if (c == '\b') { erase(); key_held_ = 0; }
        else if (c >= ' ' && c != 127 && (!digits_ || (c >= '0' && c <= '9') || (dot_ && c == '.'))) { commit(); type(c); }
    }
    if (s_.erase_held && phase_ == kUp && ++key_held_ >= kEraseFirst && (key_held_ - kEraseFirst) % kEraseEvery == 0) erase();
    return false;
}

void Keyboard::draw() {
    int k = 0;
    if (phase_ == kComing) k = std::min(t_, kMove);
    else if (phase_ == kUp) k = kMove;
    else if (phase_ == kGoing) k = kMove - std::max(0, std::min(t_ - kWaitOut, kMove));
    const float a = kCome[k];
    if (phase_ == kAway || a <= 0) return;
    const float down = kRise * (1 - a);
    const Mtx at = Mtx::translate(0, -down);
    for (auto* list : {&tools_, &typewriter_, &keypad_}) for (Button& b : *list) b.play.apply();
    back_->draw(s_.proj, Mtx(), a);
    // The bar at the bottom and the band at the top have a third as far to go.
    if (Pane* top = bar_->pane("N_UP")) top->srt[Pane::Y] = down / 3;
    if (Pane* bottom = bar_->pane("N_DOWN")) bottom->srt[Pane::Y] = -down / 3;
    bar_->draw(s_.proj, Mtx(), a);
    box_->draw(s_.proj, at, a);
    (phone_ ? pad_ : keys_)->draw(s_.proj, at, a);

    // After the text: the keypad's letter under way, in red, and the cursor.
    const Pane& line = box_->at(text_pane_);
    const float width = line_width_;
    const float down_to = row_ * line.fh;             // the line being typed is this far down
    const Mtx w = box_->world(text_pane_, s_.proj, at);
    float end = -line.srt[Pane::W] / 2 + width;
    if (tap_key_ >= 0 && !line_.empty()) {
        Mat* m = box_->material(text_pane_);
        float kept[4];
        std::string whole;
        box_->set_text(text_pane_, utf8(line_.back()));
        const float one = box_->text_width(text_pane_);
        if (m) {
            for (int i = 0; i < 4; i++) kept[i] = m->col[8 + i];
            m->col[8] = 200; m->col[9] = 30; m->col[10] = 30;
        }
        box_->draw_only(text_pane_, s_.proj, at * Mtx::translate(width, -down_to), a);
        if (m) for (int i = 0; i < 4; i++) m->col[8 + i] = kept[i];
        show_text();
        end += one;
    }
    // The box of two lines writes from its top, the other in its middle.
    // Korea's line is in smaller letters, with a shorter cursor.
    const float high = two_lines_ ? line.fh * 0.93f : korea_ ? 35 : 53, lower = two_lines_ ? down_to - (line.srt[Pane::H] - line.fh) / 2 : 0;
    const float x = s_.proj.cx + (w.m[0][0] * (end - 2) + w.m[0][3]) * s_.proj.kx, y = s_.proj.cy - (w.m[1][3] - lower) * s_.proj.ky;
    gfx::fill(x, y - (two_lines_ ? high / 2 : korea_ ? 14 : 27), 4 * s_.proj.adjust(), high, rgba(255, 0, 0, (int)(kBlink[blink_ % 45] * a)));
}

}  // namespace mnw
