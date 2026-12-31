#include "channel_screen.h"

#include <cmath>

#include "backups.h"
#include "board_store.h"
#include "channel_art.h"
#include "channel_notice.h"
#include "parental.h"

namespace mnw {

namespace {
const char* const kScreen = "my_ChTop_a";
constexpr int kZoom = 28;                             // frames the camera is on its way
constexpr float kNear = 1 - 1 / 4.75f;                // how far in it goes: there a 128 x 96 tile is the whole picture
constexpr int kZoomFrom = 7, kSelectAt = 10;          // frames after pressing a tile
constexpr int kDiscFrom = 4, kGameCubeFrom = 6;       // the Disc Channel reads nothing, and sets off and is chosen sooner
constexpr int kGameSelect = 6;                        // ... chosen a little later when there is a disc
constexpr int kSoundAge = 2;                          // frames after arriving until the channel is heard
constexpr int kSwitchAfter = 10;                      // frames after choosing an arrow until the other channel shows
constexpr float kVoice = 0.9f;                        // the volume of a channel's sound
constexpr float kWideTile = 170.0f * 608 / 832 / 128; // on a 16:9 TV: how wide a tile's picture is, of the 4:3 one

float smooth(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }

constexpr int kGearSize = 56;                         // of the settings button's picture
constexpr float kGearX = 576, kGearY = 56;            // its middle on the screen

// A round button in the menu's manner with a cogwheel on it, drawn here: the console has no such picture.
Tex gear_picture() {
    Bytes texels((size_t)kGearSize * kGearSize * 4);
    for (int y = 0; y < kGearSize; y++)
        for (int x = 0; x < kGearSize; x++) {
            float sum[4] = {};
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    const float dx = x + (sx + 0.5f) / 4 - kGearSize / 2, dy = y + (sy + 0.5f) / 4 - kGearSize / 2, r = std::sqrt(dx * dx + dy * dy);
                    if (r > 27) continue;
                    float c[3];
                    if (r > 23.5f) { c[0] = 52; c[1] = 190; c[2] = 237; }             // the blue rim
                    else { const float g = 250 - (dy + 24) * 0.7f; c[0] = c[1] = c[2] = g; }
                    const float tooth = std::cos(8 * std::atan2(dy, dx)) > 0.2f ? 16.0f : 12.5f;
                    if (r < tooth && r > 5.5f) { c[0] = 105; c[1] = 110; c[2] = 115; }
                    for (int k = 0; k < 3; k++) sum[k] += c[k];
                    sum[3] += 1;
                }
            // As the graphics chip keeps such a picture: squares of 4 by 4, their alpha and red first.
            const size_t at = (size_t)((y / 4) * (kGearSize / 4) + x / 4) * 64 + (size_t)((y % 4) * 4 + x % 4) * 2;
            const float n = std::max(sum[3], 1.0f);
            texels[at] = (u8)(sum[3] * 255 / 16 + 0.5f);
            texels[at + 1] = (u8)(sum[0] / n);
            texels[at + 32] = (u8)(sum[1] / n);
            texels[at + 33] = (u8)(sum[2] / n);
        }
    return gfx::tex_native(6, kGearSize, kGearSize, View(texels));
}

Wave parse_sound(View d) {
    if (d.tag(0, "BNS ")) return parse_bns(d);
    if (d.tag(0, "RIFF")) return parse_wav(d);
    if (d.tag(0, "FORM")) return parse_aiff(d);
    throw Error("unknown kind of sound");
}
}  // namespace

ChannelScreen::ChannelScreen(Shared& s, MainScreen& main, int& music)
    : s_(s), main_(main), music_(music), lyt_(s.files.layout("chanTtl"), kScreen, s.files.fonts), gate_(s), disc_(s), picture_(gfx::tex_target(gfx::kW, gfx::kH)), gear_(gear_picture()) {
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

ChannelScreen::~ChannelScreen() = default;

// Reading a channel's banner and sound takes the console a moment; so does a disc's. The drive's own screens are at hand.
std::shared_ptr<ChannelScreen::Parts> ChannelScreen::read(const Slot& what) {
    std::shared_ptr<Parts> p = std::make_shared<Parts>();
    if (what.kind == Slot::kDisc) {
        p->disc = what.disc == DiscInfo::kWii && !what.ch ? DiscInfo::kEmpty : what.disc;
        if (p->own()) { p->done = true; return p; }
    }
    Shared* s = &s_;
    const Channel c = *what.ch;
    p->dead = !c.startable;
    p->gamecube = !c.key.compare(0, 3, "gc:");
    const bool app = !c.key.compare(0, 4, "app:");
    if (!c.key.compare(0, 5, "game:") && c.startable) p->game = c.key.substr(5);
    p->id = c.id;
    p->ratings = c.ratings;
    // Universal time, since 2000, for what the Forecast and News Channels have downloaded; failing
    // the console's, the clock's own will have to do.
    const std::uint64_t unix = s_.universal_time ? s_.universal_time() : 0;
    const u32 minutes = unix > 946684800 ? (u32)((unix - 946684800) / 60) : seconds_since_2000(s_.clock) / 60;
    s_.background([s, c, p, minutes, app] {
        try { if (c.banner.len) p->banner = std::make_shared<Picture>(std::make_shared<Archive>(load_part(s->nand, c, c.banner)), "banner", s->set.language, s->files.fonts);
              if (p->banner) { fit_language(*p->banner, c, s->set.language); dress_made(*s, *p->banner, c, true); } }
        catch (const std::exception&) {}              // the channel can still be started
        try {
            const int text = p->banner ? channel_notice(s->nand, c.id, s->set.language, minutes) : -1;
            if (text >= 0) show_notice(*p->banner, c.id, text);
        } catch (const std::exception&) {}            // a file of the channel's that makes no sense
        try {
            const Bytes b = c.sound.len ? load_part(s->nand, c, c.sound) : app ? stub_jingle(s->nand) : Bytes();
            if (!b.empty()) {
                p->sound = std::make_shared<Wave>(parse_sound(View(b)));
                // The Wii Menu plays a BNS with one channel at full volume on both sides, not shared between them.
                if (View(b).tag(0, "BNS ") && p->sound->ch.size() == 1) p->loudness = std::sqrt(2.0f);
            }
        } catch (const std::exception&) {}
        p->done = true;
    });
    return p;
}

void ChannelScreen::show(std::shared_ptr<Parts> parts, const Slot& what) {
    parts_ = std::move(parts);
    coming_.reset();
    turn_ = how_ = -1;
    watched_ = false;
    button_turn_ = nullptr;
    title_ = what.ch ? what.ch->id : 0;
    (parts_->greyed() ? grey_ : usable_)->apply(10);
}

void ChannelScreen::open(const Slot& what, int slot, bool instant) {
    instant_ = instant;
    slot_ = slot;
    state_ = kOpening;
    t_ = 0; from_ = age_ = -1; voice_ = 0;
    changed_ = false;
    waiting_ = false;
    gear_over_ = riivolution_ = false;
    if (settings_) settings_->drop();
    fade_ = Fade();
    for (Button& b : btn_) { b.over = false; b.focus = Play(); b.press = Play(); b.select->apply(20); b.off->apply(8); }
    show(read(what), what);                           // the camera waits for it
    next_.reset();

    main_.leave();
    if (!instant) s_.play("WIPL_SE_BT_PUSH");
    if (Sounds* a = s_.sounds) a->stop(music_, 5);
}

void ChannelScreen::change(const Slot& what, int slot) {
    to_ = what;
    slot_ = slot;
    next_ = read(what);
    wait_ = 0;
}

// A disc is put in or taken out with the Disc Channel open. A game's screen washes out to the empty
// drive's, and the question mark gives way to the discs, as on the console. No recording of a disc
// being put in could be made: the layout's animations for that are used as they join up, the discs
// spinning up, looping while the drive reads, then showing what it found.
void ChannelScreen::disc_reading() {
    if (state_ != kShown || turn_ >= 0 || !parts_ || parts_->disc != DiscInfo::kEmpty) return;
    how_ = DiscScreen::kSpinning;
    turn_ = 0;
    if (Sounds* a = s_.sounds) a->stop(voice_, 20);
    voice_ = 0;
}

void ChannelScreen::disc_changed(const Slot& what) {
    if (state_ == kOpening || state_ == kAsking || state_ == kSettings) { drive_ = what; waiting_ = true; return; }
    if (state_ != kShown) return;
    const bool spinning = how_ == DiscScreen::kSpinning;
    if (spinning && what.disc == DiscInfo::kEmpty) {      // taken out again while being read
        how_ = turn_ = -1;
        waiting_ = false;
        age_ = 0;
        return;
    }
    if (parts_->disc == DiscInfo::kEmpty && !coming_ && what.disc != DiscInfo::kEmpty && !(spinning && DiscScreen::turn_round(turn_ - 1))) {
        disc_reading();                                   // what it is is shown once the discs have come round
        drive_ = what;
        waiting_ = true;
        return;
    }
    std::shared_ptr<Parts> to = read(what);
    const std::shared_ptr<Parts>& was = coming_ ? coming_ : parts_;
    const int from = was->own() ? was->disc : DiscInfo::kWii, now = to->own() ? to->disc : DiscInfo::kWii;
    if (from == now && now != DiscInfo::kWii) return;
    if (Sounds* a = s_.sounds) a->stop(voice_, 20);
    voice_ = 0;
    const bool greyed = was->greyed();
    button_turn_ = greyed == to->greyed() ? nullptr : to->greyed() ? grey_ : usable_;
    changed_ = watched_ = false;
    turn_ = 0;
    how_ = -1;
    title_ = what.ch ? what.ch->id : 0;
    if (now == DiscInfo::kEmpty && from != DiscInfo::kUnreadable) {          // the old screen stays under the new one
        how_ = DiscScreen::kEmptied;
        coming_ = std::move(to);
        return;
    }
    coming_.reset();
    parts_ = std::move(to);
    age_ = -1;
    if (now == DiscInfo::kEmpty) how_ = DiscScreen::kFromUnknown;
    else if (now != DiscInfo::kUnreadable) how_ = DiscScreen::kInserted;
    else { watched_ = true; age_ = DiscScreen::lost_age(); }              // the spinning discs run down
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

// The console's settings are read at the press: they may have changed since the menu started.
bool ChannelScreen::guard(const Parts& parts) {
    if (parts.disc == DiscInfo::kGameCube) return false;            // those are not rated
    Parental p;
    p.load(Sysconf(s_.nand));
    if (p.pin.size() != Parental::kPinDigits || !p.blocks(parts.ratings.data(), parts.id)) return false;
    if (!gate_.open(p.pin)) return false;
    state_ = kAsking;
    t_ = 0;
    s_.play("WIPL_SE_DECIDE");
    btn_[1].focus = Play();
    main_.show_arrows(false, false);
    return true;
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

bool ChannelScreen::has_settings() const {
    // A GameCube disc's settings are its copying alone.
    return parts_ && (parts_->disc == DiscInfo::kWii || (parts_->disc == DiscInfo::kGameCube && s_.dumps) || !parts_->game.empty()) && turn_ < 0 && !coming_ && !next_ && age_ >= 0;
}

Mtx ChannelScreen::settings_place() const {
    const float k = gear_over_ ? 1.12f : 1;
    return Mtx::translate(kGearX, kGearY) * Mtx::scale(k * (s_.proj.wide ? s_.proj.adjust() : 1), k);
}

bool ChannelScreen::on_settings(const Pointer& p) const {
    const float w = (s_.proj.wide ? s_.proj.adjust() : 1) * 30, dx = (p.x - kGearX) / w, dy = (p.y - kGearY) / 30;
    return dx * dx + dy * dy <= 1;
}

void ChannelScreen::draw_settings() {
    if (!has_settings() || (state_ != kShown && state_ != kSettings)) return;
    const Mtx m = settings_place();
    const float w = kGearSize * m.m[0][0], h = kGearSize * m.m[1][1];
    gfx::image(*gear_, m.m[0][3] - w / 2, m.m[1][3] - h / 2, w, h, rgba(255, 255, 255, (int)(255 * clamp01(age_ / 15.0f))));
}

void ChannelScreen::settings_done() {
    state_ = kShown;
    main_.show_arrows(true, true);
    gear_over_ = false;
    if (waiting_) { waiting_ = false; disc_changed(drive_); }
}

// The disc whose mods are meant: the one in the drive, or a backup's, whose first bytes say which.
riiv::Disc ChannelScreen::modded() const {
    if (!parts_ || parts_->game.empty()) return {s_.disc.id, s_.disc.number, s_.disc.version};
    riiv::Disc disc{parts_->game, 0, 0};
    u8 head[8];
    for (const Library::Added& a : s_.library.added()) {
        if (a.key != "game:" + parts_->game) continue;
        Volume* v = s_.open_volume ? s_.open_volume(a.volume) : nullptr;
        if (v && disc_header(*v, a.path, head)) { disc.number = head[6]; disc.version = head[7]; }
    }
    return disc;
}

void ChannelScreen::open_settings() {
    try {
        if (!settings_) settings_.reset(new GameSettings(s_));
    } catch (const Error&) { return; }                // the console's files lack the window
    const bool drive = !parts_ || parts_->game.empty();
    settings_->open(modded(), !drive || s_.disc.state == DiscInfo::kWii, drive);
    state_ = kSettings;
    s_.play("WIPL_SE_INFO_WINDOW");
    main_.show_arrows(false, false);
}

// The channel's screen into a picture, and that at half the size, then smeared: the blur behind the panel.
void ChannelScreen::blur() {
    if (!small_[0])
        for (Tex& t : small_) t = gfx::tex_target(gfx::kW / 2, gfx::kH / 2);
    gfx::target_begin(gfx::kW, gfx::kH, 0xFF);
    screen();
    draw_settings();
    gfx::target_end(*picture_);
    auto shrink = [](const Texture& from, Texture& to) {
        gfx::target_begin(to.w, to.h, 0xFF);
        gfx::image(from, 0, 0, (float)to.w, (float)to.h);
        gfx::target_end(to);
    };
    shrink(*picture_, *small_[0]);
    // Each pass the average of four copies of the picture, a little apart.
    int from = 0;
    for (const float apart : {1.0f, 0.5f}) {
        const int to = 1 - from;
        gfx::target_begin(small_[to]->w, small_[to]->h, 0xFF);
        for (int i = 0; i < 4; i++) {
            const float dx = (i & 1 ? apart : -apart) / small_[from]->w, dy = (i & 2 ? apart : -apart) / small_[from]->h;
            const float uv[4] = {dx, dy, 1 + dx, 1 + dy};
            gfx::image(*small_[from], 0, 0, (float)small_[to]->w, (float)small_[to]->h, rgba(255, 255, 255, 255 / (i + 1)), uv);
        }
        gfx::target_end(*small_[to]);
        from = to;
    }
    blurred_ = from;
}

void ChannelScreen::buttons() {
    if (next_ || (changed_ && age_ <= kSwitchSoundAge)) return;   // nothing answers until a frame after the new channel is heard
    for (Button& b : btn_) {
        const bool greyed = &b == &btn_[1] && (coming_ ? coming_ : parts_)->greyed();   // does not answer the pointer
        const bool over = !greyed && s_.any([&](const Pointer& p) { return lyt_.hit(b.hit, p.x, p.y, s_.proj); });
        if (over == b.over) continue;
        b.over = over;
        if (over) { b.focus.start(b.on, 0, 5); s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return lyt_.hit(b.hit, p.x, p.y, s_.proj); }); }
        else b.focus.start(b.off, 0, 8);
    }
    const bool gear = has_settings() && s_.any([&](const Pointer& p) { return on_settings(p); });
    if (gear && !gear_over_) s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return on_settings(p); });
    gear_over_ = gear;
    if (gear && s_.pressed(kA, [&](const Pointer& p) { return on_settings(p); })) {
        s_.play("WIPL_SE_DECIDE");
        open_settings();
        return;
    }
    auto on = [&](const Button& b) { return [this, &b](const Pointer& p) { return lyt_.hit(b.hit, p.x, p.y, s_.proj); }; };
    if (s_.pressed(kA, on(btn_[0]))) close();
    else if (s_.pressed(kA, on(btn_[1]))) {
        if ((coming_ ? coming_ : parts_)->greyed()) s_.play("WIPL_SE_GRAY_BUTTON");  // greyed out: it only says so
        else if (!guard(*(coming_ ? coming_ : parts_))) start_channel();
    }
}

ChannelScreen::Event ChannelScreen::step() {
    if (state_ == kOff) return kNone;
    t_++;
    for (Play* p : {&btn_[0].focus, &btn_[0].press, &btn_[1].focus, &btn_[1].press}) p->next();
    if (age_ >= 0) age_++;
    Sounds* a = s_.sounds;

    if (state_ == kOpening && instant_) {
        if (parts_->done) {
            state_ = kShown;
            age_ = 0;
            instant_ = false;
            main_.show_arrows(true, true);
        }
    }
    else if (state_ == kOpening) {
        const bool disc = parts_->disc >= 0;
        if (t_ == (!disc ? kSelectAt : parts_->greyed() ? kDiscFrom : kGameSelect)) s_.play("WIPL_SE_CH_SELECT");
        const int away = !disc ? kZoomFrom : parts_->disc == DiscInfo::kGameCube ? kGameCubeFrom : kDiscFrom;
        if (from_ < 0 && t_ >= away && parts_->done) from_ = t_;
        if (from_ >= 0 && t_ - from_ == kZoom + 1) {  // arrived: the banner begins and the arrows come in
            state_ = kShown;
            age_ = 0;
            main_.show_arrows(true, true);
            if (waiting_) { waiting_ = false; disc_changed(drive_); }
        }
    }
    if (turn_ >= 0) {
        turn_++;
        if (waiting_ && how_ == DiscScreen::kSpinning && DiscScreen::turn_round(turn_ - 1)) {
            waiting_ = false;
            disc_changed(drive_);
            turn_ = 1;                                                    // this frame is the new animation's first
        }
        const int len = how_ < 0 ? 16 : DiscScreen::turn_length((DiscScreen::Turn)how_);
        if (how_ == DiscScreen::kInserted && turn_ == 20) age_ = 0;       // the game's banner begins as it shows through
        if (turn_ > len) {
            if (how_ == DiscScreen::kEmptied) { parts_ = std::move(coming_); coming_.reset(); age_ = 0; }
            else if (how_ == DiscScreen::kFromUnknown) age_ = 1000;       // the empty drive's screen, long settled
            turn_ = how_ = -1;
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
    // A channel left before it was heard stays silent: close() has nothing to stop then.
    const int heard = parts_->own() ? DiscScreen::tune_age(parts_->state()) : kSoundAge;
    if (state_ != kClosing && age_ == (changed_ && heard < kSwitchSoundAge ? kSwitchSoundAge : heard)) {
        if (parts_->own()) voice_ = s_.play(DiscScreen::tune(parts_->state()));
        else if (parts_->gamecube) voice_ = s_.play(DiscScreen::tune(DiscInfo::kGameCube));
        else if (a && parts_->sound) voice_ = a->play(parts_->sound, kVoice * parts_->loudness);
    }

    // The pressed button begins to flash in the frame after the press.
    if (t_ == 1 && (state_ == kClosing || state_ == kStarting || state_ == kAsking)) { Button& b = btn_[state_ != kClosing]; b.press.start(b.select); }

    if (state_ == kShown) buttons();
    else if (state_ == kSettings) {
        const GameSettings::Event e = settings_->step();
        // A disc changed under the panel takes it away: it was that disc's.
        if (waiting_) settings_->drop();
        if (e != GameSettings::kNone || waiting_) {
            const bool launch = e == GameSettings::kLaunch && !waiting_;
            settings_done();
            if (launch) {
                riivolution_ = true;
                if (!guard(*parts_)) start_channel();
            }
        }
    }
    else if (state_ == kAsking) {
        const PinGate::Result r = gate_.step(true);
        const bool gone = r != PinGate::kAsking && waiting_;        // the disc was changed under the window
        if (r == PinGate::kPassed && !gone) {         // on as after any "Start", from the wait for the dark
            state_ = kStarting;
            t_ = 1;
            btn_[1].press = Play();
        } else if (r != PinGate::kAsking) {
            state_ = kShown;
            riivolution_ = false;
            btn_[1].press = Play();
            btn_[1].over = false;
            btn_[1].off->apply(8);
            main_.show_arrows(true, true);
            if (gone) { waiting_ = false; disc_changed(drive_); }
        }
    }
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
        if (t_ == 127) return riivolution_ ? kStartRiivolution : parts_->disc < 0 ? kStart : kStartDisc;
    }
    return kNone;
}

void ChannelScreen::screen() {
    if (how_ == DiscScreen::kFromUnknown) {}          // the animation below is the whole screen
    else if (parts_ && parts_->own()) disc_.draw(s_.proj, parts_->state(), age_, watched_);
    else if (parts_ && parts_->done && parts_->banner) {
        parts_->banner->seek((float)std::max(age_, 0));
        parts_->banner->draw(s_.proj, Mtx(), 1);
    }
    if (how_ >= 0) disc_.draw_turn(s_.proj, (DiscScreen::Turn)how_, turn_ - 1);
    if (turn_ >= 0 && button_turn_) button_turn_->apply((float)std::min(std::max(turn_ - 2, 0), button_turn_->frames - 1));
    for (Button& b : btn_) { b.focus.apply(); if (!b.press.done()) b.press.apply(); }      // a press outranks hovering
    lyt_.draw(s_.proj, Mtx(), 1);
}

void ChannelScreen::draw() {
    const Projection& p = s_.proj;
    if (state_ == kSettings) {                        // the channel's screen, blurred, and the panel over it
        blur();
        const float a = settings_->shown();
        gfx::image(*picture_, 0, 0, gfx::kW, gfx::kH);
        gfx::image(*small_[blurred_], 0, 0, gfx::kW, gfx::kH, rgba(255, 255, 255, (int)(255 * a)));
        gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0, (int)(110 * a)));
        settings_->draw();
        fade_.draw();
        return;
    }
    if (state_ == kShown || state_ == kAsking || state_ == kStarting || (state_ == kClosing && !t_)) screen();
    else if (instant_) gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0));   // until its banner has been read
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
    draw_settings();
    if (state_ == kAsking) gate_.draw();
    fade_.draw();
}

}  // namespace mnw
