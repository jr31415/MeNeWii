#include "sign_window.h"

#include "keyboard_tables.h"

namespace mnw {

namespace {
constexpr int kSound = 3;                             // frames after a press until what follows it is heard
constexpr int kPages = 10;
}  // namespace

void SignWindow::load(const Arc& keyboard) {
    lyt_.reset(new Layout(keyboard, "fs_signWindow_a", s_.files.fonts));
    for (int i = 0; i < kKeys; i++) buttons_[i] = {fmt("P_SGNkey_%02d", i), fmt("B_SGNkey_%02d", i), {}};
    const char* const rest[] = {"close", "prev", "next"};
    for (int i = 0; i < 3; i++) buttons_[kClose + i] = {std::string("P_SGNkey_") + rest[i], std::string("B_SGNkey_") + rest[i], {}};
    lyt_->set_text("T_SGNkey_prev", "\u2190");
    lyt_->set_text("T_SGNkey_next", "\u2192");
}

void SignWindow::animate(int i, const char* which) {
    // There is one animation for the keys, and one for the three buttons under them.
    const char* model = i < kKeys ? "P_SGNkey_00" : "P_SGNkey_close";
    Button& b = buttons_[i];
    if (const Anim* a = lyt_->anim_as(std::string("fs_signWindow_a_SGN_") + which, {{model, b.pane}})) b.play.start(a, 0, (float)a->frames);
}

void SignWindow::window(const char* which) {
    if (const Anim* a = lyt_->anim(std::string("fs_signWindow_a_") + which)) play_.start(a, 0, (float)a->frames);
}

const char32_t* SignWindow::signs(int page) const { return page ? kSignRest[page - 1] : first_; }

void SignWindow::texts(int page, int group) {
    const char32_t* s = signs(page);
    for (int i = 0; i < kKeys; i++) {
        std::string one;
        put_utf8(one, (u32)s[i]);
        lyt_->set_text(fmt("T_SGNkey_%02d", group * kKeys + i), one);
    }
}

void SignWindow::open(const char32_t* first_page, const char* close) {
    if (!lyt_) return;
    first_ = first_page;
    lyt_->set_text("T_SGNkey_close", close);
    lyt_->set_text("T_SGN_pageNumber", fmt("%d/%d", page_ + 1, kPages));
    texts(page_, 0);
    texts(page_, 1);
    for (int i = 0; i < kButtons; i++) {
        buttons_[i].over = false;
        animate(i, "normal");
    }
    window("SGN_FADE-IN");
    phase_ = kComing;
    t_ = 0;
}

void SignWindow::turn(int by) {
    from_ = page_;
    page_ = (page_ + by + kPages) % kPages;
    forward_ = by > 0;
    lyt_->set_text("T_SGN_pageNumber", fmt("%d/%d", page_ + 1, kPages));
    phase_ = kSliding;
    t_ = 0;
}

u32 SignWindow::step(bool input) {
    if (phase_ == kAway) return 0;
    t_++;
    for (Button& b : buttons_) b.play.next();
    if (phase_ == kSliding) {
        if (t_ == kSound) s_.play("WIPL_SE_SK_PAGE_CHG");
        if (t_ == 1) {                                // the pages start at once, ahead of their sound
            texts(from_, 0);
            texts(page_, 1);
            window(forward_ ? "SGN_scroll_prev" : "SGN_scroll_next");         // the console's names are the other way round
        } else {
            play_.next();
            if (play_.done()) {                       // the new page is on the second set of keys: now on both
                texts(page_, 0);
                window("SGN_normal");
                phase_ = kUp;
            }
        }
        return 0;
    }
    play_.next();
    if (phase_ == kComing && t_ == kSound) s_.play("WIPL_SE_SYMBOL_PAGE_OPEN");
    if (phase_ == kComing && play_.done()) phase_ = kUp;
    else if (phase_ == kGoing && play_.done()) phase_ = kAway;
    if (phase_ != kUp || !input) return 0;

    bool under[kButtons] = {};
    for (const Pointer& p : s_.ptr) {
        if (!p.on) continue;
        for (int i = 0; i < kButtons; i++)
            if (lyt_->hit(buttons_[i].bound, p.x, p.y, s_.proj)) { under[i] = true; break; }
    }
    for (int i = 0; i < kButtons; i++) {
        Button& b = buttons_[i];
        if (under[i] == b.over) continue;
        b.over = under[i];
        if (b.over) {
            animate(i, "Focus-IN");
            lyt_->raise(b.pane);
            s_.play("WIPL_SE_CHAR_FOCUS");
        } else animate(i, "Focus-OUT");
    }
    for (const Pointer& p : s_.ptr) {
        if (!p.on || !(p.down & kA)) continue;
        for (int i = 0; i < kButtons; i++) {
            if (!lyt_->hit(buttons_[i].bound, p.x, p.y, s_.proj)) continue;
            animate(i, "Pushed");
            if (i < kKeys) return (u32)signs(page_)[i];
            if (i == kClose) {
                s_.play("WIPL_SE_CHAR_DECIDE");
                window("Scroll_FADE-OUT");
                phase_ = kGoing;
            } else {
                s_.play("WIPL_SE_BT_PUSH");
                turn(i == kNext ? 1 : -1);
            }
            return 0;
        }
    }
    return 0;
}

void SignWindow::draw(float alpha) {
    if (phase_ == kAway) return;
    play_.apply();
    for (Button& b : buttons_) b.play.apply();        // after the window's, which puts the first key at rest
    lyt_->draw(s_.proj, Mtx(), alpha);
}

}  // namespace mnw
