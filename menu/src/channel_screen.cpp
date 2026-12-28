#include "channel_screen.h"

#include <cmath>

namespace mnw {

namespace {
const char* const kScreen = "my_ChTop_a";
constexpr int kZoom = 28;                             // frames the camera is on its way
constexpr float kNear = 1 - 1 / 4.75f;                // how far in it goes: there a 128 x 96 tile is the whole picture
constexpr int kZoomFrom = 7, kSelectAt = 10;          // frames after pressing a tile
constexpr int kDiscFrom = 4;                          // the Disc Channel reads nothing, and sets off and is chosen sooner
constexpr int kSoundAge = 2;                          // frames after arriving until the channel is heard
constexpr int kSwitchAfter = 10;                      // frames after choosing an arrow until the other channel shows
constexpr float kVoice = 0.9f;                        // the volume of a channel's sound
constexpr float kWideTile = 170.0f * 608 / 832 / 128; // on a 16:9 TV: how wide a tile's picture is, of the 4:3 one

float smooth(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }

Wave parse_sound(View d) {
    if (d.tag(0, "BNS ")) return parse_bns(d);
    if (d.tag(0, "RIFF")) return parse_wav(d);
    if (d.tag(0, "FORM")) return parse_aiff(d);
    throw Error("unknown kind of sound");
}
}  // namespace

ChannelScreen::ChannelScreen(Shared& s, MainScreen& main, int& music)
    : s_(s), main_(main), music_(music), lyt_(s.files.layout("chanTtl"), kScreen, s.files.fonts), disc_(s), picture_(gfx::tex_target(gfx::kW, gfx::kH)) {
    lyt_.set_text("T_BtnA", s.files.text(16));
    lyt_.set_text("T_BtnB", s.files.text(2));
    lyt_.at("Change").show(false);                    // the noise between channels
    lyt_.at("N_Fre").show(!s.proj.wide); lyt_.at("Picture_00").show(s.proj.wide);             // the rounded edges, one kind for each shape of TV
    auto button = [&](const char* hit, const char* group, const char* selected) {
        const std::string n = kScreen;
        return Button{hit, lyt_.anim(n + "_FocusBtn_on", group), lyt_.anim(n + "_FocusBtnA_off", group), lyt_.anim(n + "_SelectBtn_Ac", selected), Play(), Play(), false};
    };
    btn_[0] = button("B_BtnA", "G_FocusBtnA", "G_SelectBtnA");
    btn_[1] = button("B_BtnB", "G_FocusBtnB", "G_SelectBtnB");
    grey_ = lyt_.anim(std::string(kScreen) + "_OffBtn", "G_OnOffBtnB");
    usable_ = lyt_.anim(std::string(kScreen) + "_OnBtn", "G_OnOffBtnB");
}

// Reading a channel's banner and sound takes the console a moment. The disc drive's screen is at hand.
std::shared_ptr<ChannelScreen::Parts> ChannelScreen::read(const Slot& what) {
    std::shared_ptr<Parts> p = std::make_shared<Parts>();
    if (what.kind == Slot::kDisc) { p->disc = true; p->done = true; return p; }
    Shared* s = &s_;
    const Channel c = *what.ch;
    s_.background([s, c, p] {
        try { if (c.banner.len) p->banner = std::make_shared<Picture>(std::make_shared<Archive>(load_part(s->nand, c, c.banner)), "banner", s->set.language, s->files.fonts); }
        catch (const std::exception&) {}              // the channel can still be started
        try { if (c.sound.len) { const Bytes b = load_part(s->nand, c, c.sound); p->sound = std::make_shared<Wave>(parse_sound(View(b))); } }
        catch (const std::exception&) {}
        p->done = true;
    });
    return p;
}

void ChannelScreen::show(std::shared_ptr<Parts> parts, const Slot& what) {
    parts_ = std::move(parts);
    title_ = what.ch ? what.ch->id : 0;
    (parts_->disc ? grey_ : usable_)->apply(10);      // there is nothing to start without a disc
}

void ChannelScreen::open(const Slot& what, int slot) {
    slot_ = slot;
    state_ = kOpening;
    t_ = 0; from_ = age_ = -1; voice_ = 0;
    changed_ = false;
    fade_ = Fade();
    for (Button& b : btn_) { b.over = false; b.focus = Play(); b.press = Play(); b.select->apply(20); b.off->apply(8); }
    show(read(what), what);                           // the camera waits for it
    next_.reset();

    main_.leave();
    s_.play("WIPL_SE_BT_PUSH");
    if (Sounds* a = s_.sounds) a->stop(music_, 5);
}

void ChannelScreen::change(const Slot& what, int slot) {
    to_ = what;
    slot_ = slot;
    next_ = read(what);
    wait_ = 0;
}

void ChannelScreen::close() {
    state_ = kClosing;
    t_ = 0;
    if (Sounds* a = s_.sounds) a->stop(voice_, 5);
}

void ChannelScreen::start_channel() {
    state_ = kStarting;
    t_ = 0;
    s_.play("WIPL_SE_DECIDE");
    btn_[1].focus = Play();                           // the pointer is taken away: nothing holds the button up any more
}

float ChannelScreen::zoom(int t) const {
    if (state_ == kOpening) return from_ < 0 ? 0 : smooth((float)(t - from_) / kZoom);
    if (state_ == kClosing) return smooth((float)(kZoom + 1 - t) / kZoom);             // the way out sets off a frame later
    return 1;
}

Mtx ChannelScreen::camera(float e) const {
    const float s = 1 / (1 - kNear * e);
    const Mtx at = main_.tile_at(slot_);
    const float tx = at.m[0][3], ty = at.m[1][3];
    return Mtx::scale(s, s) * Mtx::translate(-tx * e, -ty * e);
}

void ChannelScreen::buttons() {
    if (next_ || (changed_ && age_ <= kSwitchSoundAge)) return;   // nothing answers until a frame after the new channel is heard
    for (Button& b : btn_) {
        const bool greyed = &b == &btn_[1] && parts_->disc;                // does not answer the pointer
        const bool over = !greyed && s_.any([&](const Pointer& p) { return lyt_.hit(b.hit, p.x, p.y, s_.proj); });
        if (over == b.over) continue;
        b.over = over;
        if (over) { b.focus.start(b.on, 0, 5); s_.play("WIPL_SE_BT_TARGETTING"); }
        else b.focus.start(b.off, 0, 8);
    }
    auto on = [&](const Button& b) { return [this, &b](const Pointer& p) { return lyt_.hit(b.hit, p.x, p.y, s_.proj); }; };
    if (s_.pressed(kA, on(btn_[0]))) close();
    else if (s_.pressed(kA, on(btn_[1]))) {
        if (parts_->disc) s_.play("WIPL_SE_GRAY_BUTTON");      // greyed out: it only says so
        else start_channel();
    }
}

ChannelScreen::Event ChannelScreen::step() {
    if (state_ == kOff) return kNone;
    t_++;
    for (Play* p : {&btn_[0].focus, &btn_[0].press, &btn_[1].focus, &btn_[1].press}) p->next();
    if (age_ >= 0) age_++;
    Sounds* a = s_.sounds;

    if (state_ == kOpening) {
        if (t_ == (parts_->disc ? kDiscFrom : kSelectAt)) s_.play("WIPL_SE_CH_SELECT");
        if (from_ < 0 && t_ >= (parts_->disc ? kDiscFrom : kZoomFrom) && parts_->done) from_ = t_;
        if (from_ >= 0 && t_ - from_ == kZoom + 1) {  // arrived: the banner begins and the arrows come in
            state_ = kShown;
            age_ = 0;
            main_.show_arrows(true, true);
        }
    }
    if (next_ && ++wait_ >= kSwitchAfter && next_->done) {      // a straight cut: the new banner begins, the old sound ends
        show(std::move(next_), to_);
        next_.reset();
        age_ = 0;
        changed_ = true;
        if (a) a->stop(voice_, 1);
        voice_ = 0;
    }
    if (age_ == (changed_ ? kSwitchSoundAge : parts_->disc ? 0 : kSoundAge)) {
        if (parts_->disc) voice_ = s_.play("WIPL_ME_NO_DISC_BANNER");
        else if (a && parts_->sound) voice_ = a->play(parts_->sound, kVoice);
    }

    // The pressed button begins to flash in the frame after the press.
    if (t_ == 1 && (state_ == kClosing || state_ == kStarting)) { Button& b = btn_[state_ == kStarting]; b.press.start(b.select); }

    if (state_ == kShown) buttons();
    else if (state_ == kClosing) {
        if (t_ == 2) {
            s_.play("WIPL_SE_BT_PUSH"); s_.play("WIPL_SE_CH_UNSELECT");
            main_.show_arrows(false, false);
        }
        if (t_ == kZoom + 2) {                        // back at the menu
            state_ = kOff;
            main_.come_back();
            if (a) music_ = a->play("WIPL_BGM_MENU");
            parts_.reset();
            return kClosed;
        }
    } else if (state_ == kStarting) {
        if (t_ == 21) { btn_[1].focus.start(btn_[1].off, 0, 8); }
        if (t_ == 104) { fade_.out(20); if (a) a->stop(voice_, 20); }
        else fade_.step();
        if (t_ == 127) return kStart;
    }
    return kNone;
}

void ChannelScreen::screen() {
    if (parts_ && parts_->disc) disc_.draw(s_.proj, age_);
    else if (parts_ && parts_->done && parts_->banner) {
        parts_->banner->seek((float)std::max(age_, 0));
        parts_->banner->draw(s_.proj, Mtx(), 1);
    }
    for (Button& b : btn_) { b.focus.apply(); if (!b.press.done()) b.press.apply(); }      // a press outranks hovering
    lyt_.draw(s_.proj, Mtx(), 1);
}

void ChannelScreen::draw() {
    const Projection& p = s_.proj;
    if (state_ == kShown || state_ == kStarting || (state_ == kClosing && !t_)) screen();
    else {                                            // the camera is moving, or about to
        const float e = zoom(t_);
        if (e > 0) {                                  // the channel's screen goes into a picture first
            gfx::target_begin(gfx::kW, gfx::kH, 0xFF);
            screen();
            gfx::target_end(*picture_);
            gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0));
        }
        // The menu, seen by a camera on its way into the tile, dims. The bar under the grid is a frame behind.
        main_.draw(camera(e), camera(zoom(t_ - 1)), false);
        gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0, (int)(255 * e + 0.5f)));
        if (e > 0) {
            // The picture lies over the tile and grows with it, fading in: u of the way from the tile's
            // rectangle to the whole screen. On a 16:9 TV that rectangle is a little narrower. It is drawn
            // over the whole screen: its black border, repeated outward, dims the menu a second time.
            const float s = 1 / (1 - kNear * e), u = e * s / 4.75f;
            const float sx = s / 4.75f * (p.wide ? kWideTile + (1 - kWideTile) * u : 1), sy = s / 4.75f;
            const Mtx at = main_.tile_at(slot_);
            const float cx = p.cx + at.m[0][3] * (1 - u) * p.kx, cy = p.cy - at.m[1][3] * (1 - u) * p.ky;
            const float w = 608 * sx * p.kx, h = 456 * sy * p.ky, x = cx - w / 2, y = cy - h / 2;
            const float uv[4] = {-x / w, -y / h, (gfx::kW - x) / w, (gfx::kH - y) / h};
            gfx::image(*picture_, 0, 0, gfx::kW, gfx::kH, rgba(255, 255, 255, (int)(255 * e + 0.5f)), uv);
        }
    }
    main_.draw_arrows();
    fade_.draw();
}

}  // namespace mnw
