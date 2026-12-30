#include "game_settings.h"

#include <cmath>

namespace mnw {

namespace {
const char* const kWindow = "my_DialogWindow_a2";
constexpr int kComes = 12, kGoes = 8;                 // frames for the panel to come and to go
constexpr float kRise = 40;                           // how far below its place it starts, layout units
constexpr float kOpacity = 0.82f;                     // of the window: what is behind shows through
constexpr int kRows = 3;                              // options of a page
// The panel, in layout units: it leaves the channel's own two buttons showing under it.
constexpr float kWide = 416, kHigh = 304, kMiddle = 38;
constexpr float kTitleY = 163, kTopLine = 142, kBottomLine = -64, kBackY = -89;
constexpr float kRowY = 96, kRowStep = 44, kRowScale = 0.6f;
constexpr float kRight = 108;                         // the middle of the column of buttons at the right
constexpr u32 kLine = rgba(52, 190, 237);             // the blue of the buttons' rims

// The first letters of a text too long for its place, and three dots.
std::string shortened(const std::string& s, size_t most) {
    const std::vector<u32> letters = utf8_chars(s);
    if (letters.size() <= most) return s;
    std::string out;
    for (size_t k = 0; k + 2 < most; k++) put_utf8(out, letters[k]);
    return out + "...";
}
}  // namespace

GameSettings::GameSettings(Shared& s) : s_(s), lyt_(s.files.layout("dlgWdw"), kWindow, s.files.fonts) {
    const std::string n = kWindow;
    on_ = lyt_.anim(n + "_FocusBtn_on", "G_FocusBtnB");
    off_ = lyt_.anim(n + "_FocusBtn_off", "G_FocusBtnB");
    press_ = lyt_.anim(n + "_SelectBtn_Ac", "G_SelectBtnB");
    if (!on_ || !off_ || !press_) throw Error("the dialog window's animations are missing");
    for (const char* p : {"N_Base", "T_Dialog", "N_BtnB0", "N_BtnB", "B_BtnB", "T_BtnB"}) lyt_.at(p);
    // The window is nine pieces, three by three, the corners 16 by 32. Its pane is 512 by 384.
    for (int i = 0; i < 7; i++) {
        Pane& q = lyt_.at(fmt("Picture_%02d", i));
        if (i == 3) { q.srt[Pane::W] = kWide - 2; q.srt[Pane::H] = kHigh - 64; continue; }
        const int column = i < 3 ? i : i - 4;
        q.srt[Pane::X] = (column - 1) * (kWide / 2 - 8);
        q.srt[Pane::Y] = i < 3 ? kHigh / 2 - 32 : -(kHigh / 2 - 16);
        if (column == 1) q.srt[Pane::W] = kWide - 32;
    }
}

void GameSettings::open(const riiv::Disc& disc) {
    disc_ = disc;
    read_ = false;
    phase_ = kComing;
    t_ = 0;
    pressed_ = -1;
    show(kList);
}

void GameSettings::add(int id, float x, float y, float width, float scale, const std::string& label, float font) {
    Button b;
    b.id = id; b.x = x; b.y = y; b.width = width; b.scale = scale; b.label = label; b.font = font;
    buttons_.push_back(std::move(b));
}

void GameSettings::show(Page page) {
    page_ = page;
    buttons_.clear();
    pressed_ = -1;
    trouble_.clear();
    if (page == kList) {
        // Two to a row. More settings take the places after this one.
        add(kPatchesButton, -96, 100, 212, 0.9f, "Launch with\npatches", 27);
    } else {
        if (!read_) {                                 // once: what is picked stays picked while the panel is up
            read_ = true;
            at_ = 0;
            mods_ = riiv::Mods();
            if (Volume* card = s_.open_volume ? s_.open_volume(0) : nullptr) mods_ = riiv::read(*card, disc_);
            // A section to a page, and as many pages as its options need.
            pages_.clear();
            for (int i = 0; i < (int)mods_.sections.size(); i++)
                for (int at = 0; at < (int)mods_.sections[i].options.size(); at += kRows) pages_.push_back({i, at});
        }
        if (!pages_.empty()) {
            const riiv::Section& section = mods_.sections[pages_[at_].first];
            const int from = pages_[at_].second;
            for (int i = from; i < (int)section.options.size() && i < from + kRows; i++)
                add(kOption + i, kRight, kRowY - (i - from) * kRowStep, 190, kRowScale, choice(section.options[i]), 34);
            if (pages_.size() > 1) {
                add(kPrevious, -185, kRowY - kRowStep, 62, kRowScale, "<", 38);
                add(kNextPage, 185, kRowY - kRowStep, 62, kRowScale, ">", 38);
            }
            add(kLaunchButton, kRight, -38, 190, kRowScale, "Launch", 36);
        }
    }
    add(kBack, kRight, kBackY, 190, kRowScale, "Back", 36);
}

std::string GameSettings::choice(const riiv::Option& o) const {
    if (!o.chosen) return "No";
    return o.choices.size() == 1 ? "Yes" : shortened(o.choices[o.chosen - 1], 11);
}

// The layout has one button to each side. The right-hand one is put where each of ours goes, its
// middle piece and what lies over it made as wide as that one is.
Mtx GameSettings::place(const Button& b) {
    off_->apply((float)(off_->frames - 1));           // as it is with no pointer on it
    lyt_.at("N_BtnB_Ac").alpha(0);
    b.focus.apply();
    b.press.apply();
    for (const char* name : {"N_BtnB0", "N_BtnB"}) { Pane& p = lyt_.at(name); p.srt[Pane::X] = p.srt[Pane::Y] = 0; }
    const float middle = std::max(b.width - 64, 2.0f);
    for (const char* kind : {"BtnB%d", "BtnB%d_Shade", "BtnB_Ac%d"})
        for (int piece = 0; piece < 3; piece++)
            if (Pane* p = lyt_.pane(fmt(kind, piece))) {
                if (piece == 1) p->srt[Pane::W] = middle;
                else p->srt[Pane::X] = (piece ? 1 : -1) * middle / 2;
            }
    lyt_.at("T_BtnB").srt[Pane::W] = b.width - 16;
    lyt_.at("B_BtnB").srt[Pane::W] = b.width + 6;
    return Mtx::translate(b.x * s_.proj.adjust(), b.y - kRise * (1 - shown())) * Mtx::scale(b.scale, b.scale);
}

float GameSettings::shown() const {
    float t = 1;
    if (phase_ == kComing) t = clamp01((t_ + between_frames) / kComes);
    else if (phase_ == kGoing) t = clamp01(1 - (t_ + between_frames) / kGoes);
    else if (phase_ == kAway) t = 0;
    return t * (2 - t);
}

void GameSettings::turn(int by) {
    if (page_ != kPatches || pages_.size() < 2) return;
    const int n = (int)pages_.size();
    at_ = (at_ + by + n) % n;
    s_.play("WIPL_SE_DECIDE");
    show(kPatches);
}

void GameSettings::chosen(int id) {
    if (id == kPatchesButton) show(kPatches);
    else if (id == kBack) {
        if (page_ == kPatches) show(kList);
        else { phase_ = kGoing; t_ = 0; leaving_ = kClosed; }
    } else if (id == kPrevious) turn(-1);
    else if (id == kNextPage) turn(1);
    else if (id == kLaunchButton) {
        // The launch reads the choices from the card.
        if (!s_.card_store || !riiv::save(*s_.card_store, disc_, mods_)) { trouble_ = "The choices could not be\nsaved to the SD card."; return; }
        phase_ = kGoing;
        t_ = 0;
        leaving_ = kLaunch;
    } else {
        riiv::Option& o = mods_.sections[pages_[at_].first].options[id - kOption];
        o.chosen = (o.chosen + 1) % ((int)o.choices.size() + 1);
        for (Button& b : buttons_) if (b.id == id) b.label = choice(o);
    }
}

GameSettings::Event GameSettings::step() {
    if (phase_ == kAway) return kNone;
    t_++;
    for (Button& b : buttons_) { b.focus.next(); b.press.next(); }
    if (phase_ == kComing) { if (t_ >= kComes) phase_ = kUp; return kNone; }
    if (phase_ == kGoing) {
        if (t_ < kGoes) return kNone;
        phase_ = kAway;
        return leaving_;
    }
    if (phase_ == kPressed) {                         // with the flash's last frame
        for (Button& b : buttons_)
            if (b.id == pressed_ && b.press.at >= b.press.to) {
                const bool was_over = b.over;
                const int id = b.id;
                phase_ = kUp;
                b.press = Play();
                b.over = was_over;
                chosen(id);
                break;                                // the page may have been made anew
            }
        return kNone;
    }
    if (s_.down() & kB) { s_.play("WIPL_SE_CANCEL"); chosen(kBack); return kNone; }
    if (s_.down() & (kPrev | kLeftKey)) { turn(-1); return kNone; }
    if (s_.down() & (kNext | kRightKey)) { turn(1); return kNone; }
    for (Button& b : buttons_) {
        const Mtx at = place(b);
        auto on = [&](const Pointer& p) { return lyt_.hit("B_BtnB", p.x, p.y, s_.proj, at); };
        const bool over = s_.any(on);
        if (over != b.over) {
            b.over = over;
            b.focus.once(over ? on_ : off_);
            if (over) s_.hover("WIPL_SE_BT_TARGETTING", on);
        }
        if (s_.pressed(kA, on)) {
            b.press.once(press_);
            pressed_ = b.id;
            phase_ = kPressed;
            s_.play(b.id == kBack ? "WIPL_SE_CANCEL" : "WIPL_SE_DECIDE");
            break;
        }
    }
    return kNone;
}

void GameSettings::write(const std::string& text, float x, float y, float height, int column, float alpha, float rise) {
    Pane& q = lyt_.at("T_Dialog");
    lyt_.set_text("T_Dialog", text);
    q.fh = height;
    q.fw = height * 27.2f / 31.45f;                   // the window's own proportions
    q.align = (u8)(3 + column);
    q.srt[Pane::X] = q.srt[Pane::Y] = 0;
    const float from_edge = (column - 1) * q.srt[Pane::W] / 2;
    lyt_.draw_only("T_Dialog", s_.proj, Mtx::translate((x - from_edge) * s_.proj.adjust(), y - rise), alpha);
}

void GameSettings::line(float y, float alpha, float rise) const {
    const Projection& p = s_.proj;
    const float w = (kWide - 28) * p.adjust() * p.kx;
    gfx::fill(p.cx - w / 2, p.cy - (y - rise) * p.ky - 1, w, 2, fade(kLine, alpha));
}

void GameSettings::draw() {
    if (phase_ == kAway) return;
    const float alpha = shown(), rise = kRise * (1 - alpha);
    lyt_.draw_only("N_Base", s_.proj, Mtx::translate(0, kMiddle - rise), alpha * kOpacity);
    write(page_ == kList ? "Settings" : "Launch with patches", 0, kTitleY, 28, 1, alpha, rise);
    line(kTopLine, alpha, rise);
    line(kBottomLine, alpha, rise);
    if (page_ == kPatches) {
        if (pages_.empty())
            write(mods_.unread ? "The mods' XML files could not be read." : "There are no patches for this game\non the SD card.", 0, 48, 22, 1, alpha, rise);
        else {
            const riiv::Section& section = mods_.sections[pages_[at_].first];
            const int from = pages_[at_].second;
            write(shortened(section.name, 20), -160, 123, 21, 0, alpha, rise);
            write(fmt("Page %d/%d", at_ + 1, (int)pages_.size()), 160, 123, 21, 2, alpha, rise);
            for (int i = from; i < (int)section.options.size() && i < from + kRows; i++)
                write(shortened(section.options[i].name, 19), -158, kRowY - (i - from) * kRowStep, 24, 0, alpha, rise);
        }
        if (!trouble_.empty()) write(trouble_, -188, -38, 17, 0, alpha, rise);
    }
    for (Button& b : buttons_) {
        const Mtx place_at = place(b);
        Pane& label = lyt_.at("T_BtnB");
        lyt_.set_text("T_BtnB", b.label);
        label.fh = b.font;
        label.fw = b.font * 27.2f / 31.45f;
        label.line_space = 2;                          // a label of two lines keeps them apart
        lyt_.draw_only("N_BtnB0", s_.proj, place_at, alpha);
    }
}

}  // namespace mnw
