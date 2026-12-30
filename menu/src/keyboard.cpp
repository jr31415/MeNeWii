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
constexpr int kEraseFirst = 36, kEraseEvery = 9;      // Backspace held down
constexpr int kTapTime = 90;                          // the keypad takes a letter as final this long after the last press

// (U+E057 is the console font's own sign for a space.)
const char* const kSpaceZero = "\xEE\x81\x97" "0";      // key 10
const char* const kDigits[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "", "0"};
const char* const kModes[] = {"Abc", "abc", "ABC", "123"};
// By the console's language: the dictionary's name, the signs' first page and the word that shuts them.
const char* const kCodes[] = {"", "EN", "DE", "FR", "ES", "IT", "NL"};
const int kSigns[] = {0, 0, 0, 1, 2, 1, 3};
const char* const kClose[] = {"Close", "Close", "Schließen", "Fermer", "Cerrar", "Chiudi", "Sluiten"};

// The kana table, row by row, and the keypad's kana keys. 9 is the key that marks the last one.
const char32_t kTable[] = U"あかさたなはまやらわいきしちにひみゆりをうくすつぬふむよるんえけせてねへめ！れ、おこそとのほも？ろ。";
const char32_t* const kKanaTaps[] = {U"あいうえおぁぃぅぇぉ", U"かきくけこ", U"さしすせそ", U"たちつてとっ", U"なにぬねの", U"はひふへほ",
                                     U"まみむめも", U"やゆよゃゅょ", U"らりるれろ", U"", U"わをんゎー", U"、。！？"};
const char32_t* const kKanaLabels[] = {U"あ", U"か", U"さ", U"た", U"な", U"は", U"ま", U"や", U"ら", U"", U"わをん", U"、。！？"};
// The Japanese keypad's letters are not the others': each key goes on to the small ones, and there are
// signs at either end.
const char32_t* const kJapanTaps[] = {U"@./_-1", U"ABCabc2", U"DEFdef3", U"GHIghi4", U"JKLjkl5", U"MNOmno6", U"PQRSpqrs7", U"TUVtuv8",
                                      U"WXYZwxyz9", U"", U" 0", U",.!?: "};
const char* const kJapanLabels[] = {"@1_", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", ("\xEE\x81\x97" "0"), ",.!?"};
const char* const kJapanDigits[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", ",", "0", "*"};
const char* const kKanaModes[] = {"あいう", "アイウ", "Abc", "123"};

// A kana's forms: itself, voiced, half voiced and small ('.' where there is none).
const char32_t* const kForms[] = {U"あ..ぁ", U"い..ぃ", U"うゔ.ぅ", U"え..ぇ", U"お..ぉ", U"かが..", U"きぎ..", U"くぐ..", U"けげ..", U"こご..",
    U"さざ..", U"しじ..", U"すず..", U"せぜ..", U"そぞ..", U"ただ..", U"ちぢ..", U"つづ.っ", U"てで..", U"とど..", U"はばぱ.", U"ひびぴ.",
    U"ふぶぷ.", U"へべぺ.", U"ほぼぽ.", U"や..ゃ", U"ゆ..ゅ", U"よ..ょ", U"わ..ゎ"};
enum { kPlainForm, kVoiced, kHalfVoiced, kSmall };

// Katakana is hiragana moved up.
u32 script(u32 c, bool kata) { return kata && c >= 0x3041 && c <= 0x3096 ? c + 0x60 : c; }

// The form the key for `form` makes of c, or 0: it goes there, and from there back to the plain one.
u32 marked(u32 c, int form) {
    const bool kata = c >= 0x30A1 && c <= 0x30F6;
    const u32 h = kata ? c - 0x60 : c;
    for (const char32_t* f : kForms)
        for (int i = 0; i < 4; i++)
            if ((u32)f[i] == h) return f[form] == U'.' ? 0 : script((u32)f[i == form ? kPlainForm : form], kata);
    return 0;
}

// The keypad's key goes round them all: plain, small, voiced, half voiced.
u32 next_form(u32 c) {
    const bool kata = c >= 0x30A1 && c <= 0x30F6;
    const u32 h = kata ? c - 0x60 : c;
    const int order[4] = {kPlainForm, kSmall, kVoiced, kHalfVoiced};
    for (const char32_t* f : kForms)
        for (int i = 0; i < 4; i++)
            if ((u32)f[order[i]] == h)
                for (int k = 1; k < 4; k++)
                    if (f[order[(i + k) % 4]] != U'.') return script((u32)f[order[(i + k) % 4]], kata);
    return 0;
}

struct Spelling { const char* roma; const char32_t* kana; };
const Spelling kRomaji[] = {
    {"a", U"あ"}, {"i", U"い"}, {"u", U"う"}, {"e", U"え"}, {"o", U"お"},
    {"ka", U"か"}, {"ki", U"き"}, {"ku", U"く"}, {"ke", U"け"}, {"ko", U"こ"}, {"kya", U"きゃ"}, {"kyu", U"きゅ"}, {"kyo", U"きょ"},
    {"ga", U"が"}, {"gi", U"ぎ"}, {"gu", U"ぐ"}, {"ge", U"げ"}, {"go", U"ご"}, {"gya", U"ぎゃ"}, {"gyu", U"ぎゅ"}, {"gyo", U"ぎょ"},
    {"sa", U"さ"}, {"si", U"し"}, {"shi", U"し"}, {"su", U"す"}, {"se", U"せ"}, {"so", U"そ"},
    {"sha", U"しゃ"}, {"shu", U"しゅ"}, {"she", U"しぇ"}, {"sho", U"しょ"}, {"sya", U"しゃ"}, {"syu", U"しゅ"}, {"syo", U"しょ"},
    {"za", U"ざ"}, {"zi", U"じ"}, {"ji", U"じ"}, {"zu", U"ず"}, {"ze", U"ぜ"}, {"zo", U"ぞ"},
    {"ja", U"じゃ"}, {"ju", U"じゅ"}, {"je", U"じぇ"}, {"jo", U"じょ"}, {"zya", U"じゃ"}, {"zyu", U"じゅ"}, {"zyo", U"じょ"},
    {"ta", U"た"}, {"ti", U"ち"}, {"chi", U"ち"}, {"tu", U"つ"}, {"tsu", U"つ"}, {"te", U"て"}, {"to", U"と"},
    {"cha", U"ちゃ"}, {"chu", U"ちゅ"}, {"che", U"ちぇ"}, {"cho", U"ちょ"}, {"tya", U"ちゃ"}, {"tyu", U"ちゅ"}, {"tyo", U"ちょ"},
    {"da", U"だ"}, {"di", U"ぢ"}, {"du", U"づ"}, {"de", U"で"}, {"do", U"ど"},
    {"na", U"な"}, {"ni", U"に"}, {"nu", U"ぬ"}, {"ne", U"ね"}, {"no", U"の"}, {"nya", U"にゃ"}, {"nyu", U"にゅ"}, {"nyo", U"にょ"}, {"nn", U"ん"},
    {"ha", U"は"}, {"hi", U"ひ"}, {"hu", U"ふ"}, {"fu", U"ふ"}, {"he", U"へ"}, {"ho", U"ほ"}, {"hya", U"ひゃ"}, {"hyu", U"ひゅ"}, {"hyo", U"ひょ"},
    {"fa", U"ふぁ"}, {"fi", U"ふぃ"}, {"fe", U"ふぇ"}, {"fo", U"ふぉ"},
    {"ba", U"ば"}, {"bi", U"び"}, {"bu", U"ぶ"}, {"be", U"べ"}, {"bo", U"ぼ"}, {"bya", U"びゃ"}, {"byu", U"びゅ"}, {"byo", U"びょ"},
    {"pa", U"ぱ"}, {"pi", U"ぴ"}, {"pu", U"ぷ"}, {"pe", U"ぺ"}, {"po", U"ぽ"}, {"pya", U"ぴゃ"}, {"pyu", U"ぴゅ"}, {"pyo", U"ぴょ"},
    {"ma", U"ま"}, {"mi", U"み"}, {"mu", U"む"}, {"me", U"め"}, {"mo", U"も"}, {"mya", U"みゃ"}, {"myu", U"みゅ"}, {"myo", U"みょ"},
    {"ya", U"や"}, {"yu", U"ゆ"}, {"yo", U"よ"},
    {"ra", U"ら"}, {"ri", U"り"}, {"ru", U"る"}, {"re", U"れ"}, {"ro", U"ろ"}, {"rya", U"りゃ"}, {"ryu", U"りゅ"}, {"ryo", U"りょ"},
    {"wa", U"わ"}, {"wi", U"うぃ"}, {"we", U"うぇ"}, {"wo", U"を"}, {"vu", U"ゔ"},
    {"xa", U"ぁ"}, {"xi", U"ぃ"}, {"xu", U"ぅ"}, {"xe", U"ぇ"}, {"xo", U"ぉ"}, {"xya", U"ゃ"}, {"xyu", U"ゅ"}, {"xyo", U"ょ"}, {"xtu", U"っ"},
    {"la", U"ぁ"}, {"li", U"ぃ"}, {"lu", U"ぅ"}, {"le", U"ぇ"}, {"lo", U"ぉ"}, {"lya", U"ゃ"}, {"lyu", U"ゅ"}, {"lyo", U"ょ"}, {"ltu", U"っ"}};

const char32_t* spelled(const std::string& roma) {
    for (const Spelling& s : kRomaji) if (roma == s.roma) return s.kana;
    return nullptr;
}
bool begins(const std::string& roma) {
    for (const Spelling& s : kRomaji) if (std::string(s.roma).compare(0, roma.size(), roma) == 0) return true;
    return false;
}

bool lower(u32 c) { return c >= 'a' && c <= 'z'; }
bool upper(u32 c) { return c >= 'A' && c <= 'Z'; }
bool letter(u32 c) { return lower(c) || upper(c); }
std::string utf8(u32 c) { std::string s; put_utf8(s, c); return s; }
}  // namespace

Keyboard::Keyboard(Shared& s) : s_(s), signs_(s), bar_of_words_(s), languages_(s) {}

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
        signs_.load(a);
        bar_of_words_.load(a);
        languages_.load(a);
        for (const char* n : {"N_modeSelect_kr", "P_key_LF", "P_key_HENKAN",
                              "W_JP_Chng_sign", "P_Gkey_00", "P_Gkey_11", "P_Gkey_22", "P_Gkey_33", "P_Gkey_44", "P_Gkey_LF", "P_Gkey_HENKAN"})
            if (Pane* p = keys_->pane(n)) p->show(false);
        for (const char* n : {"N_CP_LF_all", "N_othersBT_JP", "P_HENKAN_JP"})
            if (Pane* p = pad_->pane(n)) p->show(false);
        japan_ = s_.set.region == 0;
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

        auto button = [](Do what, int n, Layout* l, const std::string& pane, const std::string& bound, const std::string& stem, const std::string& model) {
            Button b;
            b.what = what; b.n = n; b.lyt = l; b.pane = pane; b.bound = bound; b.stem = stem; b.model = model;
            return b;
        };
        tools_.clear();
        const char* const bar[] = {"BT_cancel", "BT_confirm", "kyChng_QWERTY", "kyChng_CP"};
        for (int i = 0; i < 4; i++) {
            const std::string name = bar[i];
            tools_.push_back(button((Do)(kQuit + i), 0, bar_.get(), "P_" + name, "B_" + name, "fs_vk_toolbar_a", name[0] == 'B' ? "P_BT_cancel" : "P_kyChng_QWERTY"));
        }
        const std::string key = "fs_vk_ascii_keytop_a";
        auto top = [&](Do what, int n, const std::string& name, const std::string& model) {
            return button(what, n, keys_.get(), "P_" + name, "B_" + name, key, "P_" + model);
        };
        typewriter_.clear();
        for (int i = 0; i < 50; i++) typewriter_.push_back(top(kChar, i, fmt("key_%02d", i), "key_00"));
        typewriter_.push_back(top(kDelete, 0, "key_DELETE", "key_DELETE"));
        typewriter_.push_back(top(kShift, 0, "key_SHIFT", "key_SHIFT"));
        typewriter_.push_back(top(kCaps, 0, "key_CAPS", "key_CAPS"));
        typewriter_.push_back(top(kSpace, 0, "key_SPACE", "key_SPACE"));
        typewriter_.push_back(top(kEnter, 0, "key_LF", "key_LF"));
        // A memo's two more: the dictionary and the signs.
        const char* const more[] = {"USEU_prdc_lang", "USEU_Chng_sign"};
        for (int i = 0; i < 2; i++) typewriter_.push_back(button(i ? kSign : kPredict, 0, keys_.get(), std::string("W_") + more[i], std::string("B_") + more[i], key, std::string("W_") + more[i]));
        grid_.clear();
        for (int i = 0; i < 56; i++)                  // five rows of eleven, the first column not used; the long mark
            if (i == 55 || i % 11) grid_.push_back(top(kKana, i, fmt("Gkey_%02d", i), i == 55 ? "Gkey_55" : "Gkey_00"));
        grid_.push_back(top(kDelete, 0, "Gkey_DELETE", "Gkey_DELETE"));
        grid_.push_back(top(kSpace, 0, "Gkey_SPACE", "Gkey_SPACE"));
        const char* const mark[] = {"Gkey_dakuten", "Gkey_handaku", "Gkey_komoji"};
        for (int i = 0; i < 3; i++) grid_.push_back(top(kMark, kVoiced + i, mark[i], mark[i]));
        // These two and the typewriter's three have their pictures and their bounds named apart from the rest.
        grid_.push_back(top(kScript, 0, "hiragana", "hiragana"));
        grid_.push_back(top(kScript, 1, "katakana", "katakana"));
        const char* const roma[] = {"Mode_direct", "Mode_roma_hira", "Mode_roma_kata"};
        for (int i = 0; i < 3; i++) typewriter_.push_back(top(kRoma, i, roma[i], "Mode_direct"));
        tabs_.clear();
        const char* const tab[] = {"JP_Chng_ABC", "JP_Chng_KANA"};
        for (int i = 0; i < 2; i++) tabs_.push_back(button(kTab, i, keys_.get(), std::string("W_") + tab[i], std::string("B_") + tab[i], key, std::string("W_") + tab[i]));
        keypad_.clear();
        auto round = [&](Do what, int n, const std::string& name, const std::string& model) {
            return button(what, n, pad_.get(), "W_" + name, "B_" + name, "fs_vk_cellphone_a", "W_" + model);
        };
        for (int i = 0; i <= 11; i++) keypad_.push_back(round(kPad, i, fmt("CPkey_%02d", i), "CPkey_00"));
        keypad_.push_back(round(kDelete, 0, "CPkey_DELETE", "CPkey_00"));
        for (int i = 0; i < 4; i++) keypad_.push_back(round(kPadMode, i, fmt("ChngTag_%02d", i), "ChngTag_00"));
        keypad_.push_back(round(kPadCase, 0, "smlCptChngeBT", "smlCptChngeBT"));
        keypad_.push_back(round(kSpace, 0, "spaceBT_JP", "CPkey_00"));
        keypad_.push_back(round(kEnter, 0, "CPkey_LF", "CPkey_00"));
        keypad_.push_back(round(kPredict, 0, "prdcModeBT_EU", "prdcModeBT_EU"));
        keypad_.push_back(round(kSign, 0, "othersBT_EU", "prdcModeBT_EU"));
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
    page_ = f.page;
    // "Back" keeps what was written, "Quit" does not. (On a memo the Dutch console says "Stoppen", another message.)
    bar_->set_text("T_BT_cancel", s_.files.text(page_ ? (s_.set.language == 6 ? 38 : 35) : 37));
    masked_ = f.masked;
    box_ = (two_lines_ ? two_line_ : one_line_).get();
    const bool own = korea_ && !two_lines_;
    text_pane_ = own ? "T_2l_TextBoxKOR" : "T_2l_TextBox";
    title_pane_ = own ? "T_title_textKOR" : "T_title_text";
    line_ = utf8_chars(f.text);
    max_ = f.max;
    digits_ = f.digits;
    dot_ = f.dot;
    groups_ = f.number_groups;
    mail_ = f.mail;
    if (Pane* p = one_line_->pane("N_separateBarAll")) p->show(groups_);
    // The box of two lines writes in grey; an address is written in the other box's blue.
    if (Pane* p = two_line_->pane("T_2l_TextBox")) p->ctop = p->cbottom = mail_ ? 0x0072FFFF : 0x404040FF;
    confirmed_ = false;
    shift_ = caps_ = false;
    // The bar of words is a memo's, and a Japanese or Korean console's dictionary is another one.
    has_words_ = page_ && !japan_ && !korea_ && s_.words && s_.words->possible();
    word_.clear();
    offers_.clear();
    languages_.shut();
    // A memo's keyboard comes up as it was left, whenever that was.
    memo_ = page_ && !japan_ && !korea_;
    const MemoKeys& left = s_.memo_keys;
    const bool open = has_words_ && left.words && s_.words->ready();
    if (has_words_ && left.words) has_words_ = open;
    bar_of_words_.reset(open);
    phone_ = digits_ || (memo_ && !left.page);
    mode_ = digits_ ? 3 : memo_ ? left.pad_mode : 0;
    jp_ = japan_ && f.kana;
    abc_ = !jp_;
    kata_ = false;
    roma_ = jp_ ? 1 : 0;
    pending_.clear();
    tap_key_ = -1;
    erasing_ = 0;
    eraser_ = -1;
    key_held_ = 0;
    for (auto* list : lists())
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
        if (Pane* p = bar_->pane(n)) p->show(!digits_ && !korea_ && !mail_);
    for (Button& b : tools_) if (b.what == kToTypewriter || b.what == kToKeypad) b.off = digits_ || korea_ || mail_;
    for (int i = 0; i < 4; i++) {
        if (Pane* p = pad_->pane(fmt("W_ChngTag_%02d", i))) p->show(!digits_);
        pad_->set_text(fmt("T_ChngTag_%02d", i), jp_ ? kKanaModes[i] : kModes[i]);
    }
    keys_->set_text("T_JP_Chng_ABC", "ABC");
    if (Pane* p = keys_->pane("P_key_LF")) p->show(page_);
    if (Pane* p = pad_->pane("N_CP_LF_all")) p->show(page_);
    for (auto* list : lists()) for (Button& b : *list) if (b.what == kEnter) b.off = !page_;
    language_keys();
    signs_.shut();
    arrange();
    // What is chosen is lit: the view, the mode, the tab, the script and what romaji makes.
    for (auto* list : lists())
        for (Button& b : *list)
            if ((b.what == (phone_ ? kToKeypad : kToTypewriter) && !digits_) || (b.what == kPadMode && b.n == mode_ && !digits_) || (b.what == kTab && b.n == (abc_ ? 0 : 1)) ||
                (b.what == kScript && b.n == 0) || (b.what == kRoma && b.n == roma_))
                light(b, true);
    box_->set_text(title_pane_, f.prompt);
    letters();
    show_text();
    marks(true);
    phase_ = kAsked;
    t_ = 0;
    s_.play("WIPL_SE_SK_OPEN");
}

std::string Keyboard::text() const {
    std::string s;
    for (u32 c : line_) put_utf8(s, c);
    return s;
}

std::string Keyboard::typed() const {
    std::string s = text();
    for (char32_t c : shown_word()) put_utf8(s, (u32)c);
    return s + pending_;
}

std::u32string Keyboard::shown_word() const {
    if (word_.empty()) return {};
    return by_number_ ? chosen().substr(0, word_.size()) : word_;
}

const std::u32string& Keyboard::chosen() const {
    static const std::u32string none;
    return offers_.empty() ? none : offers_[std::min(choice_, offers_.size() - 1)];
}

Keyboard::Composing Keyboard::composing() const {
    Composing out;
    const std::u32string shown = shown_word();
    out.red = shown.size();
    // By number the rest of the chosen word waits in grey; by letter, that of one pointed at.
    const std::u32string& pointed = by_number_ ? chosen() : bar_of_words_.preview();
    if (!shown.empty() && pointed.size() > shown.size()) {
        for (size_t i = shown.size(); i < pointed.size(); i++) put_utf8(out.rest, (u32)pointed[i]);
        out.live = bar_of_words_.preview_live();
        out.past = out.live && !by_number_;
    }
    return out;
}

bool Keyboard::suggesting() const { return has_words_ && bar_of_words_.on() && !(phone_ && mode_ == 3); }

int Keyboard::dictionary() const {
    if (s_.memo_keys.dictionary) return s_.memo_keys.dictionary;
    const bool europe = s_.set.region == 2;
    switch (s_.set.language) {
    case 2: return europe ? kZiGerman : kZiEnglishUS;
    case 3: return europe ? kZiFrench : kZiFrenchUS;
    case 4: return europe ? kZiSpanish : kZiSpanishUS;
    case 5: return europe ? kZiItalian : kZiEnglishUS;
    case 6: return europe ? kZiDutch : kZiEnglishUS;
    default: return europe ? kZiEnglishUK : kZiEnglishUS;
    }
}

namespace {
// The capitals of the letters the dictionaries have.
u32 capital_of(u32 c) {
    if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) return c - 0x20;
    return c == 0x153 || c == 0x161 || c == 0x17E ? c - 1 : c == 0xFF ? 0x178 : c;
}
}  // namespace

void Keyboard::ask() {
    offers_.clear();
    const bool one = by_number_ && word_.size() == 1;        // one key pressed: nothing to make out yet
    if (!word_.empty() && !one) offers_ = s_.words->offer(dictionary(), word_);
    if (offers_.empty() && !word_.empty() && !by_number_) offers_ = {word_};
    // With Caps on the words are capitals; a word begun with a capital is offered with one.
    const bool all = by_number_ ? mode_ == 2 : caps_;
    const u32 initial = word_.empty() ? 0 : (u32)word_[0];
    const bool first = by_number_ ? mode_ == 0 : (initial >= 'A' && initial <= 'Z') || (initial >= 0xC0 && initial <= 0xDE && initial != 0xD7);
    for (std::u32string& w : offers_) {
        if (w.empty()) continue;
        if (all) for (char32_t& c : w) c = (char32_t)capital_of((u32)c);
        else if (first) w[0] = (char32_t)capital_of((u32)w[0]);
    }
    // It could be any of that key's own characters, so those are what is offered, after a mark.
    if (one) {
        offers_ = {U">"};
        const int key = (int)word_[0] - 0xEFF1;
        for (const char32_t* c = kPadKeys[layout()][mode_ == 1 ? 1 : 0][key].letters; *c; c++) offers_.push_back(std::u32string(1, *c));
    }
    choice_ = 0;
    bar_of_words_.set_words(offers_);
}

void Keyboard::take(const std::u32string& word) {
    for (char32_t c : word)
        if ((int)line_.size() < max_) line_.push_back((u32)c);
    word_.clear();
    offers_.clear();
    bar_of_words_.set_words({});
    letters();
    show_text();
    marks();
}

void Keyboard::take_word() {
    if (!word_.empty()) take(by_number_ ? chosen() : word_);        // by number, all of it, finished or not
}

float Keyboard::risen() const {
    if (phase_ == kComing) return kCome[std::min(t_, kMove)];
    if (phase_ == kGoing) return kCome[kMove - std::max(0, std::min(t_ - kWaitOut, kMove))];
    return phase_ == kUp ? 1 : 0;
}

std::vector<Keyboard::Button*> Keyboard::shown() {
    std::vector<Button*> out;
    for (Button& b : tools_) out.push_back(&b);
    if (phone_) for (Button& b : keypad_) out.push_back(&b);
    else {
        for (Button& b : abc_ ? typewriter_ : grid_)
            if (b.what != kRoma || jp_) out.push_back(&b);
        if (jp_) for (Button& b : tabs_) out.push_back(&b);
    }
    return out;
}

void Keyboard::arrange() {
    auto show = [](Layout* l, const char* name, bool on) { if (Pane* p = l->pane(name)) p->show(on); };
    show(keys_.get(), "N_VK_grid", !abc_);
    show(keys_.get(), "N_VK_ascii", abc_);
    show(keys_.get(), "N_modeSelect_all", jp_);
    show(keys_.get(), "N_KeyChange_JP", jp_);
    show(pad_.get(), "N_CP_onlyJP", jp_);
    show(pad_.get(), "W_smlCptChngeBT", jp_ && mode_ == 2);
    show(pad_.get(), "W_CPkey_09", jp_ && mode_ != 2);
    show(pad_.get(), "P_CPkey_dakuten", jp_ && mode_ < 2);
    show(pad_.get(), "W_CPkey_11", jp_ || dot_);                 // the last of the keypad's buttons
    for (Button& b : keypad_) {
        if (b.what == kPad && b.n == 9) b.off = !jp_ || mode_ == 2;
        else if (b.what == kPad && b.n == 11) b.off = !jp_ && !dot_;
        else if (b.what == kPadCase) b.off = !jp_ || mode_ != 2;
        else if (b.what == kSpace) b.off = !jp_;
        else if (b.what == kPadMode) b.off = digits_;
    }
}

void Keyboard::marks(bool at_once) {
    const u32 last = line_.empty() || !pending_.empty() ? 0 : line_.back();
    for (Button& b : grid_) {
        if (b.what != kMark) continue;
        const bool can = last && marked(last, b.n);
        if (!at_once && can != b.off) continue;
        b.off = !can;
        b.over = false;
        animate(b, at_once ? (can ? "active_normal" : "not_active_normal") : (can ? "active-on" : "active-off"));
    }
}

KeyLayout Keyboard::layout() const {
    if (japan_ || korea_) return kKeysUS;
    switch (s_.set.language) {
    case 1: return s_.set.region == 2 ? kKeysUK : kKeysUS;
    case 2: return kKeysGerman;
    case 3: return kKeysFrench;
    case 4: return kKeysSpanish;
    case 5: return kKeysItalian;
    case 6: return kKeysDutch;
    default: return kKeysUS;
    }
}

void Keyboard::language_keys() {
    auto show = [&](const char* name, bool on) { if (Pane* p = keys_->pane(name)) p->show(on); };
    const int language = s_.set.language >= 1 && s_.set.language <= 6 && !japan_ && !korea_ ? s_.set.language : 1;
    const bool words = language == 1 || language == 6;          // the others have arrows on Caps and Shift and a bare space bar
    for (const char* n : {"T_key_CAPS", "T_key_SHIFT", "T_key_SPACE"}) show(n, words);
    for (const char* n : {"P_CAPSMark", "P_SHIFTMark"}) show(n, !words);
    const bool more = page_ && !japan_ && !korea_;
    show("N_KeyChange_USEU", more);
    const bool open = has_words_ && bar_of_words_.on();
    show("P_prdc_ON", open);
    show("P_prdc_OFF", !open);
    const int d = dictionary();
    const char* const code = d == kZiGerman ? "DE" : d == kZiDutch ? "NL" : d == kZiItalian ? "IT" : d == kZiFrench || d == kZiFrenchUS ? "FR"
                             : d == kZiSpanish || d == kZiSpanishUS ? "ES" : "EN";
    // An American console spells the dictionaries' names longer, and calls its signs "More" in English.
    const bool american = s_.set.region == 1;
    const std::string shown = has_words_ ? code : kCodes[language];
    const std::string name = !american ? shown : shown == "EN" ? "Eng" : shown == "FR" ? "Fra" : shown == "ES" ? "Esp" : shown;
    keys_->set_text("T_USEU_prdc_lang", name);
    const char* const signs = language >= 3 && language <= 5 ? "€åα" : american && language == 1 ? "More" : "€éα";
    keys_->set_text("T_USEU_Chng_sign", signs);
    if (Pane* p = pad_->pane("N_CP_onlyEU")) p->show(more);
    if (Pane* p = pad_->pane("N_prdc_EU_ON")) p->show(open);
    if (Pane* p = pad_->pane("N_prdc_EU_OFF")) p->show(!open);
    pad_->set_text("N_prdc_EU_lang", name);
    pad_->set_text("T_othersBT_EU", signs);
    for (Button& b : keypad_) if (b.what == kPredict || b.what == kSign) b.off = !more;
    for (Button& b : typewriter_) {
        if (b.what == kPredict || b.what == kSign) b.off = !more;
        if (b.what != kChar) continue;
        b.off = kKeys[layout()][0][b.n] == U' ';
        if (Pane* p = keys_->pane(b.pane)) p->show(!b.off);
    }
}

u32 Keyboard::ascii(int n) const {
    u32 c = (u32)kKeys[layout()][(shift_ ? 2 : 0) + (caps_ ? 1 : 0)][n];
    // Spelling kana, a few of the keys give Japan's signs.
    if (jp_ && roma_ && !shift_) {
        if (n == 10) c = U'ー';
        else if (n == 38) c = U'、';
        else if (n == 39) c = U'。';
        else if (n == 44) c = U'「';
        else if (n == 45) c = U'」';
    }
    return c;
}

std::u32string Keyboard::taps(int key) const {
    if (jp_) {
        if (mode_ == 2) return kJapanTaps[key];
        std::u32string s = kKanaTaps[key];
        for (char32_t& c : s) c = (char32_t)script((u32)c, mode_ == 1);
        return s;
    }
    if (key < 9) return kPadKeys[layout()][tap_upper_ ? 0 : 1][key].letters;
    return key == 10 ? U" 0" : key == 9 ? U"" : U".";
}

void Keyboard::letters() {
    for (int i = 0; i < 50; i++) keys_->set_text(fmt("T_key_%02d", i), utf8(ascii(i)));
    for (int i = 0; i < 55; i++)
        if (i % 11) keys_->set_text(fmt("T_Gkey_%02d", i), utf8(script((u32)kTable[i - i / 11 - 1], kata_)));
    keys_->set_text("T_Gkey_55", "ー");
    keys_->set_text("T_JP_Chng_KANA", kata_ ? "アイウ" : "あいう");
    // In "Abc", a letter to a press shows capitals at the start of the text, the dictionary at that of each word.
    const bool capital = mode_ == 2 || (mode_ == 0 && (suggesting() ? word_.empty() : line_.empty() || tap_key_ >= 0));
    for (int i = 0; i <= 11; i++) {
        std::string s;
        if (jp_ && mode_ < 2) for (const char32_t* c = kKanaLabels[i]; *c; c++) put_utf8(s, script((u32)*c, mode_ == 1));
        else if (jp_) s = mode_ == 2 ? kJapanLabels[i] : kJapanDigits[i];
        else if (i == 11) s = ".";
        else {
            if (mode_ == 3) s = kDigits[i];
            else if (i < 9) s = kPadKeys[layout()][capital ? 0 : 1][i].says;
            else if (i == 10) s = kSpaceZero;
        }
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
    if (prompt) { prompt->show(line_.empty() && pending_.empty()); prompt->alpha(255); }
}

void Keyboard::commit() {
    if (!pending_.empty()) {                          // a lone n is a kana; other letters stay as they are
        if (pending_ == "n") line_.push_back(script(U'ん', roma_ == 2));
        else for (char c : pending_) if ((int)line_.size() < max_) line_.push_back((u8)c);
        pending_.clear();
        letters();
        show_text();
        marks();
    }
    if (tap_key_ < 0) return;
    tap_key_ = -1;
    if ((int)line_.size() > max_) {
        line_.pop_back();
        s_.play("WIPL_SE_CHAR_DELETE_ERROR");
    }
    letters();
    show_text();
    marks();
}

void Keyboard::put(const char32_t* kana) {
    for (; *kana; kana++) {
        if ((int)line_.size() < max_) line_.push_back(script((u32)*kana, roma_ == 2));
        else s_.play("WIPL_SE_CHAR_DELETE_ERROR");
    }
}

void Keyboard::romaji(char c) {
    if ((int)line_.size() >= max_) { s_.play("WIPL_SE_CHAR_DELETE_ERROR"); return; }
    s_.play("WIPL_SE_CHAR_INPUT");
    pending_ += c;
    while (!pending_.empty()) {
        if (const char32_t* k = spelled(pending_)) { put(k); pending_.clear(); break; }
        // A consonant twice over is a little つ before what it goes on to spell.
        const bool twice = pending_.size() >= 2 && pending_[0] == pending_[1] && pending_[0] != 'n';
        if (twice) {
            if (const char32_t* k = spelled(pending_.substr(1))) { put(U"っ"); put(k); pending_.clear(); break; }
            if (begins(pending_.substr(1))) break;
        } else if (begins(pending_)) break;
        if (pending_[0] == 'n') put(U"ん");
        else if ((int)line_.size() < max_) line_.push_back((u8)pending_[0]);
        pending_.erase(0, 1);
    }
    letters();
    show_text();
    marks();
}

void Keyboard::type(u32 c) {
    if ((int)(line_.size() + word_.size()) >= max_) { s_.play("WIPL_SE_CHAR_DELETE_ERROR"); return; }
    // With the bar open every mark but the space and the new line is part of the word asked about.
    const bool part = suggesting() && c != ' ' && c != '\n';
    if (!part) take_word();
    else if (by_number_) take_word(), by_number_ = false;
    s_.play("WIPL_SE_CHAR_INPUT");
    if (part) word_ += (char32_t)c;
    else line_.push_back(c);
    if (part) ask();
    if (shift_) {
        shift_ = false;
        for (Button& b : typewriter_) if (b.what == kShift) light(b, false);
    }
    letters();
    show_text();
    marks();
}

void Keyboard::erase() {
    if (!word_.empty()) { word_.pop_back(); ask(); }
    else if (!pending_.empty()) pending_.pop_back();
    else if (!line_.empty()) line_.pop_back();
    else { s_.play("WIPL_SE_CHAR_DELETE_ERROR"); return; }
    tap_key_ = -1;
    s_.play("WIPL_SE_CHAR_DELETE");
    letters();
    show_text();
    marks();
}

void Keyboard::finish(bool ok) {
    commit();
    take_word();
    signs_.shut();
    languages_.shut();
    remember();
    animate(tools_[ok ? 1 : 0], "pushed");
    confirmed_ = ok;
    phase_ = kGoing;
    t_ = 0;
    s_.play("WIPL_SE_CHAR_DECIDE");
}

void Keyboard::remember() {
    if (!memo_) return;
    s_.memo_keys.page = !phone_;
    s_.memo_keys.pad_mode = mode_;
    if (has_words_) s_.memo_keys.words = bar_of_words_.on();
}

void Keyboard::press(int i) {
    const std::vector<Button*> all = shown();
    Button& b = *all[i];
    if (b.what == kQuit || b.what == kOk) { finish(b.what == kOk); return; }
    animate(b, "pushed");
    // Lights the chosen one of a set.
    auto choose = [&](std::vector<Button>& list, Do what, int n) {
        for (Button& o : list)
            if (o.what == what) light(o, o.n == n);
    };
    switch (b.what) {
    case kQuit: case kOk: break;
    case kToTypewriter: case kToKeypad:
        if (phone_ == (b.what == kToKeypad)) break;
        commit();
        take_word();
        phone_ = b.what == kToKeypad;
        for (Button& o : tools_) if (o.what == kToTypewriter || o.what == kToKeypad) light(o, (o.what == kToKeypad) == phone_);
        s_.play(phone_ ? "WIPL_SE_SK_SWITCH_TO_KETAI" : "WIPL_SE_SK_SWITCHING_01");
        break;
    case kChar: {
        const u32 c = ascii(b.n);
        if (jp_ && roma_ && lower(c)) romaji((char)c);
        else { commit(); type(c); }
        break;
    }
    case kKana: commit(); type(b.n == 55 ? (u32)U'ー' : script((u32)kTable[b.n - b.n / 11 - 1], kata_)); break;
    case kSpace: commit(); type(' '); break;
    case kEnter:
        commit();
        if (word_.empty()) type('\n');
        else take_word(), s_.play("WIPL_SE_CHAR_INPUT");
        break;
    case kDelete: erase(); break;
    case kPredict:                                    // whose words
        if (!has_words_) break;
        commit();
        languages_.open(dictionary());
        for (auto* list : lists()) for (Button& o : *list) if (o.over) { o.over = false; if (&o != &b) animate(o, "focus-out"); }
        break;
    case kSign: {
        commit();
        s_.play("WIPL_SE_BT_PUSH");
        const int language = s_.set.language >= 1 && s_.set.language <= 6 ? s_.set.language : 1;
        signs_.open(kSignFirst[kSigns[language]], kClose[language]);
        for (auto* list : lists()) for (Button& o : *list) if (o.over) { o.over = false; if (&o != &b) animate(o, "focus-out"); }
        break;
    }
    case kShift:                                      // Shift, and Shift again: Caps
        if (shift_) caps_ = true;
        shift_ = !shift_;
        light(b, shift_);
        for (Button& o : typewriter_) if (o.what == kCaps) light(o, caps_);
        s_.play("WIPL_SE_SK_SWITCHING_02");
        break;
    case kCaps:
        caps_ = !caps_;
        light(b, caps_);
        s_.play("WIPL_SE_SK_SWITCHING_02");
        break;
    case kMark:
        if (const u32 c = line_.empty() ? 0 : marked(line_.back(), b.n)) {
            line_.back() = c;
            s_.play("WIPL_SE_CHAR_INPUT");
            show_text();
            marks();
        }
        break;
    case kScript:
        kata_ = b.n == 1;
        choose(grid_, kScript, b.n);
        s_.play("WIPL_SE_SK_SWITCHING_02");
        break;
    case kRoma:
        commit();
        roma_ = b.n;
        choose(typewriter_, kRoma, b.n);
        s_.play("WIPL_SE_SK_SWITCHING_02");
        break;
    case kTab:
        if (abc_ == (b.n == 0)) break;
        commit();
        for (Button& o : abc_ ? typewriter_ : grid_) if (o.over) { o.over = false; animate(o, "focus-out"); }
        abc_ = b.n == 0;
        choose(tabs_, kTab, b.n);
        arrange();
        s_.play("WIPL_SE_SK_SWITCHING_02");
        break;
    case kPadMode:
        commit();
        take_word();
        mode_ = b.n;
        choose(keypad_, kPadMode, b.n);
        arrange();
        s_.play("WIPL_SE_SK_SWITCHING_02");
        break;
    case kPadCase:
        commit();                                     // the letter under way is done with
        if (!line_.empty() && letter(line_.back())) {
            line_.back() ^= 'a' ^ 'A';
            s_.play("WIPL_SE_CHAR_INPUT");
            show_text();
        } else s_.play("WIPL_SE_CHAR_DELETE_ERROR");
        break;
    case kPad: {
        if (jp_ && b.n == 9 && mode_ < 2) {           // the kana keypad's marks
            commit();
            if (const u32 c = line_.empty() ? 0 : next_form(line_.back())) {
                line_.back() = c;
                s_.play("WIPL_SE_CHAR_INPUT");
                show_text();
                marks();
            } else s_.play("WIPL_SE_CHAR_DELETE_ERROR");
            break;
        }
        if (suggesting() && !jp_ && mode_ != 3) {      // one press to a letter: the dictionary makes out the word
            if (b.n == 10) { commit(); take_word(); type(' '); break; }
            if (b.n > 8) break;
            commit();
            if (!by_number_) take_word();
            if ((int)(line_.size() + word_.size()) >= max_) { s_.play("WIPL_SE_CHAR_DELETE_ERROR"); break; }
            by_number_ = true;
            word_ += (char32_t)(0xEFF1 + b.n);       // the engine's own codes for the keys 1 to 9
            ask();
            if (offers_.empty()) { word_.pop_back(); ask(); s_.play("WIPL_SE_CHAR_DELETE_ERROR"); break; }
            s_.play("WIPL_SE_CHAR_INPUT");
            letters();
            show_text();
            marks();
            break;
        }
        if (!jp_ && b.n == 11) { commit(); type('.'); break; }
        if (mode_ == 3) { commit(); type((u8)(jp_ ? kJapanDigits : kDigits)[b.n][0]); break; }
        const bool again = tap_key_ == b.n && tap_age_ < kTapTime;
        // A letter keeps the case it started in while its key is pressed again.
        if (!again) tap_upper_ = mode_ == 2 || (mode_ == 0 && line_.empty());
        const std::u32string round = taps(b.n);
        if (again) {
            tap_ = (tap_ + 1) % (int)round.size();
            line_.back() = (u32)round[tap_];
        } else {
            commit();
            tap_ = 0;
            line_.push_back((u32)round[0]);
            tap_key_ = b.n;
        }
        tap_age_ = 0;
        s_.play("WIPL_SE_CHAR_INPUT");
        show_text();
        marks();
        break;
    }
    }
    letters();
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
        const bool chosen = b.lit && (b.what == kToTypewriter || b.what == kToKeypad || b.what == kPadMode || b.what == kTab || b.what == kScript || b.what == kRoma);
        if (chosen) continue;
        const bool typed = b.what == kShift || b.what == kCaps;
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
    for (auto* list : lists()) for (Button& b : *list) b.play.next();
    if (tap_key_ >= 0 && ++tap_age_ >= kTapTime) commit();
    if (phase_ == kAsked && t_ >= kWaitIn) { phase_ = kComing; t_ = 0; }
    else if (phase_ == kComing && t_ >= kMove) { phase_ = kUp; t_ = 0; }
    else if (phase_ == kGoing && t_ >= kWaitOut + kMove) { phase_ = kAway; return true; }
    if (phase_ != kUp) return false;
    if (signs_.active()) {                            // the signs' window is over the keys, and has the pointer
        if (const u32 c = signs_.step(input)) type(c);
        return false;
    }
    if (languages_.active()) {                        // ... and so is the languages'
        if (const int picked = languages_.step(input)) {
            s_.memo_keys.dictionary = picked;
            language_keys();
            if (!word_.empty()) ask();
            else bar_of_words_.bare();
        }
        return false;
    }
    if (has_words_) {
        switch (bar_of_words_.step(input)) {
        case CandidateBox::kPicked: take(bar_of_words_.picked()); break;
        case CandidateBox::kTurned:
            if (bar_of_words_.on() && !s_.words->ready()) has_words_ = false;         // this menu's dictionary will not run
            word_.clear();                            // shutting it throws away the word under way
            offers_.clear();
            bar_of_words_.set_words({});
            language_keys();
            show_text();
            break;
        case CandidateBox::kNothing: break;
        }
        const int pointed = bar_of_words_.pointed();
        if (by_number_ && !word_.empty() && pointed >= 0 && (size_t)pointed != choice_) {
            choice_ = (size_t)pointed;
            show_text();
            marks();
        }
    }
    if (!input) return false;

    hover();
    const std::vector<Button*> all = shown();
    int back = 0;                                     // where Backspace is in `all`
    for (size_t i = 0; i < all.size(); i++) if (all[i]->what == kDelete) back = (int)i;
    for (int n = 0; n < kPads && phase_ == kUp && !signs_.active() && !languages_.active(); n++) {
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
        if (c == '\r') {
            if (!page_) finish(true);
            else { commit(); if (word_.empty()) type('\n'); else take_word(); }
        }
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
    for (auto* list : lists()) for (Button& b : *list) b.play.apply();
    if (!page_) back_->draw(s_.proj, Mtx(), a);         // a page being written stays in sight behind the keys
    // The bar at the bottom and the band at the top have a third as far to go.
    if (Pane* top = bar_->pane("N_UP")) top->srt[Pane::Y] = down / 3;
    if (Pane* bottom = bar_->pane("N_DOWN")) bottom->srt[Pane::Y] = -down / 3;
    bar_->draw(s_.proj, Mtx(), a);
    if (!page_) box_->draw(s_.proj, at, a);
    (phone_ ? pad_ : keys_)->draw(s_.proj, at, a);
    if (page_) {
        if (has_words_) bar_of_words_.draw(at, a);
        signs_.draw(a);
        languages_.draw(a);
        return;
    }            // the page shows the text and the cursor

    // After the text: the keypad's letter under way, in red, and the cursor.
    const Pane& line = box_->at(text_pane_);
    const float width = line_width_;
    const float down_to = row_ * line.fh;             // the line being typed is this far down
    const Mtx w = box_->world(text_pane_, s_.proj, at);
    float end = -line.srt[Pane::W] / 2 + width;
    // Spelling kana and on a Japanese console's keypad, what is under way is marked behind; elsewhere
    // the keypad's letter is red.
    std::string under;
    if (tap_key_ >= 0 && !line_.empty()) under = utf8(line_.back());
    else under = pending_;
    const bool red = !jp_ && tap_key_ >= 0;
    if (!under.empty()) {
        Mat* m = red ? box_->material(text_pane_) : nullptr;
        float kept[4];
        std::string whole;
        box_->set_text(text_pane_, under);
        const float one = box_->text_width(text_pane_);
        if (!red) {
            const float left = s_.proj.cx + (w.m[0][0] * end + w.m[0][3]) * s_.proj.kx;
            gfx::fill(left, s_.proj.cy - w.m[1][3] * s_.proj.ky - 28 + (two_lines_ ? down_to : 0), one * w.m[0][0] * s_.proj.kx, 56,
                      pending_.empty() ? rgba(255, 210, 12, (int)(255 * a)) : rgba(128, 255, 128, (int)(255 * a)));
        }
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
    gfx::fill(x, y - (two_lines_ ? high / 2 : korea_ ? 14 : 27), 4 * s_.proj.adjust(), high, rgba(255, 0, 0, (int)(kCaretBlink[blink_ % 45] * a)));
}

}  // namespace mnw
