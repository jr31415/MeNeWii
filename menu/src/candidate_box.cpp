// How the bar behaves is known from the wii-ipl decompilation (tiCandidateBox.cpp; see README,
// Credits) and from watching the menu.
#include "candidate_box.h"

#include <algorithm>

namespace mnw {

namespace {
// As with the keys, these run to the very end of their last frame, where their keys are.
void run(Play& play, const Anim* a) { if (a) play.start(a, 0, (float)a->frames); }
constexpr int kSwap = 12;                             // frames a press of the button takes
constexpr int kSlide = 15;                            // ... and a page to slide by
const char* const kArrow[2] = {"P_prdc_scrl_Left", "P_prdc_scrl_Rght"};
const char* const kButton[2] = {"P_OffBtn", "P_OnBtn"};
std::string utf8_of(const std::u32string& w) { std::string s; for (char32_t c : w) put_utf8(s, (u32)c); return s; }
}  // namespace

void CandidateBox::Anm::over(bool on) {
    if (on && (state == kNormal || state == kFocusOut)) start(kFocusIn);
    else if (!on && (state == kFocusIn || state == kRollOver || state == kPushed)) start(kFocusOut);
}

void CandidateBox::Anm::next() {
    if (!play.done()) { play.next(); return; }
    if (state == kFocusIn || state == kPushed) start(kRollOver);
    else if (state == kFocusOut) start(kNormal);
}

void CandidateBox::load(const Arc& keys) {
    lyt_.reset(new Layout(keys, "fs_vk_predictinput_a", s_.files.fonts));
    const std::string base = "fs_vk_predictinput_a_";
    const char* const state[kStates] = {"normal", "foucus_in", "roll_over", "focus_out", "pushed"};
    for (int k = 0; k < kStates; k++) {
        for (int i = 0; i < kPanes; i++) text_[i].a[k] = lyt_->anim_as(base + state[k], {{"T_prdc_Text_00", fmt("T_prdc_Text_%02d", i)}});
        arrow_[0].a[k] = lyt_->anim_only(base + state[k], {kArrow[0]});
        arrow_[1].a[k] = lyt_->anim_as(base + state[k], {{kArrow[0], kArrow[1]}});
        for (int i = 0; i < 2; i++) toggle_[i].a[k] = lyt_->anim_only(base + state[k], {kButton[i]});
    }
    open_ = lyt_->anim_only(base + "predict_on", {"W_predictWindow"});
    shut_ = lyt_->anim_only(base + "predict_off", {"W_predictWindow"});
    stand_ = lyt_->anim_only(base + "normal", {"W_predictWindow"});
    for (int i = 0; i < 2; i++) button_push_[i] = lyt_->anim_only(base + "onoffbutton_pushed", {kButton[i]});
    if (const Anim* a = lyt_->anim(base + "normal")) a->apply((float)a->frames);
    // The buttons of Japan's and China's keyboards wait off a 4:3 screen.
    for (const char* n : {"P_JPOffBtn", "P_CNOffBtn", "P_CNOnBtn"}) if (Pane* p = lyt_->pane(n)) p->show(false);
}

void CandidateBox::reset(bool on) {
    on_ = shown_on_ = on;
    swap_ = 0;
    button_ = Play();
    window_ = Play();
    run(window_, on ? stand_ : shut_);
    if (!on) window_.at = window_.from = window_.to;       // shut already
    for (Anm& a : toggle_) a.start(kNormal);
    for (Anm& a : arrow_) a.start(kNormal);
    bare_ = false;
    set_words({});
}

float CandidateBox::margin() const { return s_.proj.wide ? 10.0f : 20.0f; }
float CandidateBox::squeeze() const { return s_.proj.adjust(); }

void CandidateBox::set_words(std::vector<std::u32string> words) {
    words_ = std::move(words);
    widths_.clear();
    if (lyt_) for (std::u32string& w : words_) {
        if (!w.empty() && (w[0] == U' ' || w[0] == 0x3000)) w[0] = 0xE057;       // the font's sign for a space
        lyt_->set_text("T_prdc_Text_00", utf8_of(w));
        widths_.push_back(lyt_->text_width("T_prdc_Text_00"));
    }
    base_ = 0;
    slide_ = 0;
    offset_ = 0;
    live_ = pointed_ = -1;
    preview_.clear();
    if (!words_.empty()) bare_ = false;
    for (Anm& a : text_) a.start(kNormal);
    place();
}

void CandidateBox::place() {
    if (!lyt_) return;
    const float left = lyt_->at("N_prdcTextArea").srt[Pane::X], room = lyt_->at("N_prdcTextArea").srt[Pane::W];
    const int n = (int)words_.size();
    for (int i = 0; i < kPanes; i++) {
        lyt_->at(fmt("T_prdc_Text_%02d", i)).show(false);
        lyt_->at(fmt("B_prdc_Text_%02d", i)).srt[Pane::W] = 0;
    }
    auto put = [&](int word, float x) {
        const int k = ((word - base_) % kPanes + kPanes) % kPanes;
        const std::string name = fmt("T_prdc_Text_%02d", k);
        lyt_->set_text(name, utf8_of(words_[word]));
        Pane& t = lyt_->at(name);
        Pane& b = lyt_->at(fmt("B_prdc_Text_%02d", k));
        t.show(true);
        t.srt[Pane::W] = width_of(word);
        b.srt[Pane::W] = width_of(word) * squeeze();
        t.srt[Pane::X] = b.srt[Pane::X] = x + width_of(word) * squeeze() / 2;
    };
    first_ = base_;
    for (float x = offset_; x > 0 && first_ > 0;) {   // those coming in from the left
        first_--;
        x -= margin() + width_of(first_) * squeeze();
        put(first_, left + x);
    }
    float x = offset_;
    int i = base_;
    for (; i < n && x < room; i++) {
        put(i, left + x);
        x += margin() + width_of(i) * squeeze();
    }
    last_ = i - 1;
    more_ = i < n || (x - margin() > room && last_ > base_);
}

int CandidateBox::next_page(int from) const {
    const float room = lyt_->at("N_prdcTextArea").srt[Pane::W];
    float x = -margin();
    int i = from;
    while (x <= room) {
        if (i == (int)words_.size()) return -1;
        x += margin() + width_of(i++) * squeeze();
    }
    if (i - 1 == from) i++;
    return i - 1;
}

int CandidateBox::previous_page(int from) const {
    const float room = lyt_->at("N_prdcTextArea").srt[Pane::W];
    float x = -margin();
    int i = from - 1;
    while (x <= room) {
        if (i < 0) return 0;
        x += margin() + width_of(i--) * squeeze();
    }
    if (i + 2 == from) i--;
    return i + 2;
}

bool CandidateBox::can_go(int dir) const { return on_ && !words_.empty() && (dir < 0 ? base_ > 0 : more_); }

void CandidateBox::scroll_to(int word) {
    if (word < 0 || word >= (int)words_.size() || word == base_) return;
    float x = 0;
    for (int i = base_; i < word; i++) x -= margin() + width_of(i) * squeeze();
    for (int i = word; i < base_; i++) x += margin() + width_of(i) * squeeze();
    to_offset_ = x;
    to_base_ = word;
    slide_ = 1;
    s_.play("WIPL_SE_LINE_SCROLL");
}

CandidateBox::Act CandidateBox::step(bool input) {
    if (!lyt_) return kNothing;
    window_.next();
    button_.next();
    for (Anm& a : text_) a.next();
    for (Anm& a : arrow_) a.next();
    for (Anm& a : toggle_) a.next();
    if (swap_ && !--swap_) {
        shown_on_ = on_;
        button_ = Play();
        for (Anm& a : toggle_) a.start(kNormal);
    }
    if (slide_) {
        const float u = (float)slide_ / kSlide;
        offset_ = to_offset_ * u * u * (3 - 2 * u);
        if (slide_++ >= kSlide) {
            slide_ = 0;
            offset_ = 0;
            base_ = to_base_;
            for (Anm& a : text_) a.start(kNormal);
        }
        place();
    }
    if (!input) return kNothing;

    const Projection& p = s_.proj;
    const bool moving = !window_.done() || swap_;
    auto over = [&](const std::string& pane, const Pointer& q) { return q.on && lyt_->hit(pane, q.x, q.y, p); };
    Act act = kNothing;

    const std::string button = shown_on_ ? "B_OnBtn" : "B_OffBtn";
    bool on_button = false, on_arrow[2] = {}, on_area = false;
    int word = -1;
    for (const Pointer& q : s_.ptr) {
        const bool a = q.down & kA;
        if (over(button, q)) {
            on_button = true;
            if (a && !moving) {
                on_ = !on_;
                bare_ = on_;
                swap_ = kSwap;
                run(button_, button_push_[shown_on_]);
                run(window_, on_ ? open_ : shut_);
                if (on_) for (Anm& o : arrow_) o.start(kNormal);
                s_.play(on_ ? "WIPL_SE_SK_PREDICT_ON" : "WIPL_SE_SK_PREDICT_OFF");
                act = kTurned;
            }
        }
        if (!on_ || moving) continue;
        for (int i = 0; i < 2; i++) {
            const std::string bound = i ? "B_prdc_scrl_Rght" : "B_prdc_scrl_Left";
            if (!can_go(i ? 1 : -1) || !over(bound, q)) continue;
            on_arrow[i] = true;
            if (!slide_ && ((q.down | q.held) & kA)) {       // held, it goes on page by page
                arrow_[i].start(kPushed);
                scroll_to(i ? next_page(base_) : previous_page(base_));
            }
        }
        if (slide_ || !over("N_prdcTextArea", q)) continue;
        on_area = true;
        for (int i = first_; i <= last_; i++) {
            const int k = ((i - base_) % kPanes + kPanes) % kPanes;
            if (!over(fmt("B_prdc_Text_%02d", k), q)) continue;
            word = i;
            if (a && act == kNothing) {
                picked_ = words_[i];
                text_[k].start(kPushed);
                s_.play("WIPL_SE_CHAR_DECIDE");
                act = kPicked;
            }
            break;
        }
    }

    const int slot = shown_on_ ? 1 : 0;
    const bool was = toggle_[slot].state == kFocusIn || toggle_[slot].state == kRollOver;
    if (!swap_) {
        toggle_[slot].over(on_button);
        if (on_button && !was) s_.play("WIPL_SE_CHAR_FOCUS");
    }
    for (int i = 0; i < 2; i++) {
        const bool before = arrow_[i].state != kNormal && arrow_[i].state != kFocusOut;
        arrow_[i].over(on_arrow[i]);
        if (on_arrow[i] && !before) s_.play("WIPL_SE_CHAR_FOCUS");
    }
    if (word >= 0 && word != live_) {
        s_.play("WIPL_SE_CHAR_FOCUS");
        preview_ = words_[word];
    }
    if (word >= 0) pointed_ = word;
    if (on_area || word >= 0 || !slide_) live_ = word;
    for (int i = 0; i < kPanes; i++) {
        const bool here = live_ >= 0 && i == ((live_ - base_) % kPanes + kPanes) % kPanes;
        text_[i].over(here);
    }
    return act;
}

void CandidateBox::draw(const Mtx& at, float alpha) {
    if (!lyt_) return;
    const Projection& p = s_.proj;
    window_.apply();
    for (const Anm& a : arrow_) a.play.apply();
    for (const Anm& a : toggle_) a.play.apply();
    button_.apply();
    for (const Anm& a : text_) a.play.apply();
    for (int i = 0; i < 2; i++) lyt_->at(kArrow[i]).show(bare_ || can_go(i ? 1 : -1));
    lyt_->at("P_OffBtn").show(!shown_on_);
    lyt_->at("P_OnBtn").show(shown_on_);
    Pane& words = lyt_->at("N_prdc_Texts");
    words.show(false);
    lyt_->draw(p, at, alpha);
    words.show(true);

    const float window = lyt_->at("W_predictWindow").vc[16] / 255;
    if (window <= 0 || words_.empty()) return;
    const Pane& area = lyt_->at("N_prdcTextArea");
    const Mtx w = lyt_->world("N_prdcTextArea", p, at);
    const int x0 = (int)(p.cx + w.m[0][3] * p.kx), x1 = (int)(p.cx + (w.m[0][3] + area.srt[Pane::W] * w.m[0][0]) * p.kx);
    gfx::scissor(x0, 0, x1 - x0, gfx::kH);
    const int lit = live_ >= 0 ? ((live_ - base_) % kPanes + kPanes) % kPanes : -1;
    Pane* one = lit >= 0 ? &lyt_->at(fmt("T_prdc_Text_%02d", lit)) : nullptr;
    const bool apart = one && !slide_ && one->vis;
    if (apart) one->show(false);
    lyt_->draw_only("N_prdc_Texts", p, at, alpha * window);
    if (apart) {                                      // the word pointed at swells out past the left end
        one->show(true);
        gfx::scissor(0, 0, x1, gfx::kH);
        lyt_->draw_only(one->name, p, at, alpha * window);
    }
    gfx::scissor_off();
}

}  // namespace mnw
