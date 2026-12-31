#include "game_settings.h"

#include "backups.h"
#include "channel_art.h"
#include "tr.h"

namespace mnw {

namespace {
const char* const kWindow = "my_DialogWindow_a2";
const char* const kButtons = "my_IplTop_e";
constexpr float kOpacity = 0.93f;                     // of the window: what is behind shows through a little
// An XML file's options all go on its page, smaller and then in columns the more there are; past this many,
// which no button could be pointed at, on a second one.
constexpr int kMost = 18, kOneColumn = 4, kTwoColumns = 12;
// Where each column's names begin and its toggles end, with one, two and three of them.
constexpr float kNames[3][3] = {{-218}, {-218, 14}, {-218, -68, 82}}, kEnds[3][3] = {{91}, {-8, 230}, {-80, 70, 220}};
constexpr float kRowsTop = 111, kRowsHigh = 156;     // the room for them
constexpr float kButtonHigh = 65;                     // one of the file's buttons, at its own size
// The window, in layout units: the file's width, and low enough that the channel's screen shows round
// it. Its picture is clear for 15 units in from the top and bottom: it is seen from 199 to -127.
constexpr float kTop = 214, kBottom = -142, kMiddle = (kTop + kBottom) / 2, kHigh = kTop - kBottom;
constexpr float kLeft = -218;                         // where its words begin
constexpr float kTitleY = 166, kTopLine = 141, kBottomLine = -52;
constexpr float kRowStep = 66, kToggle = 148;        // at most this far apart; a toggle's width, unscaled
constexpr float kWords = 440;                         // the room for a line of words
constexpr float kLaunchX = 168, kLaunchY = -16;       // at the bottom right, over the rule
constexpr float kBackX = 118, kBackY = -89;           // under it, where the file's right-hand button is
constexpr float kArrowX = 281, kArrowY = 34;         // beside the window, clear of it
constexpr u32 kRule = rgba(180, 180, 180);

// The first letters of a text too long for its place, and three dots.
std::string shortened(const std::string& s, size_t most) {
    const std::vector<u32> letters = utf8_chars(s);
    if (letters.size() <= most) return s;
    std::string out;
    for (size_t k = 0; k + 2 < most; k++) put_utf8(out, letters[k]);
    return out + "...";
}
}  // namespace

GameSettings::GameSettings(Shared& s)
    : s_(s), lyt_(s.files.layout("dlgWdw"), kWindow, s.files.fonts), arrows_(s.files.layout("cmnBtn"), kButtons, s.files.fonts) {
    const std::string n = kWindow;
    in_ = lyt_.anim(n + "_DialogIn");
    out_ = lyt_.anim(n + "_DialogOut");
    on_ = lyt_.anim(n + "_FocusBtn_on", "G_FocusBtnB");
    off_ = lyt_.anim(n + "_FocusBtn_off", "G_FocusBtnB");
    press_ = lyt_.anim(n + "_SelectBtn_Ac", "G_SelectBtnB");
    if (!in_ || !out_ || !on_ || !off_ || !press_) throw Error("the dialog window's animations are missing");
    for (const char* p : {"N_Dialog", "N_Base", "T_Dialog", "N_BtnB0", "N_BtnB", "B_BtnB", "T_BtnB"}) lyt_.at(p);
    words_[0] = lyt_.at("T_Dialog").fw; words_[1] = lyt_.at("T_Dialog").fh;
    label_[0] = lyt_.at("T_BtnB").fw; label_[1] = lyt_.at("T_BtnB").fh;
    // The window is nine pieces, three by three, the corners 16 by 32; only its height is changed.
    for (int i = 0; i < 7; i++) {
        Pane& q = lyt_.at(fmt("Picture_%02d", i));
        if (i == 3) q.srt[Pane::H] = kHigh - 64;
        else q.srt[Pane::Y] = i < 3 ? kHigh / 2 - 32 : -(kHigh / 2 - 16);
    }
    roll_ = arrows_.anim(kButtons, "G_ArwRoop");
    for (int side = 0; side < 2; side++) {
        const std::string g = side ? "G_ArwR_" : "G_ArwL_";
        end_[side] = arrows_.anim(kButtons, g + "End");
        over_[side] = arrows_.anim(kButtons, g + "Focus");
        hit_[side] = arrows_.anim(kButtons, g + "Ac");
        if (!end_[side] || !over_[side] || !hit_[side]) throw Error("the arrows' animations are missing");
    }
    for (const char* p : {"N_ArwL", "N_ArwR", "B_ArwL", "B_ArwR"}) arrows_.at(p);
    if (const Anim* rest = arrows_.anim(kButtons)) rest->apply(0);
    rolling_.start(roll_, 10000, 10055, true);
    // The "+" and "-" that open beside the arrows of the channels' grid would lie over the window.
    for (const char* p : {"N_ArwBtnL", "N_ArwBtnR"}) arrows_.at(p).show(false);
}

namespace {
// A plain round disc, flat-tinted, for a colour's button: the console has no such picture.
Tex swatch_picture(const FolderColor& c) {
    constexpr int kSide = 40;
    Bytes texels((size_t)kSide * kSide * 4);
    for (int y = 0; y < kSide; y++)
        for (int x = 0; x < kSide; x++) {
            float sum[4] = {};
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    const float dx = x + (sx + 0.5f) / 4 - kSide / 2.0f, dy = y + (sy + 0.5f) / 4 - kSide / 2.0f, r = std::sqrt(dx * dx + dy * dy);
                    if (r > kSide / 2.0f) continue;
                    const u32 edge = c.edge, body = c.edge_low;
                    const bool rim = r > kSide / 2.0f - 3;
                    for (int k = 0; k < 3; k++) sum[k] += (float)((rim ? edge : body) >> (24 - k * 8) & 255);
                    sum[3] += 1;
                }
            const size_t at = (size_t)((y / 4) * (kSide / 4) + x / 4) * 64 + (size_t)((y % 4) * 4 + x % 4) * 2;
            const float n = std::max(sum[3], 1.0f);
            texels[at] = (u8)(sum[3] * 255 / 16 + 0.5f);
            texels[at + 1] = (u8)(sum[0] / n);
            texels[at + 32] = (u8)(sum[1] / n);
            texels[at + 33] = (u8)(sum[2] / n);
        }
    return gfx::tex_native(6, kSide, kSide, View(texels));
}
}  // namespace

void GameSettings::open_folder(const std::string& name, int color) {
    open({}, false, false);
    folder_ = name;
    color_ = color;
    if (!swatch_[0]) for (size_t i = 0; i < kFolderColors.size() && i < 16; i++) swatch_[i] = swatch_picture(kFolderColors[i]);
    if (!ring_) ring_ = swatch_picture({0, 0, 0xFFFFFFFF, 0xFFFFFFFF});    // plain white, for the tint to colour
    show(kList);
}

void GameSettings::open(const riiv::Disc& disc, bool mods, bool copy) {
    folder_.clear();
    disc_ = disc;
    mods_offered_ = mods;
    copy_offered_ = copy && s_.dumps;
    job_.reset();
    read_ = false;
    phase_ = kComing;
    t_ = 0;
    pressed_ = -1;
    show(kList);
}

void GameSettings::add(int id, float x, float y, float width, const std::string& label, float lettering) {
    Button b;
    b.id = id; b.x = x; b.y = y; b.width = width; b.label = label; b.lettering = lettering;
    buttons_.push_back(std::move(b));
}

void GameSettings::show(Page page) {
    page_ = page;
    buttons_.clear();
    pressed_ = -1;
    trouble_.clear();
    for (Arrow& a : arrow_) a = Arrow();
    if (page == kList) {
        // Two to a row. More settings take the places after these.
        float x = -116;
        if (!folder_.empty()) {
            add(kRenameButton, -116, 85, 236, word(Tr::kRename), 0.72f);
            add(kDeleteButton, 116, 85, 236, word(Tr::kDeleteFolder), 0.72f);
        }
        if (!folder_.empty()) {             // the colours, as round swatches in two lines over the lower rule
            constexpr int kAcross = 8;
            for (int i = 0; i < (int)std::min<size_t>(16, kFolderColors.size()); i++) {
                Button b;
                b.id = kSwatch + i;
                b.x = (i % kAcross - (kAcross - 1) / 2.0f) * 56;
                b.y = 27.0f - 50 * (i / kAcross);
                b.width = 0;
                buttons_.push_back(b);
            }
        }
        if (mods_offered_) add(kPatchesButton, x, 85, 236, word(Tr::kLaunchPatchesButton), 0.72f), x = 116;
        if (copy_offered_) add(kCopyButton, x, 85, 236, word(Tr::kCopyDiscButton), 0.72f);
    } else if (page == kDeleting) {
        add(kYesButton, -kBackX, kBackY, 236, word(Tr::kYes));
        add(kNoButton, kBackX, kBackY, 236, word(Tr::kNo));
        return;
    } else if (page == kTarget) {
        add(kSdButton, -116, 60, 236, word(Tr::kSdCard));
        add(kUsbButton, 116, 60, 236, word(Tr::kUsbDrive));
    } else if (page == kCopy) {
        if (copy_ == kBusy) add(kCancelButton, kBackX, kBackY, 236, word(Tr::kCancel));
        else if (copy_ == kTold) add(kBack, kBackX, kBackY, 236, word(Tr::kBack));
        else {
            add(kYesButton, -kBackX, kBackY, 236, word(Tr::kYes));
            add(kNoButton, kBackX, kBackY, 236, word(Tr::kNo));
        }
        return;
    } else {
        if (!read_) {                                 // once: what is picked stays picked while the window is up
            read_ = true;
            at_ = 0;
            mods_ = riiv::Mods();
            if (Volume* card = s_.open_volume ? s_.open_volume(0) : nullptr) mods_ = riiv::read(*card, disc_);
            gather();
        }
        if (!pages_.empty()) {
            fit();
            for (int n = 0; n < count_; n++) {
                // Down the first column, then down the next.
                const int column = n / rows_, row = n % rows_;
                const float x = kEnds[columns_ - 1][column] - kToggle * 0.45f * small_;
                add(kOption + n, x, kRowsTop - step_ * (row + 0.5f), kToggle, choice(option(n)));
                buttons_.back().scale = small_;
            }
            // At the bottom right, over the rule; where the columns reach down there, beside "Back".
            if (crowded_) add(kLaunchButton, -kBackX, kBackY, 236, word(Tr::kLaunch));
            else add(kLaunchButton, kLaunchX, kLaunchY, 150, word(Tr::kLaunch));
        }
    }
    add(kBack, kBackX, kBackY, 236, word(Tr::kBack));
}

void GameSettings::gather() {
    // A file's options to a page, in the order they were read, whatever sections it puts them in.
    std::vector<Sheet> files;
    for (int i = 0; i < (int)mods_.sections.size(); i++)
        for (int k = 0; k < (int)mods_.sections[i].options.size(); k++) {
            const std::string& file = mods_.sections[i].options[k].file;
            auto of = std::find_if(files.begin(), files.end(), [&](const Sheet& s) { return s.file == file; });
            if (of == files.end()) of = files.insert(files.end(), Sheet{file, "", {}});
            of->options.push_back({i, k});
        }
    // Headed by the mod's section; by the file's name where it has several, or another has the same.
    for (Sheet& s : files) {
        const bool one = std::all_of(s.options.begin(), s.options.end(), [&](const std::pair<int, int>& o) { return o.first == s.options[0].first; });
        if (one) s.name = mods_.sections[s.options[0].first].name;
    }
    std::vector<std::string> names;
    for (const Sheet& s : files) names.push_back(s.name);
    for (Sheet& s : files)
        if (s.name.empty() || std::count(names.begin(), names.end(), s.name) > 1) s.name = s.file.substr(0, s.file.rfind('.'));
    pages_.clear();
    crowded_ = false;
    for (const Sheet& s : files) {
        for (size_t from = 0; from < s.options.size(); from += kMost)
            pages_.push_back({s.file, s.name, std::vector<std::pair<int, int>>(s.options.begin() + from, s.options.begin() + std::min(s.options.size(), from + kMost))});
        crowded_ = crowded_ || (int)s.options.size() > kOneColumn;
    }
}

riiv::Option& GameSettings::option(int n) {
    const std::pair<int, int>& at = pages_[at_].options[n];
    return mods_.sections[at.first].options[at.second];
}

// Two sections of a file may name an option alike ("Enabled"): then the section tells them apart.
std::string GameSettings::label(int n) {
    const std::string& name = option(n).name;
    for (int other = 0; other < count_; other++)
        if (other != n && option(other).name == name) {
            const riiv::Section& section = mods_.sections[pages_[at_].options[n].first];
            return section.options.size() == 1 ? section.name : section.name + ": " + name;
        }
    return name;
}

void GameSettings::fit() {
    count_ = (int)pages_[at_].options.size();
    columns_ = count_ <= kOneColumn ? 1 : count_ <= kTwoColumns ? 2 : 3;
    rows_ = (count_ + columns_ - 1) / columns_;
    step_ = std::min(kRowStep, kRowsHigh / rows_);
    small_ = std::min(1.0f, (step_ - 3) / kButtonHigh);
    if (columns_ == 3) small_ = std::min(small_, 0.55f);    // ... and no wider than their column
}

std::string GameSettings::choice(const riiv::Option& o) const {
    if (!o.chosen) return word(Tr::kNo);
    return o.choices.size() == 1 ? word(Tr::kYes) : shortened(o.choices[o.chosen - 1], 10);
}

void GameSettings::pose() {
    const Anim* a = phase_ == kGoing ? out_ : in_;
    const bool moving = phase_ == kComing || phase_ == kGoing;
    a->apply(moving ? std::min(t_ + between_frames, (float)(a->frames - 1)) : (float)(in_->frames - 1));
    Pane& dialog = lyt_.at("N_Dialog");
    rise_ = dialog.srt[Pane::Y];
    ink_ = clamp01(dialog.vc[16] / 255);
    dialog.srt[Pane::X] = dialog.srt[Pane::Y] = 0;    // what is drawn is moved by hand
}

// The layout has one button to each side. The right-hand one is put where each of ours goes, its
// middle piece and what lies over it made as wide as that one is.
Mtx GameSettings::place(const Button& b) {
    pose();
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
    const Mtx m = lyt_.world("N_BtnB", s_.proj);
    return Mtx::translate(b.x * s_.proj.adjust() - b.scale * m.m[0][3], b.y + rise_ - b.scale * m.m[1][3]) * Mtx::scale(b.scale, b.scale);
}

Mtx GameSettings::arrow_place(int side) {
    rolling_.apply();
    end_[side]->apply(10160);                         // slid in
    Arrow& a = arrow_[side];
    if (a.focus.a) a.focus.apply(); else over_[side]->apply(10812);
    a.press.apply();
    const Mtx m = arrows_.world(side ? "N_ArwR" : "N_ArwL", s_.proj);
    const float k = a.over ? 1.2f : 1;                // with no bubble to open, it grows under the pointer
    return Mtx::translate((side ? kArrowX : -kArrowX) * s_.proj.adjust() - k * m.m[0][3], kArrowY - k * m.m[1][3]) * Mtx::scale(k, k);
}

float GameSettings::shown() const {
    if (phase_ == kComing) return clamp01((t_ + between_frames) / (in_->frames - 1));
    if (phase_ == kGoing) return clamp01(1 - (t_ + between_frames) / (out_->frames - 1));
    return phase_ == kAway ? 0.0f : 1.0f;
}

void GameSettings::turn(int by) {
    if (!paged()) return;
    const int n = (int)pages_.size();
    at_ = (at_ + by + n) % n;
    s_.play("WSD_SELECT");                            // as the grid's pages turn
    const Arrow kept[2] = {arrow_[0], arrow_[1]};
    show(kPatches);
    for (int side = 0; side < 2; side++) arrow_[side] = kept[side];
}

void GameSettings::view(Copy what) {
    copy_ = what;
    show(kCopy);
}

// Where the copy has got to may change what the page asks.
void GameSettings::follow() {
    if (page_ != kCopy || !job_ || phase_ != kUp) return;
    const DiscCopy::Phase p = job_->phase();
    if (p == DiscCopy::kCopying) copied_for_++;
    if (p == DiscCopy::kAskReplace && job_->waiting()) { if (copy_ != kAskReplace) view(kAskReplace); }
    else if (p == DiscCopy::kDone) { if (copy_ == kBusy) view(kAskAdd), s_.play("WIPL_SE_INFO_WINDOW"); }
    else if (p == DiscCopy::kFailed) {
        if (copy_ == kBusy) { told_ = job_->why(); told_code_ = job_->trouble(); view(kTold); s_.play("WIPL_SE_INFO_WINDOW"); }
    } else if (p == DiscCopy::kCancelled) show(kList);
}

void GameSettings::add_copy() {
    BackupSource source;                              // what was kept of a copy it replaces goes
    source.volume = s_.open_volume;
    source.store = s_.card_store;
    source.forget(job_->key());
    s_.library.add(job_->key(), to_, job_->path());
    s_.library.save(s_);
    s_.channels_changed = true;
}

void GameSettings::chosen(int id) {
    if (id == kPatchesButton) show(kPatches);
    else if (id == kCopyButton) show(kTarget);
    else if (id == kDeleteButton) show(kDeleting);
    else if (id == kRenameButton) { phase_ = kGoing; t_ = 0; leaving_ = kRename; }
    else if (id >= kSwatch && id < kSwatch + 16) color_ = id - kSwatch;
    else if (id == kYesButton && page_ == kDeleting) { phase_ = kGoing; t_ = 0; leaving_ = kDelete; }
    else if (id == kNoButton && page_ == kDeleting) show(kList);
    else if (id == kSdButton || id == kUsbButton) {
        to_ = id == kUsbButton;
        job_ = s_.dumps->start(to_);
        copied_for_ = 0;
        view(kBusy);
    } else if (id == kCancelButton) job_->cancel();
    else if (id == kYesButton) {
        if (copy_ == kAskReplace) { job_->replace(); view(kBusy); }
        else {
            add_copy();
            phase_ = kGoing; t_ = 0; leaving_ = kClosed;
        }
    } else if (id == kNoButton) {
        if (copy_ == kAskReplace) { job_->cancel(); view(kBusy); }
        else show(kList);
    } else if (id == kBack) {
        if (page_ != kList) show(kList);
        else { phase_ = kGoing; t_ = 0; leaving_ = kClosed; }
    } else if (id == kLaunchButton) {
        // The launch reads the choices from the card.
        if (!s_.card_store || !riiv::save(*s_.card_store, disc_, mods_)) { trouble_ = word(Tr::kChoicesNotSaved); return; }
        phase_ = kGoing;
        t_ = 0;
        leaving_ = kLaunch;
    } else {
        riiv::Option& o = option(id - kOption);
        o.chosen = (o.chosen + 1) % ((int)o.choices.size() + 1);
        for (Button& b : buttons_) if (b.id == id) b.label = choice(o);
    }
}

GameSettings::Event GameSettings::step() {
    if (phase_ == kAway) return kNone;
    t_++;
    rolling_.next();
    for (Arrow& a : arrow_) { a.focus.next(); a.press.next(); }
    for (Button& b : buttons_) { b.focus.next(); b.press.next(); }
    if (s_.dumps) s_.dumps->tick();
    if (color_picked_) { color_picked_ = false; return kColor; }
    if (phase_ == kComing) { if (t_ >= in_->frames - 1) phase_ = kUp; return kNone; }
    if (phase_ == kGoing) {
        if (t_ < out_->frames - 1) return kNone;
        phase_ = kAway;
        return leaving_;
    }
    if (phase_ == kPressed) {                         // with the flash's last frame
        for (Button& b : buttons_)
            if (b.id == pressed_ && b.press.at >= b.press.to) {
                const int id = b.id;
                phase_ = kUp;
                b.press = Play();
                chosen(id);
                break;                                // the page may have been made anew
            }
        return kNone;
    }
    follow();
    // B does not end a copy, which takes a while to do again: its "Cancel" button does.
    if (s_.down() & kB) {
        if (page_ != kCopy || copy_ != kBusy) { s_.play("WIPL_SE_CANCEL"); chosen(page_ != kCopy ? kBack : copy_ == kTold ? kBack : kNoButton); }
        return kNone;
    }
    if (paged() && (s_.down() & (kPrev | kLeftKey))) { turn(-1); return kNone; }
    if (paged() && (s_.down() & (kNext | kRightKey))) { turn(1); return kNone; }
    for (int side = 0; paged() && side < 2; side++) {
        const Mtx at = arrow_place(side);
        auto on = [&](const Pointer& p) { return arrows_.hit(side ? "B_ArwR" : "B_ArwL", p.x, p.y, s_.proj, at); };
        const bool over = s_.any(on);
        Arrow& a = arrow_[side];
        if (over != a.over) {
            a.over = over;
            a.focus.start(over_[side], over ? 10600 : 10800, over ? 10612 : 10812);
            if (over) s_.hover("WIPL_SE_BT_TARGETTING", on);
        }
        if (s_.pressed(kA, on)) {
            a.press.start(hit_[side], 10700, 10726);
            turn(side ? 1 : -1);
            return kNone;
        }
    }
    for (Button& b : buttons_) {
        const bool swatch = b.id >= kSwatch && b.id < kSwatch + 16;
        auto on = [&](const Pointer& p) {
            if (!swatch) return lyt_.hit("B_BtnB", p.x, p.y, s_.proj, place(b));
            const float x = (p.x - s_.proj.cx) / s_.proj.kx, y = (s_.proj.cy - p.y) / s_.proj.ky;
            const float dx = (x - b.x * s_.proj.adjust()) / (25 * s_.proj.adjust()), dy = (y - (b.y + rise_)) / 25;
            return dx * dx + dy * dy <= 1;
        };
        const bool over = s_.any(on);
        if (over != b.over) {
            b.over = over;
            if (!swatch) b.focus.once(over ? on_ : off_);
            if (over) s_.hover("WIPL_SE_BT_TARGETTING", on);
        }
        if (s_.pressed(kA, on)) {
            if (swatch) { s_.play("WIPL_SE_DECIDE"); chosen(b.id); color_picked_ = true; break; }
            b.press.once(press_);
            pressed_ = b.id;
            phase_ = kPressed;
            s_.play(b.id == kBack ? "WIPL_SE_CANCEL" : "WIPL_SE_DECIDE");
            break;
        }
    }
    return kNone;
}

void GameSettings::write(const std::string& text, float x, float y, float size, int column) {
    pose();
    Pane& q = lyt_.at("T_Dialog");
    lyt_.set_text("T_Dialog", text);
    q.fw = words_[0] * size;
    q.fh = words_[1] * size;
    q.align = (u8)(3 + column);
    q.srt[Pane::X] = q.srt[Pane::Y] = 0;
    fit_text("T_Dialog", kWords);
    const float from_edge = (column - 1) * q.srt[Pane::W] / 2;
    lyt_.draw_only("T_Dialog", s_.proj, Mtx::translate((x - from_edge) * s_.proj.adjust(), y + rise_), ink_);
}

std::string GameSettings::word(Tr what) const { return tr(what, s_.set.language); }

void GameSettings::fit_text(const std::string& pane, float room) {
    Pane& q = lyt_.at(pane);
    const float wide = lyt_.text_width(pane);
    if (wide > room) { q.fw *= room / wide; q.fh *= room / wide; }
}

void GameSettings::rule(float y) const {
    const Projection& p = s_.proj;
    const float w = 484 * p.adjust() * p.kx;
    gfx::fill(p.cx - w / 2, p.cy - (y + rise_) * p.ky - 1, w, 2, fade(kRule, ink_));
}

void GameSettings::draw_copy() {
    if (copy_ == kAskReplace) { write(word(Tr::kReplaceCopy), 0, 46, 0.8f, 1); return; }
    if (copy_ == kAskAdd) { write(word(Tr::kCopied), 0, 46, 0.8f, 1); return; }
    if (copy_ == kTold) {
        write(word(told_), 0, 46, 0.8f, 1);
        if (told_ == Tr::kDiscUnreadable && told_code_ == "A") write(word(mods_offered_ ? Tr::kNoWiiCopy : Tr::kRestartForDisc), 0, -16, 0.55f, 1);    // "A": no hardware access
        else if (told_ == Tr::kDiscUnreadable && !told_code_.empty()) write("(" + told_code_ + ")", 0, -16, 0.6f, 1);
        return;
    }
    const u32 total = job_->total(), done = std::min(job_->done(), total);
    const int percent = total ? (int)((std::uint64_t)done * 100 / total) : 0;
    write(tr(Tr::kCopying, s_.set.language, percent), 0, 104, 0.8f, 1);
    const Projection& p = s_.proj;
    const float w = 420 * p.adjust() * p.kx, h = 14 * p.ky, left = p.cx - w / 2, top = p.cy - (72 + rise_) * p.ky - h / 2;
    gfx::fill(left, top, w, h, fade(kRule, ink_));
    if (total) gfx::fill(left, top, w * done / total, h, fade(rgba(52, 190, 237), ink_));
    // How long is left, once there is something to go by.
    if (copied_for_ > 600 && done) {
        const int minutes = (int)((std::uint64_t)copied_for_ * (total - done) / done / (60 * 60)) + 1;
        write(tr(Tr::kMinutesLeft, s_.set.language, minutes), 0, 44, 0.66f, 1);
    }
    write(word(Tr::kKeepDisc), 0, 2, 0.66f, 1);
}

void GameSettings::draw() {
    if (phase_ == kAway) return;
    pose();
    lyt_.draw_only("N_Base", s_.proj, Mtx::translate(0, kMiddle + rise_), ink_ * kOpacity);
    std::string title = !folder_.empty() ? folder_ : word(page_ == kList ? Tr::kPanelTitle : page_ == kPatches ? Tr::kLaunchPatches : page_ == kTarget ? Tr::kCopyDisc : Tr::kCopyDiscButton);
    std::replace(title.begin(), title.end(), '\n', ' ');
    write(title, kLeft, kTitleY, 1, 0);
    rule(kTopLine);
    rule(kBottomLine);
    if (page_ == kTarget && !trouble_.empty()) write(trouble_, 0, 0, 0.66f, 1);
    if (page_ == kCopy && job_) draw_copy();
    if (page_ == kDeleting) write(word(Tr::kConfirmDelete), 0, 46, 0.66f, 1);
    if (page_ == kPatches) {
        if (pages_.empty())
            write(word(mods_.unread ? Tr::kModsUnreadable : Tr::kNoPatches), 0, 46, 0.8f, 1);
        else {
            if (trouble_.empty()) {
                write(shortened(pages_[at_].name, 40), kLeft, 122, 0.66f, 0);
                write(tr(Tr::kPage, s_.set.language, at_ + 1, (int)pages_.size()), 218, 122, 0.66f, 2);
            } else write(trouble_, 0, 122, 0.5f, 1);
            // Each name from its column's edge to its toggle, cut short where it does not fit.
            const float size = 0.78f * std::max(small_, columns_ == 1 ? 0.75f : 0.66f);
            for (int n = 0; n < count_; n++) {
                const Button& b = buttons_[n];
                const float x = kNames[columns_ - 1][n / rows_];
                const float room = b.x - kToggle * 0.45f * b.scale - x - 4;
                write(shortened(label(n), (size_t)std::max(5.0f, room / (12.5f * size))), x, b.y, size, 0);
            }
        }
    }
    for (Button& b : buttons_) {
        if (b.id >= kSwatch && b.id < kSwatch + 16) {
            const int i = b.id - kSwatch;
            const bool on = i == color_, over = b.over;
            const float scale = on || over ? 1.1f : 1;
            const Mtx at = Mtx::translate(b.x * s_.proj.adjust(), b.y + rise_) * Mtx::scale(scale * s_.proj.adjust(), scale);
            const float w = 42 * at.m[0][0] * s_.proj.kx, h = 42 * at.m[1][1] * s_.proj.ky;
            const float cx = s_.proj.cx + at.m[0][3] * s_.proj.kx, cy = s_.proj.cy - at.m[1][3] * s_.proj.ky;
            if (on && ring_) {                            // a ring of the menu's blue around the one in use
                const float rw = w * 1.26f, rh = h * 1.26f;
                gfx::image(*ring_, cx - rw / 2, cy - rh / 2, rw, rh, rgba(52, 190, 237, (int)(255 * ink_)));
            }
            if (swatch_[i]) gfx::image(*swatch_[i], cx - w / 2, cy - h / 2, w, h, rgba(255, 255, 255, (int)(255 * ink_)));
            continue;
        }
        const Mtx at = place(b);
        Pane& label = lyt_.at("T_BtnB");
        lyt_.set_text("T_BtnB", b.label);
        label.fw = label_[0] * b.lettering;
        label.fh = label_[1] * b.lettering;
        label.line_space = 2;                         // a label of two lines keeps them apart
        fit_text("T_BtnB", b.width - 20);             // smaller where a language needs more letters
        lyt_.draw_only("N_BtnB0", s_.proj, at, ink_);
    }
    for (int side = 0; paged() && side < 2 && phase_ != kComing && phase_ != kGoing; side++) {
        const Mtx at = arrow_place(side);
        arrows_.draw_only(side ? "N_ArwR" : "N_ArwL", s_.proj, at, 1);
    }
}

}  // namespace mnw
