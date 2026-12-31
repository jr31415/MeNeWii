#include "menu.h"

#include "cios.h"
#include <cmath>

#include "channel_art.h"
#include "mail.h"
#include "playlog.h"

namespace mnw {

namespace {
constexpr float kDimAfterMs = 5 * 60 * 1000;
// Whether a channel is one added from a card or a drive (backups.h).
bool from_card(const std::string& key) {
    for (const char* kind : {"game:", "wad:", "gc:", "app:"})
        if (!key.compare(0, std::strlen(kind), kind)) return true;
    return false;
}
std::vector<Slot> load_slots(Shared& s) {
    std::vector<Slot> v(kSlots);
    s.library.load(s);
    if (s.library.sources.empty() && s.open_volume) {
        auto source = std::make_shared<BackupSource>();
        source->volume = s.open_volume;
        source->common_key = s.common_key;
        source->library = &s.library;
        source->can_play = find_cios(s.nand) != 0;
        source->store = s.card_store;
        source->memory_cards = s.gc_cards;
        s.library.sources.push_back(std::move(source));
    }
    const std::vector<Channel> all = s.library.channels(s);
    const std::vector<int> at = arrange(s.library.places(s.nand, kSlots), all, kSlots);
    for (int k = 0; k < kSlots; k++) {
        if (at[k] == kDiscDrive) {
            v[k].kind = Slot::kDisc;                  // the main screen draws this one itself
        }
        if (at[k] < 0) continue;
        const Channel& c = all[at[k]];
        v[k].kind = Slot::kChannel;
        v[k].ch = std::make_shared<Channel>(c);
        v[k].icon = channel_icon(s, c);
    }
    if (s.library.take_fresh()) {                     // the Wii Menu's layout is copied to the card
        std::vector<std::string> now(kSlots);
        for (int k = 0; k < kSlots; k++) if (at[k] != kNoChannel) now[k] = at[k] == kDiscDrive ? kDiscKey : all[at[k]].key;
        s.library.arranged(s.nand, now);
        s.library.save(s);
    }
    return v;
}
}  // namespace

void fit_language(Picture& p, const Channel& c, int language) {
    const int l = language >= 0 && language < 7 ? language : 1;                 // ja en de fr es it nl
    if (c.code.compare(0, 3, "HAT") == 0) {           // the Nintendo Channel holds every language's name
        static const char* const kBanner[] = {"J", "E", "G", "F", "S", "I", "N"};
        static const char* const kIcon[] = {"J", "E", "G", "F", "Sp", "I", "N"};
        for (Pane& q : p.layout.panes)
            for (int k = 0; k < 7; k++)
                if (k != l && (q.name == std::string("N_logo") + kBanner[k] + "_00" || q.name == std::string("P_logo") + kIcon[k] + "_00")) q.gone = true;
    } else if (c.code.compare(0, 3, "RMC") == 0 && (c.id >> 32) == 0x00010004) {
        // The Mario Kart Channel's banner says "Channel" in Japanese until told otherwise. The words are
        // the ones its icon has for each language.
        static const char* const kWord[] = {nullptr, "Channel", "Kanal", "Cha\xc3\xaene", "Canal", "Canale", "Channel"};
        if (kWord[l] && p.layout.pane("titleText_00")) p.layout.set_text("titleText_00", kWord[l]);
    }
}

std::shared_ptr<Picture> channel_icon(Shared& s, const Channel& c) {
    std::shared_ptr<Picture> icon;
    try { icon = std::make_shared<Picture>(std::make_shared<Archive>(load_part(s.nand, c, c.icon)), "icon", s.set.language, s.files.fonts); }
    catch (const std::exception&) {}                  // the channel stays usable without its picture
    if (icon) fit_language(*icon, c, s.set.language);
    if (icon) dress_made(s, *icon, c, false);
    // Which of its parts a scripted icon shows with nothing from the internet is its program's business,
    // which is not run: these are what the console was seen to show.
    const std::string kind = c.code.substr(0, 3);
    if (icon && kind == "HAJ") {                      // Everybody Votes: no question, so no bar for one
        if (Pane* q = icon->layout.pane("N_message_00")) q->show(false);
    } else if (icon && kind == "HAT") {               // the Nintendo Channel: its name, standing still
        icon->clips.clear();
    } else if (icon && kind == "HAP" && icon->scripted && icon->clips.size() > 2) {      // Check Mii Out: its figures, the last part
        const Picture::Clip still = icon->clips.back(), figures = icon->clips[icon->clips.size() - 2];
        icon->clips = {still, figures};               // the one frame of "_start" first: the figures move from there
        icon->clips[1].at = -22;
        // What the other parts hold is for what was downloaded: unfilled, it must not show.
        for (const auto& g : icon->layout.groups())
            if (g.first.compare(0, 3, "Rso") == 0 && g.first != "Rso4")
                for (const std::string& pane : g.second) if (Pane* q = icon->layout.pane(pane)) q->show(false);
    } else if (Picture* p = icon.get()) if (p->scripted && p->clips.size() > 1) {     // what these programs do without data from the internet
        bool intro = ends_with(p->layout.anim_files().back(), "_start");
        p->clips = {intro ? p->clips.back() : p->clips.front()};
        p->clips[0].at = intro ? 1 : -22;         // they get going once the screen has appeared
        if (c.code.compare(0, 3, "HAB") == 0) {
            p->clips[0].len = 630;
            static const char kTitle[] = "JEGFSIN";                                         // the name is there once per language
            int l = s.set.language >= 0 && s.set.language < 7 ? s.set.language : 1;
            for (Pane& q : p->layout.panes) if (q.name.compare(0, 8, "P_title_") == 0) q.show(q.name.size() > 8 && q.name[8] == kTitle[l]);
        }
    }
    return icon;
}


Menu::Menu(Shared& s, bool health) : s_(s) {
    if (!health) return;
    s.library.load(s);                                // for what it says to leave out
    // Asked before load() puts the record of what was played on the board.
    const bool returned = just_returned(s);
    if (returned) show_loading();
    if (!back_ && !s.library.skip_health && !(returned && s.library.skip_return)) health_.reset(new HealthScreen(s));
}

void Menu::show_loading() {
    if (s_.library.skip_return) return;
    try { back_.reset(new BackScreen(s_)); } catch (const std::exception&) {}    // without it the menu begins as it did
}

void Menu::load() {
    sounds.reset(new Sounds(s_.files.file("sound/iplsound.brsar")));                          // first: the notice already needs one
    sounds->mono = s_.set.mono;
    s_.sounds = sounds.get();
    language_ = s_.set.language;
    wide_ = s_.proj.wide;
    cursors_.reset(new Cursors(s_));
    home_.reset(new HomeMenu(s_));
    slots = load_slots(s_);
    main.reset(new MainScreen(s_, slots));
    channel.reset(new ChannelScreen(s_, *main, music_));
    options_.reset(new OptionsScreen(s_));
    settings_.reset(new SettingsScreen(s_, music_));
    sd_.reset(new SdScreen(s_, music_));
    board_.reset(new BoardScreen(s_));
    try { file_play(s_); } catch (const Error&) {}    // what was played last goes on the board
    loaded_ = true;
}

// The places filled again, the empty ones' pictures going on as they were.
void Menu::refill() {
    std::vector<Slot> fresh = load_slots(s_);
    for (int k = 0; k < kSlots; k++) {
        fresh[k].noise = slots[k].noise;
        if (fresh[k].icon && fresh[k].kind == Slot::kChannel) fresh[k].icon->shuffle();
    }
    slots = std::move(fresh);
    disc_ = DiscInfo::kEmpty;                         // what is in the drive is read again
    disc_id_.clear();
    read_.reset();
}

// Everything with words in it anew, also the channels' names and pictures. The menu stays where it
// is: the same page of channels, the clock as it was.
void Menu::reword() {
    language_ = s_.set.language;
    s_.channels_changed = false;
    s_.files.set_language(language_);
    home_->forget();
    sd_->forget();
    board_->forget();
    refill();
    main->reword();
    channel.reset(new ChannelScreen(s_, *main, music_));
    options_.reset(new OptionsScreen(s_));
}

// Some of the screens' parts are made for one shape of TV: those screens are built anew, on the
// same page of channels.
void Menu::reshape() {
    wide_ = s_.proj.wide;
    const int page = main->page, chosen = main->chosen;
    const bool card = main->sd_inserted;
    main.reset(new MainScreen(s_, slots));
    counted_day_ = 0;
    main->page = page; main->chosen = chosen; main->sd_inserted = card;
    channel.reset(new ChannelScreen(s_, *main, music_));
    options_.reset(new OptionsScreen(s_));
    sd_->forget();
    board_->forget();
}

// A disc's banner is read beside the picture; then it shows in the Disc Channel's place.
void Menu::watch_disc() {
    const DiscInfo& d = s_.disc;
    if (d.state != disc_ || d.id != disc_id_) {
        disc_ = d.state;
        disc_id_ = d.id;
        if (d.state == DiscInfo::kReading) {          // the menu stays as it is, but an open Disc Channel shows the reading
            if (channel->active() && slots[channel->slot()].kind == Slot::kDisc) channel->disc_reading();
        } else {
            std::shared_ptr<ReadDisc> r = std::make_shared<ReadDisc>();
            r->state = d.state;
            r->ratings = d.ratings;
            read_ = r;
            if (d.state != DiscInfo::kWii) r->done = true;
            else {
                Shared* s = &s_;
                const std::shared_ptr<const Bytes> banner = d.banner;
                s_.background([s, r, banner] {
                    try {
                        std::shared_ptr<Channel> c = std::make_shared<Channel>();
                        c->data = banner;
                        if (!banner || !parse_banner(View(*banner), s->set.language, *c)) throw Error("no banner");
                        c->ratings = r->ratings;
                        r->icon = std::make_shared<Picture>(std::make_shared<Archive>(load_part(s->nand, *c, c->icon)), "icon", s->set.language, s->files.fonts);
                        r->ch = c;
                    } catch (const std::exception&) { r->state = DiscInfo::kUnreadable; }
                    r->done = true;
                });
            }
        }
    }
    if (!read_ || !read_->done) return;
    for (int k = 0; k < kSlots; k++) if (slots[k].kind == Slot::kDisc) {
        slots[k].disc = read_->state;
        slots[k].ch = read_->ch;
        if (read_->state == DiscInfo::kWii) main->disc().show(read_->icon);
        else if (read_->state == DiscInfo::kGameCube) main->disc().show_gamecube();
        else main->disc().clear();
        if (channel->active() && channel->slot() == k) channel->disc_changed(slots[k]);
    }
    read_.reset();
}

// Screen Burn-in Reduction: after five minutes in which nothing is pressed or moved, as the console
// has it, the picture is dimmed until something is.
void Menu::watch_idle() {
    bool touched = !s_.typed.empty();
    for (int i = 0; i < kPads; i++) {
        const Pointer& p = s_.ptr[i];
        const bool moved = p.on && (std::fabs(p.x - rest_x_[i]) > 4 || std::fabs(p.y - rest_y_[i]) > 4 || std::fabs(p.roll - rest_roll_[i]) > 3);
        if (moved) { rest_x_[i] = p.x; rest_y_[i] = p.y; rest_roll_[i] = p.roll; }
        touched = touched || moved || p.held || p.down || p.up;
    }
    idle_ms_ = touched ? 0 : idle_ms_ + Shared::kStepMs;
    const bool dim = s_.set.dim_when_idle && idle_ms_ >= kDimAfterMs;
    if (dim == dimmed_) return;
    dimmed_ = dim;
    if (s_.set_dimmed) s_.set_dimmed(dim);
}

// The Wii Menu keeps the same pace on a 50 Hz television: there its animations move on by 6/5 of a
// frame of theirs in each frame shown (read off recordings at both rates). Here a step is a 60th of a
// second, so every fifth frame takes two, and what is drawn after a step is drawn that much further
// on than the step left it.
int Menu::frame() {
    // Shutting down, as the menu does it: files being worked on are finished first; then every sound
    // ends and nothing more is acted on, while the picture goes to black in 20 frames of the TV.
    if (shutting_ && (shut_ || !(loaded_ && options_->working()))) {
        if (!shut_++ && s_.speakers_off) s_.speakers_off();
        if (Sounds* all = s_.sounds) all->clear();
        for (Pointer& p : s_.ptr) p.down = p.up = p.held = 0;
        s_.typed.clear();
    }
    due_ += s_.frame_ms / Shared::kStepMs;
    int steps = 0;
    for (; due_ > 0.999f && leave == Leave::kNone; due_ -= 1, steps++) {
        if (steps) {                                  // what was pressed has been acted on
            for (Pointer& p : s_.ptr) p.down = p.up = 0;
            s_.typed.clear();
            s_.fresh = false;
        }
        step();
    }
    s_.fresh = true;
    between_frames = std::max(0.0f, std::min(due_, 1.0f));
    return steps;
}

void Menu::step() {
    watch_idle();
    s_.step_buzz();
    if (back_) {
        if (!back_->step(loaded_)) return;
        back_.reset();
    }
    // A card going in or coming out is heard, and seen on the SD button; one that was there all along is not.
    if (!health_ && loaded_ && card_heard_ >= 0 && s_.card != (card_heard_ == 1)) {
        s_.play(s_.card ? "WIPL_SE_SDCARD_IN" : "WIPL_SE_SDCARD_OUT");
        if (s_.card) main->card_in();
    }
    card_heard_ = s_.card;
    if (health_) {
        if (black_ || health_->step()) black_++;
        if (black_ < 56 || !loaded_) return;          // the console takes this long to put up the first screen
        health_.reset();
    }
    if (!loaded_) return;
    if (before_ < 3) {                                // the music begins a moment before the picture
        if (!before_++) { s_.play("WIPL_SE_WII_START"); music_ = s_.play("WIPL_BGM_MENU"); }
        return;
    }
    if (!fade_.len) { fade_.in(20); return; }
    if (home_->active()) { home_step(); return; }
    if ((s_.down() & kHome) && !switching_ && !fade_.busy() && !s_.no_home && !(channel && channel->copying())) {
        main->put_back();                             // a channel in hand goes back to its place
        if (home_->open()) return;
        leave = Leave::kHomebrew;                     // without it there is still a way out
    }
    // What WiiConnect24 has collected goes to the board, looked for about once a minute as by the menu.
    if (screen_ == kGrid && !switching_ && !fade_.busy() && (mail_ms_ += Shared::kStepMs) >= 60000) {
        mail_ms_ = 0;
        try {
            BoardStore store;
            const int before = board_->count_today();
            if (receive_mail(s_, store)) {
                counted_day_ = 0;
                // Mail that was waiting when the menu came up is announced as measured from the Wii Menu:
                // a second after the picture, again 74 frames later, then as any other.
                if (board_->count_today() > before) arrived_ = true, arrival_ms_ = looked_ ? 3000 : 2167, again_ = !looked_;
            }
        } catch (const Error&) {}                     // an inbox or a board that is not as understood
        looked_ = true;
    }
    // For mail that has just come in the envelope pulses with a jingle every three seconds, until the
    // board is opened.
    if (screen_ == kGrid && arrived_ && !switching_ && !fade_.busy() && (arrival_ms_ += Shared::kStepMs) >= 3000) {
        arrival_ms_ = again_ ? 1767 : 0;
        again_ = false;
        main->pulse(true);
        s_.play("WIPL_SE_NEW_ARRIVAL");
    }
    // The number on the envelope button: counted when the menu comes up, after the board, and at midnight.
    if (screen_ != kBoard && counted_day_ != s_.clock.day) {
        main->messages(board_->count_today());
        counted_day_ = s_.clock.day;
    }
    const bool clear = !fade_.busy() && !switching_;
    // A card put in after the start brings the menu's record with it.
    if (s_.card && !had_card_ && !s_.library.loaded()) late_card_ = true;
    had_card_ = s_.card;
    if (late_card_ && clear && screen_ == kGrid && !channel->active() && !main->carrying()) {
        late_card_ = false;
        refill();
    }
    watch_disc();
    main->sd_inserted = s_.card;
    fade_.step();
    if (switching_ && !fade_.busy() && !fade_.at) {
        // What comes next is loaded in the dark, once the dark is on the screen: the console takes
        // its time over the settings too.
        if (!ready_ && (dark_ || !wait_)) {
            if (next_ == kSettings) { if (!settings_->open()) next_ = kOptions; }
            else if (next_ == kSd) { if (!sd_->open()) next_ = kGrid; }
            else {
                if (s_.set.language != language_ || s_.channels_changed) reword();
                if (s_.proj.wide != wide_) reshape();
            }
            ready_ = true;
        }
        dark_ = true;
        if (wait_-- <= 0 && ready_) {
            switching_ = false;
            screen_ = next_;
            if (screen_ == kAway) { leave = Leave::kTitle; title = settings_->title(); return; }
            if (screen_ == kOptions) options_->open();
            else if (screen_ == kGrid) main->back();
            fade_.in(20);
        }
        return;                                       // as at the start: the screen moves from the next frame
    }
    if (screen_ == kGrid) grid_step(clear);
    else if (screen_ == kBoard) {
        main->step(false);                            // the clock and the channels' pictures go on
        if (board_->step(clear)) { screen_ = kGrid; counted_day_ = 0; main->pulse(false); }
    }
    else if (screen_ == kSd) {
        if (sd_->step(clear) && !switching_) go(kGrid, 10);
    } else if (screen_ == kSettings) {
        if (!switching_ && settings_->step(clear)) {
            if (settings_->title()) go(kAway, 6);
            else go(settings_->to_menu() ? kGrid : kOptions, settings_->to_menu() ? 19 : 10);
        }
    } else {
        const OptionsScreen::Choice c = options_->step();
        if (c == OptionsScreen::kBack) go(kGrid, 19);
        else if (c == OptionsScreen::kSettings) go(kSettings, 137);
    }
}

void Menu::home_step() {
    const HomeMenu::Result r = home_->step();
    if (r == HomeMenu::kClosed) sounds->freeze(false, 20);
    else if (r == HomeMenu::kToMenu) {
        restarting_ = true;
        fade_.out(30);
    }
    if (!restarting_) return;
    fade_.step();
    if (!fade_.busy() && !fade_.at) restart();
}

// The channels' first page again, everything as when the menu has just come up: through the loading
// screen, then with its opening sounds.
void Menu::restart() {
    restarting_ = false;
    home_->shut();
    sounds->clear();
    const bool card = main->sd_inserted;
    if (s_.channels_changed) { slots = load_slots(s_); s_.channels_changed = false; }
    main.reset(new MainScreen(s_, slots));
    counted_day_ = 0;
    main->sd_inserted = card;
    channel.reset(new ChannelScreen(s_, *main, music_));
    options_.reset(new OptionsScreen(s_));
    settings_.reset(new SettingsScreen(s_, music_));
    disc_ = DiscInfo::kEmpty;
    disc_id_.clear();
    read_.reset();
    screen_ = next_ = kGrid;
    switching_ = false;
    fade_ = Fade();
    before_ = 0;
    show_loading();
}

void Menu::go(Screen to, int black) {
    next_ = to;
    ready_ = dark_ = false;
    wait_ = black;
    switching_ = true;
    fade_.out(20);
}

// What is being started goes down in the play record: a channel, or a Wii disc (not a GameCube one).
void Menu::note_start(const Slot& what) {
    if (!what.ch) return;
    const Channel& c = *what.ch;
    if (!c.key.compare(0, 3, "gc:") || !c.key.compare(0, 4, "app:")) return;      // not the Wii Menu's to note
    std::string code, maker;
    if (what.kind == Slot::kDisc) {
        if (s_.disc.state != DiscInfo::kWii || s_.disc.id.size() < 6) return;
        code = s_.disc.id.substr(0, 4);
        maker = s_.disc.id.substr(4, 2);
    } else if (!c.key.compare(0, 5, "game:") && c.key.size() >= 11) {       // a backup: as its disc would be
        code = c.key.substr(5, 4);
        maker = c.key.substr(9, 2);
    } else {
        for (int shift = 24; shift >= 0; shift -= 8) code += (char)(c.id >> shift);
        Bytes group;                                  // the maker, from the title's metadata
        if (s_.nand.read(fmt("/title/%08x/%08x/content/title.tmd", (unsigned)(c.id >> 32), (unsigned)c.id), group, 0x198, 2) && group.size() == 2)
            maker.assign(group.begin(), group.end());
    }
    note_play(s_, c.name, c.line2, code, maker);
}

void Menu::grid_step(bool input) {
    if (switching_) { main->step(false, false, true); return; }       // as it was, while it fades
    const bool away = channel->active(), shown = channel->shown();
    const MainScreen::Choice choice = main->step(input && !away, shown, shown && channel->changing());
    if (away) {
        const ChannelScreen::Event e = channel->step();
        if (e == ChannelScreen::kStart) {
            const Slot& what = slots[channel->slot()];
            leave = Leave::kTitle;
            title = channel->title();
            if (what.ch && from_card(what.ch->key))
                for (const Library::Added& a : s_.library.added())
                    if (a.key == what.ch->key) { leave = Leave::kBackup; backup = a; }
            note_start(what);
        }
        else if (e == ChannelScreen::kStartDisc) { leave = Leave::kDisc; note_start(slots[channel->slot()]); }
        else if (e == ChannelScreen::kStartRiivolution) {      // the disc in the drive, or a backup
            const Slot& what = slots[channel->slot()];
            leave = Leave::kRiivolution;
            backup = {};
            if (what.ch && !what.ch->key.compare(0, 5, "game:"))
                for (const Library::Added& a : s_.library.added())
                    if (a.key == what.ch->key) backup = a;
            note_start(what);
        }
        if ((choice == MainScreen::kEarlier || choice == MainScreen::kLater) && channel->shown()) {   // not one being left
            const int at = main->neighbour(main->chosen, choice == MainScreen::kEarlier ? -1 : 1);
            main->choose(at);
            channel->change(slots[at], at);
        }
    } else if (choice == MainScreen::kOpen) {
        const Slot& s = slots[main->chosen];
        channel->open(s, main->chosen);
    } else if (choice == MainScreen::kOptions) go(kOptions, 6);
    else if (choice == MainScreen::kSdMenu) go(kSd, 10);
    else if (choice == MainScreen::kBoard && board_->open(*main)) screen_ = kBoard, arrived_ = false;
}

void Menu::draw() {
    draw_screen();
    if (shut_) gfx::fill(0, 0, gfx::kW, gfx::kH, std::min(shut_ - 1, 20) * 255 / 20);
}

void Menu::draw_screen() {
    gfx::scene_begin(0xFF);
    if (back_) { back_->draw(); return; }
    if (health_) { if (!black_) health_->draw(); return; }
    if (!loaded_ || !fade_.len) return;
    if (screen_ == kOptions) options_->draw();
    else if (screen_ == kSd) sd_->draw();
    else if (screen_ == kBoard) board_->draw();
    // The pages come out of the dark as the square of what everything else does.
    else if (screen_ == kSettings) settings_->draw(fade_.dir > 0 ? (float)fade_.at / fade_.len : 1);
    else if (channel->active()) channel->draw();
    else { main->draw(); main->draw_balloons(); }
    for (int i = 0; i < kPads; i++) {
        const bool board = screen_ == kBoard && !home_->active();
        cursors_->grab[i] = (board && board_->holds(i)) || (screen_ == kGrid && !home_->active() && main->holds(i));
        Cursors::Pull& q = cursors_->pull[i];
        q.on = board && board_->pulls(i, q.x, q.y, q.dy, q.moving);
    }
    if (home_->active()) { home_->draw(); cursors_->draw(); }
    else if ((screen_ != kGrid || !channel->pointer_hidden()) && !(screen_ == kSettings && settings_->hides_pointer())) cursors_->draw();
    fade_.draw();                                     // over the pointers too
}

}  // namespace mnw
