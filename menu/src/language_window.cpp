// How it behaves is known from the wii-ipl decompilation (tiPredictLang.cpp; see README, Credits).
#include "language_window.h"

namespace mnw {

namespace {
struct Choice { const char* name; int language; bool europe; };
const Choice kChoices[] = {{"PRDC_US_US", kZiEnglishUS, false}, {"PRDC_US_Fre", kZiFrenchUS, false}, {"PRDC_US_Spa", kZiSpanishUS, false},
                           {"PRDC_EU_UK", kZiEnglishUK, true}, {"PRDC_EU_Ger", kZiGerman, true}, {"PRDC_EU_Fre", kZiFrench, true},
                           {"PRDC_EU_Spa", kZiSpanish, true}, {"PRDC_EU_Ita", kZiItalian, true}, {"PRDC_EU_Dut", kZiDutch, true}};
}  // namespace

void LanguageWindow::load(const Arc& keys) {
    lyt_.reset(new Layout(keys, "fs_prdicselwidw_a", s_.files.fonts));
    const std::string base = "fs_prdicselwidw_a_prdc_";
    const char* const state[kStates] = {"normal", "focus-in", "roll_over", "focus-out", "pushed", "toggle-on", "toggle-off"};
    in_ = lyt_->anim_only(base + "fade-in", {"N_PRDCkeytop_all"});
    out_ = lyt_->anim_only(base + "fade-out", {"N_PRDCkeytop_all"});
    const bool europe = s_.set.region == 2;
    buttons_.clear();
    for (const Choice& c : kChoices) {
        if (c.europe != europe) continue;
        Button b;
        b.name = c.name;
        b.language = c.language;
        for (int k = 0; k < kStates; k++) b.a[k] = lyt_->anim_as(base + state[k], {{"P_PRDC_US_US", std::string("P_") + c.name}});
        buttons_.push_back(b);
    }
    for (const char* n : {"N_PRDCkey_JP", europe ? "N_PRDCkey_US" : "N_PRDCkey_EU"}) if (Pane* p = lyt_->pane(n)) p->show(false);
    // The heading, in the console's language.
    static const char* const kEurope[] = {"", "Language", "Sprachauswahl", "Langue", "Elegir idioma", "Lingua", "Taalkeuze"};
    static const char* const kAmerica[] = {"", "Dictionary", "Sprachauswahl", "Dictionnaire", "Diccionario", "Lingua", "Taalkeuze"};
    const int l = s_.set.language >= 1 && s_.set.language <= 6 ? s_.set.language : 1;
    lyt_->set_text("T_PRDC_title", (europe ? kEurope : kAmerica)[l]);
}

void LanguageWindow::open(int language) {
    if (!lyt_) return;
    chosen_ = language;
    for (Button& b : buttons_) b.start(kNormal);
    if (in_) window_.start(in_, 0, (float)in_->frames);
    phase_ = kComing;
    s_.play("WIPL_SE_SYMBOL_PAGE_OPEN");
}

int LanguageWindow::step(bool input) {
    if (phase_ == kAway) return 0;
    window_.next();
    for (Button& b : buttons_) {
        if (!b.play.done()) { b.play.next(); continue; }
        if (b.state == kFocusIn) b.start(kRollOver);
        else if (b.state == kPushed) b.start(kToggleOn);
        else if (b.state == kFocusOut || b.state == kToggleOff) b.start(kNormal);
    }
    if (phase_ == kComing && window_.done()) {        // the one in use lights as the window arrives
        phase_ = kUp;
        for (Button& b : buttons_) if (b.language == chosen_) b.start(kPushed);
    }
    if (phase_ == kGoing && window_.done()) {
        phase_ = kAway;
        return chosen_;
    }
    if (phase_ != kUp || !input) return 0;
    for (Button& b : buttons_) {
        bool over = false, press = false;
        for (const Pointer& p : s_.ptr) {
            if (!p.on || !lyt_->hit(std::string("B_") + b.name, p.x, p.y, s_.proj)) continue;
            over = true;
            if (p.down & kA) press = true;
        }
        if (over && (b.state == kNormal || b.state == kFocusOut || b.state == kToggleOff)) {
            b.start(kFocusIn);
            s_.play("WIPL_SE_CHAR_FOCUS");
        } else if (!over && (b.state == kFocusIn || b.state == kRollOver)) b.start(kFocusOut);
        if (!press) continue;
        chosen_ = b.language;
        for (Button& o : buttons_) if (&o != &b && (o.state == kToggleOn || o.state == kPushed)) o.start(kToggleOff);
        b.start(kPushed);
        phase_ = kGoing;
        if (out_) window_.start(out_, 0, (float)out_->frames);
        s_.play("WIPL_SE_SK_SWITCHING_02");
        break;
    }
    return 0;
}

void LanguageWindow::draw(float alpha) {
    if (phase_ == kAway || !lyt_) return;
    window_.apply();
    for (const Button& b : buttons_) b.play.apply();
    lyt_->draw(s_.proj, Mtx(), alpha);
}

}  // namespace mnw
