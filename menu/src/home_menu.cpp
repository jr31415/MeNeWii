#include "home_menu.h"

#include <algorithm>
#include <cmath>

#include "sysconf.h"

namespace mnw {

namespace {
const char* const kName = "th_HomeBtn_d";
// Where the two bars answer to the pointer, in pixels from the top, as found by trying the console.
constexpr float kTopEdge = 76, kBottomEdge = 336;
constexpr int kSearchFor = 30 * 60;                   // frames the remotes are waited for, at most
constexpr int kLamps = 110;
constexpr int kDisconnecting = 100;                   // ...the first of them with "Disconnecting..."
constexpr int kLeaveAfter = 24;                       // frames from "Yes" to the screen's darkening
constexpr int kSpeakAfter = 30;                       // frames from a remote's chime on the TV to the one in its hand
// The tick for a button pointed at, and for a press that changes nothing.
const char* const kTick = "HOMESE_NOTHING_DONE";

// The messages are a table of the console's own: UTF-16, a column for each language, the fields
// in quotes and parted by tabs.
std::vector<std::vector<std::string>> read_table(const Bytes& b) {
    std::vector<std::vector<std::string>> rows(1);
    std::string field;
    bool quoted = false;
    for (size_t i = 2; i + 1 < b.size(); i += 2) {
        const u32 c = (u32)(b[i] << 8 | b[i + 1]);
        if (c == '"') quoted = !quoted;
        else if (c == '\t' && !quoted) { rows.back().push_back(field); field.clear(); }
        else if (c == '\n' && !quoted) { rows.back().push_back(field); field.clear(); rows.emplace_back(); }
        else if (c != '\r') put_utf8(field, c);
    }
    return rows;
}
}  // namespace

HomeMenu::HomeMenu(Shared& s) : s_(s) {}

void HomeMenu::load() {
    if (lyt_) return;
    // The screen and its words are in the language's archive, the rest in the common one.
    const Arc both = std::make_shared<Archive>(*s_.files.local("homeBtn1"), *s_.files.layout("homeBtn1"));
    lyt_.reset(new Layout(both, kName, s_.files.fonts));
    const auto table = read_table(s_.files.file("homebutton/home.csv"));
    auto message = [&](size_t row) {
        const size_t l = (size_t)std::max(0, s_.set.language);
        return row < table.size() && l < table[row].size() ? table[row][l] : std::string();
    };
    waiting_text_ = message(0);
    disconnecting_text_ = message(1);
    question_ = message(2);

    auto file = [](const std::string& n) { return std::string(kName) + "_" + n; };
    auto whole = [&](const char* n) { return lyt_->anim(file(n)); };
    auto some = [&](const char* n, const std::vector<std::string>& panes) { return lyt_->anim_only(file(n), panes); };
    strt_ = whole("hmMenu_strt");
    fnsh_ = whole("hmMenu_fnsh");
    // The library moves each group of panes with its own animation.
    const std::vector<std::string> below = {"bar_10", "tx_cntrl_00", "tx_cntrl_01"};
    bar_in_ = some("optn_bar_psh", below);
    bar_out_ = some("close_bar_psh", below);
    rise_ = some("cntrl_up", {"N_cntrl_00", "bar_00", "N_cntBtn_all"});
    widen_ = some("cntrl_wndw_opn", {"W_cntrl_00", "N_opton_all"});
    sink_ = some("cntrl_dwn", {"N_cntrl_00", "bar_00", "N_cntBtn_all", "W_cntrl_00", "N_opton_all"});
    ask_in_ = whole("cmn_msg_in");
    ask_out_ = whole("cmn_msg_out");
    search_in_ = whole("link_msg_in");
    search_out_ = whole("link_msg_out");
    lamps_ = some("12btn_on", {"12btn_on_00", "12btn_on_01"});        // it has keys for a text too: not those
    buttons_[kWiiMenu] = {whole("cntBtn_in"), whole("cntBtn_out"), whole("cntBtn_psh"), Play(), false};
    buttons_[kTopBar] = {whole("hmMenu_bar_in"), whole("hmMenu_bar_out"), whole("hmMenu_bar_psh"), Play(), false};
    buttons_[kBottomBar] = {whole("optn_bar_in"), whole("optn_bar_out"), nullptr, Play(), false};

    const char* const panel[] = {"00", "01", "10", "11", "20"};
    for (int i = 0; i < 5; i++) {
        const std::string n = panel[i];
        const std::vector<std::string> own = {"N_optnBtn_" + n, "optnBtn_" + n + "_L", "optnBtn_" + n + "_M", "optnBtn_" + n + "_R",
                                              "sound_icon_" + n.substr(1), "tx_optnBtn_" + n, "cntrl_00", "sound_on_00"};
        buttons_[kLess + i] = {some("optn_btn_in", {own[0]}), some("optn_btn_out", {own[0]}), some("optn_btn_psh", own), Play(), false};
        if (i == 2 || i == 3) {                       // the two rumble buttons: one of them is the chosen one
            const std::vector<std::string> face = {own[1], own[2], own[3]};
            chosen_[i - 2] = some("vb_btn_wht_psh", own);
            unchosen_[i - 2] = some("vb_btn_ylw_psh", face);
            again_[i - 2] = some("vb_btn_ylw_ylw", own);
        }
    }
    for (int i = 0; i < 2; i++) {
        const std::vector<std::string> own = i ? std::vector<std::string>{"N__BtnB", "BtnB_Ac0", "BtnB_Ac1", "BtnB_Ac2"}
                                               : std::vector<std::string>{"N_BtnA", "BtnA_Ac0", "BtnA_Ac1", "BtnA_Ac2"};
        buttons_[kYes + i] = {some("cmn_msg_btn_in", {own[0]}), some("cmn_msg_btn_out", {own[0]}), some("cmn_msg_btn_psh", own), Play(), false};
    }
    for (int i = 0; i < 10; i++) {
        const std::vector<std::string> bar = {fmt("vol_%02d", i)};
        lit_[i] = some("sound_ylw", bar);
        unlit_[i] = some("sound_gry", bar);
    }
    for (int i = 0; i < 4; i++) {
        std::vector<std::string> own = {fmt("btryCase_%02d", i), fmt("tx_plyr_%02d", i)};
        for (int k = 0; k < 4; k++) own.push_back(fmt("btryPwr_%02d_%d", i, k));
        player_on_[i] = some("btry_wht", own);
        player_off_[i] = some("btry_gry", own);
        player_low_[i] = some("btry_red", own);
    }
    // The striped backdrop is for programs that have nothing to show behind; here the screen is seen, dimmed.
    if (Pane* p = lyt_->pane("back_02")) p->gone = true;
    // No letter has arrived: nothing here keeps track of them yet.
    if (Pane* p = lyt_->pane("let_icn_00")) p->show(false);
}

bool HomeMenu::open() {
    try { load(); } catch (const std::exception&) { lyt_.reset(); return false; }
    if (!strt_ || !fnsh_) return false;
    const Sysconf c(s_.nand);
    volume_ = std::min(10, (int)std::lround(c.number("BT.SPKV", 0x58) / 12.7f));
    rumble_ = c.number("BT.MOT", 1) != 0;
    for (Button& b : buttons_) { b.p = Play(); b.on = false; }
    bar_play_ = panel_play_ = dialog_ = search_ = lamps_play_ = Play();
    widening_ = false;
    for (int i = 0; i < 2; i++) {                     // as each was left by its last change
        const bool mine = (i == 0) == rumble_;
        const Anim* a = mine ? chosen_[i] : unchosen_[i];
        if (a) rumble_play_[i].start(a, (float)(a->frames - 1), (float)(a->frames - 1));
    }
    lyt_->set_text("T_Dialog", question_);
    lyt_->set_text("T_msg_00", waiting_text_);
    lyt_->set_text("T_msg_01", disconnecting_text_);
    phase_ = kComing;
    for (int i = 0; i < 4; i++) { connected_[i] = s_.ptr[i].connected; speak_in_[i] = 0; }
    joined_ = false;
    panel_ = kShut;
    t_ = 0;
    menu_.start(strt_, -5, (float)(strt_->frames - 1));
    if (Sounds* s = s_.sounds) s->freeze(true, 20);      // what is playing waits; asked before the menu's own sound
    sound("HOMESE_HOME_BUTTON");
    return true;
}

bool HomeMenu::offered(int b) const {
    if (phase_ == kAsking) return b == kYes || b == kNo;
    if (phase_ != kUp) return false;
    if (panel_ == kShut) return b == kWiiMenu || b == kTopBar || b == kBottomBar;
    if (panel_ == kOpen) return b == kBottomBar || (b >= kLess && b <= kReconnect);
    return false;
}

bool HomeMenu::under(int b, const Pointer& p) {
    static const char* const kBound[] = {"B_btnL_00", nullptr, nullptr, "B_optnBtn_00", "B_optnBtn_01", "B_optnBtn_10", "B_optnBtn_11",
                                         "B_optnBtn_20", "B_BtnA", "B_BtnB"};
    if (b == kTopBar) return p.y < kTopEdge;
    if (b == kBottomBar) return p.y >= kBottomEdge;
    return lyt_->hit(kBound[b], p.x, p.y, s_.proj);
}

void HomeMenu::point() {
    for (int b = 0; b < kButtons; b++) {
        if (!offered(b)) continue;
        Button& u = buttons_[b];
        const bool on = s_.any([&](const Pointer& p) { return under(b, p); });
        if (on != u.on) {
            u.on = on;
            // With the panel up, the bar below has animations of its own.
            if (b == kBottomBar && panel_ == kOpen)
                u.p.once(lyt_->anim(std::string(kName) + (on ? "_close_bar_in" : "_close_bar_out")));
            else u.p.once(on ? u.over : u.off);
            if (on) s_.hover(kTick, [&](const Pointer& p) { return under(b, p); });
        }
        if (on && s_.pressed(kA, [&](const Pointer& p) { return under(b, p); })) { press(b); return; }
    }
}

void HomeMenu::press(int b) {
    Button& u = buttons_[b];
    switch (b) {
    case kWiiMenu:
        u.p.once(u.press);
        phase_ = kMenuPressed;
        sound("HOMESE_SELECT");
        break;
    case kTopBar: close(); break;
    case kBottomBar:
        if (panel_ == kShut) open_panel(); else close_panel();
        break;
    case kLess: case kMore:
        u.p.once(u.press);
        set_volume(volume_ + (b == kMore ? 1 : -1));
        break;
    case kOn: case kOff: set_rumble(b == kOn); break;
    case kReconnect:
        u.p.once(u.press);
        panel_ = kSearching;
        search_t_ = 0;
        joined_ = false;
        search_.once(search_in_);
        sound("HOMESE_SELECT");
        sound("HOMESE_START_CONNECT_WINDOW");
        break;
    case kYes: case kNo:
        u.p.once(u.press);
        answer_ = b;
        phase_ = kAnswered;
        t_ = 0;
        sound(b == kYes ? "HOMESE_GOTO_MENU" : "HOMESE_CANCEL");
        break;
    }
}

void HomeMenu::close() {
    buttons_[kTopBar].p.once(buttons_[kTopBar].press);
    phase_ = kClosePressed;
    t_ = 0;
    save();
    if (s_.speakers_off) s_.speakers_off();
    sound("HOMESE_RETURN_APP");
}

void HomeMenu::open_panel() {
    panel_ = kOpening;
    widening_ = false;
    buttons_[kBottomBar].p = Play();
    bar_play_.once(bar_in_);
    panel_play_.once(rise_);
    search_ = lamps_play_ = Play();
    sound("HOMESE_SELECT");
}

void HomeMenu::close_panel() {
    panel_ = kClosing;
    buttons_[kBottomBar].p = Play();
    bar_play_.once(bar_out_);
    panel_play_.once(sink_);
    // The connection window's animation is over: applied on top, it would keep the settings in sight.
    search_ = lamps_play_ = Play();
    save();
    sound("HOMESE_CLOSE_CONTROLLER");
}

void HomeMenu::end_search() {
    panel_ = kSearchOver;
    if (search_t_ >= kDisconnecting && s_.search_remotes) s_.search_remotes(false);
    search_.once(search_out_);
    lamps_play_ = Play();
    if (Pane* p = lyt_->pane("12btn_on_00")) p->alpha(0);
    if (Pane* p = lyt_->pane("12btn_on_01")) p->alpha(0);
    sound("HOMESE_END_CONNECT_WINDOW");
}

// The press that reaches an end says so, one past it only ticks; the remotes beep at every press.
void HomeMenu::set_volume(int v) {
    const bool more = v > volume_;
    if (v < 0 || v > 10) sound(kTick);
    else {
        volume_ = v;
        const bool end = v == 0 || v == 10;
        sound(more ? end ? "HOMESE_VOLUME_PLUS_LIMIT" : "HOMESE_VOLUME_PLUS" : end ? "HOMESE_VOLUME_MINUS_LIMIT" : "HOMESE_VOLUME_MINUS");
    }
    for (int i = 0; i < 4; i++) if (s_.ptr[i].connected) speak(i, "volume");
}

u8 HomeMenu::speaker_level() const { return (u8)(volume_ * 12.7f); }

// A sound in a remote's own speaker: the console ships these as bare 16-bit samples at 6000 Hz.
void HomeMenu::speak(int pad, const std::string& name) {
    if (!s_.speak || !volume_) return;
    try {
        const Arc a = s_.files.arc("homebutton/speakerse.arc");
        for (const auto& f : a->files)
            if (f.name.find(name + ".bwav") != std::string::npos) {
                s_.speak(pad, std::make_shared<const Bytes>(f.data.p, f.data.p + f.data.n), speaker_level());
                return;
            }
    } catch (const std::exception&) {}                   // without it the remote stays quiet
}

// A remote that comes back while the menu is up: its chime on the TV, then the one in its own speaker.
void HomeMenu::watch_remotes() {
    static const char* const kChime[4] = {"HOMESE_CONNECTED", "HOMESE_CONNECTED2", "HOMESE_CONNECTED3", "HOMESE_CONNECTED4"};
    for (int i = 0; i < 4; i++) {
        const bool there = s_.ptr[i].connected;
        if (there && !connected_[i]) {
            sound(kChime[i]);
            speak_in_[i] = kSpeakAfter;
            if (panel_ == kSearching) joined_ = true;
        }
        connected_[i] = there;
        if (speak_in_[i] && !--speak_in_[i] && there) speak(i, fmt("connect%d", i + 1));
    }
}

void HomeMenu::set_rumble(bool on) {
    const int now = on ? 0 : 1;
    if (on == rumble_) { rumble_play_[now].once(again_[now]); sound(kTick); return; }
    rumble_ = on;
    rumble_play_[now].once(chosen_[now]);
    rumble_play_[1 - now].once(unchosen_[1 - now]);
    s_.set.rumble = on;
    sound(on ? "HOMESE_VIBE_ON" : "HOMESE_VIBE_OFF");
}

// The volume of the remotes' speakers and their rumble are settings of the console's.
void HomeMenu::save() {
    const Sysconf c(s_.nand);
    std::map<std::string, Bytes> changes;
    const u8 speaker = speaker_level(), motor = rumble_ ? 1 : 0;
    // A volume set elsewhere may lie between two steps: it stays unless the step was changed.
    if (c.bytes("BT.SPKV").n == 1 && std::min(10, (int)std::lround(c.number("BT.SPKV", 0) / 12.7f)) != volume_) changes["BT.SPKV"] = Bytes{speaker};
    if (c.bytes("BT.MOT").n == 1 && c.number("BT.MOT", 1) != motor) changes["BT.MOT"] = Bytes{motor};
    if (!changes.empty() && s_.save_settings) s_.save_settings(changes);
}

// B goes back a step, as HOME does; HOME on the first screen closes the menu.
void HomeMenu::keys() {
    const u32 down = s_.down();
    if (!(down & (kB | kHome))) return;
    if (phase_ == kAsking) press(kNo);
    else if (phase_ != kUp) return;
    else if (panel_ == kSearching) end_search();
    else if (panel_ == kOpen) close_panel();
    else if (panel_ == kShut && (down & kHome)) close();
}

HomeMenu::Result HomeMenu::step() {
    if (!active()) return kNothing;
    menu_.next();
    bar_play_.next();
    panel_play_.next();
    dialog_.next();
    search_.next();
    lamps_play_.next();
    for (Play& p : rumble_play_) p.next();
    for (Button& b : buttons_) b.p.next();
    t_++;
    switch (phase_) {
    case kComing:
        if (menu_.done()) phase_ = kUp;
        break;
    case kClosePressed:
        if (buttons_[kTopBar].p.done()) { phase_ = kGoing; menu_.once(fnsh_); }
        break;
    case kGoing:
        if (menu_.done()) { phase_ = kAway; return kClosed; }
        break;
    case kMenuPressed:
        if (buttons_[kWiiMenu].p.done()) {
            phase_ = kAsking;
            for (int b : {(int)kYes, (int)kNo}) { buttons_[b].on = false; buttons_[b].p = Play(); }
            dialog_.once(ask_in_);
        }
        break;
    case kAnswered:
        if (answer_ == kYes) {
            if (t_ >= kLeaveAfter) { phase_ = kLeaving; save(); return kToMenu; }
        } else if (buttons_[kNo].p.done()) {
            phase_ = kUp;
            buttons_[kWiiMenu].on = false;
            buttons_[kWiiMenu].p.once(buttons_[kWiiMenu].off);
            dialog_.once(ask_out_);
        }
        break;
    default: break;
    }
    if (panel_ == kOpening && !widening_ && panel_play_.done()) {
        widening_ = true;
        panel_play_.once(widen_);
    } else if (panel_ == kOpening && panel_play_.done() && bar_play_.done()) {
        panel_ = kOpen;
        buttons_[kBottomBar].on = true;               // it was pressed, so the pointer is on it
        for (int b = kLess; b <= kReconnect; b++) { buttons_[b].on = false; buttons_[b].p = Play(); }
    } else if (panel_ == kClosing && panel_play_.done() && bar_play_.done()) {
        panel_ = kShut;
        for (int b : {(int)kWiiMenu, (int)kTopBar, (int)kBottomBar}) { buttons_[b].on = false; buttons_[b].p = Play(); }
        bar_play_ = panel_play_ = Play();
    } else if (panel_ == kSearching) {
        if (++search_t_ == kDisconnecting && s_.search_remotes) s_.search_remotes(true);
        if (search_t_ == kLamps) lamps_play_.start(lamps_);              // they blink once the words say what to press
        // The window stays up for more remotes until one that is back presses a button.
        if (search_t_ >= kSearchFor || (joined_ && s_.down())) { end_search(); watch_remotes(); return kNothing; }
    } else if (panel_ == kSearchOver && search_.done()) {
        panel_ = kOpen;
        buttons_[kReconnect].on = false;
    }
    watch_remotes();
    keys();
    point();
    return kNothing;
}

void HomeMenu::players() {
    for (int i = 0; i < 4; i++) {
        const Pointer& p = s_.ptr[i];
        const Anim* a = !p.connected ? player_off_[i] : p.battery <= 1 ? player_low_[i] : player_on_[i];
        if (a) a->apply(0);
        for (int k = 0; k < 4; k++)
            if (Pane* q = lyt_->pane(fmt("btryPwr_%02d_%d", i, k))) q->show(p.connected && k < p.battery);
    }
}

void HomeMenu::draw() {
    if (!active()) return;
    // Each animation leaves the panes it moves as they are, so the later ones go on top.
    menu_.apply();
    bar_play_.apply();
    // What the panel has done stays done: the rise under the window's opening.
    if (widening_ && panel_ != kShut && panel_ != kClosing && rise_) rise_->apply((float)(rise_->frames - 1));
    panel_play_.apply();
    for (Play& p : rumble_play_) p.apply();
    for (Button& b : buttons_) b.p.apply();
    // The way out moves what pointing has moved too, such as the remote at the bottom: it has the last word.
    if (phase_ == kGoing) menu_.apply();
    for (int i = 0; i < 10; i++)
        if (const Anim* a = i < volume_ ? lit_[i] : unlit_[i]) a->apply(0);
    players();
    dialog_.apply();
    search_.apply();
    lamps_play_.apply();
    lyt_->draw(s_.proj);
}

}  // namespace mnw
