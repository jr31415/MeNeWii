#include "settings_screen.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "cios.h"
#include "compress.h"
#include "settings_pages.h"
#include "titles.h"

namespace mnw {

namespace {
// Measured on the console. After the press a new page either slides in (the old one going the same
// way, 502 pixels of a 4:3 screen ahead) or fades over it where it is; a fade starts sooner.
constexpr int kBeforeSlide = 8, kBeforeCross = 4, kSlide = 24, kCross = 20;
constexpr float kApart = 502;
const float kSlid[kSlide] = {7, 28, 59, 99, 145, 196, 248, 299, 348, 391, 427, 453, 467, 474, 480, 485, 489, 493, 496, 498, 499, 501, 501, 502};
const float kShown[kSlide] = {.006f, .021f, .037f, .067f, .107f, .145f, .192f, .244f, .294f, .353f, .412f, .470f,       // of the new page
                              .530f, .588f, .647f, .706f, .756f, .808f, .855f, .893f, .933f, .963f, .979f, .994f};
// The pointer is heeded again this long after the page has arrived.
constexpr int kAfterSlide = 15, kAfterCross = 1;
// Confirming another picture: black while the TV changes over, the other shape after a notice. Frames from
// the press to the notice (0: none), the start of the darkening, the black, the start of the light and its end.
struct Dip { int notice, darken, dark, brighten, bright; };
constexpr Dip kShapeDip = {1, 183, 203, 228, 248};
constexpr Dip kModeDip = {0, 13, 33, 37, 57};          // resolution or refresh rate
// The sensitivity page: what the remote's camera sees, in a box, once its pop-up has gone. The lights
// blink, and after A the box stays a moment. Frames; the box in pixels of a 4:3 picture.
constexpr int kBeforeView = 2, kFirstBlink = 81, kBlink = 60, kBlinkDark = 5, kViewStays = 30;
// The notice that a secret answer is too short leaves by itself.
constexpr int kShortNotice = 208;
constexpr int kBeforeAgreement = 96;    // the page stays this long after "Yes" to the user agreement
constexpr int kTestShown = 120;         // ...and a connection test is on the screen at least this long
constexpr int kModRows = 3;             // options of a mod's page; "Launch" takes the fourth row
constexpr float kViewX = 160, kViewY = 69, kViewW = 320, kViewH = 228, kLight = 4.5f, kLightHigh = 4.3f;

// The fields, by the numbers the pages give them: the prompt shown while one is empty (a message of the
// menu's), whether it takes a number, and how much it takes where the page does not say.
struct Field { u8 id; u16 prompt; bool digits; u8 most; };
const Field kFields[] = {
    {1, 348, false, 10},  {2, 339, false, 64},  {3, 338, false, 32},  {4, 333, true, 15},   {5, 336, true, 15},
    {6, 337, true, 15},   {7, 334, true, 15},   {8, 335, true, 15},   {10, 340, false, 255}, {11, 341, true, 5},
    {12, 342, false, 32}, {13, 343, false, 32}, {14, 344, true, 4},   {15, 345, true, 4},   {16, 345, true, 4},
    {17, 345, true, 4},   {18, 346, false, 32}, {19, 346, false, 32}, {20, 347, true, 5},   {22, 339, false, 64}};

// What Back and leaving put back as it was, if it was not confirmed.
const char* const kKept[] = {"soundId", "sensorBar", "light", "dis_wide", "progressive", "screensaver", "standby", "LED", "language", "country", "nickname", "dis_pos", "nwc24", "pal"};

// The network's key and the proxy's password are not shown.
bool secret(int field) { return field == 2 || field == 13 || field == 22; }

std::string dotted(const u8 a[4]) {
    char s[16];
    std::snprintf(s, sizeof s, "%03d.%03d.%03d.%03d", a[0], a[1], a[2], a[3]);
    return s;
}

// Four numbers to 255 with full stops between them; an empty one is all noughts.
bool address(const std::string& s, u8 out[4]) {
    int part = 0, n = 0, digits = 0;
    u8 got[4] = {};
    for (size_t i = 0; i <= s.size(); i++) {
        const char c = i < s.size() ? s[i] : '.';
        if (c >= '0' && c <= '9') { n = n * 10 + (c - '0'); if (++digits > 3 || n > 255) return false; }
        else if (c == '.' && digits && part < 4) { got[part++] = (u8)n; n = digits = 0; }
        else return false;
    }
    if (part != 4) return false;
    for (int i = 0; i < 4; i++) out[i] = got[i];
    return true;
}

// The pages number the kinds of security 1 to 4: WEP, then WPA with TKIP, with AES, and WPA2.
int security_choice(u8 s) { return s == 1 || s == 2 ? 1 : s == 4 ? 2 : s == 6 ? 3 : s == 5 ? 4 : 0; }
u8 security_number(int choice) { return choice == 1 ? 1 : choice == 2 ? 4 : choice == 3 ? 6 : choice == 4 ? 5 : 0; }

// What was typed as a key, as the file holds it. A WEP key is 5 or 13 characters, or those bytes in hex;
// a WPA pass phrase has 8 to 63 characters, or is the key itself in 64 of hex.
bool make_key(const std::string& typed, bool wep, std::string& key) {
    bool hex = !typed.empty();
    for (const char c : typed) hex = hex && std::isxdigit((unsigned char)c);
    if (!wep) { key = typed; return (typed.size() >= 8 && typed.size() <= 63) || (typed.size() == 64 && hex); }
    if (typed.size() == 5 || typed.size() == 13) { key = typed; return true; }
    if (!hex || (typed.size() != 10 && typed.size() != 26)) return false;
    key.clear();
    for (size_t i = 0; i < typed.size(); i += 2) key += (char)std::strtol(typed.substr(i, 2).c_str(), nullptr, 16);
    return true;
}

// The parts of the date and time, as the pages name them.
bool of_clock(const std::string& name) { return name == "year" || name == "month" || name == "date" || name == "hour" || name == "minute"; }

// Seconds since the start of 1970. (Days: H. Hinnant's count for the civil calendar.)
std::int64_t seconds(int year, int month, int day, int hour, int minute, int second) {
    year -= month <= 2;
    const int era = year / 400, of_era = year - era * 400;
    const int of_year = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const int days = era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 + of_year - 719468;
    return (std::int64_t)days * 86400 + hour * 3600 + minute * 60 + second;
}

u32 grey(float light, float alpha = 1) {
    const u32 v = (u32)(255 * clamp01(light) + 0.5f);
    return v << 24 | v << 16 | v << 8 | (u32)(255 * clamp01(alpha) + 0.5f);
}
}  // namespace

SettingsScreen::SettingsScreen(Shared& s, int& music) : s_(s), music_(music), keyboard_(s), ap_list_(s), dialog_(s), pin_window_(s) {}

// The pages are in an archive of the menu's, one per region, with a folder for each language.
bool SettingsScreen::start_page(std::string& archive, std::string& page) {
    static const char* const kLang[] = {"jpn", "eng", "ger", "fra", "spa", "ita", "dut", "chn", "tw", "kor"};
    for (const char* r : {"us", "eu", "jp", "kr"}) {
        const std::string path = std::string("html/") + r + "2/iplsetting.ash";
        if (s_.files.has(path)) archive = path;
    }
    if (archive.empty()) return false;
    pages_ = s_.files.arc(archive);
    const int l = s_.set.language >= 0 && s_.set.language < 10 ? s_.set.language : 1;
    for (const std::string& want : {std::string("/") + kLang[l] + "/index01.html", std::string("/eng/index01.html"), std::string("/index01.html")})
        for (const auto& f : pages_->files)
            if (ends_with(f.name, want.c_str())) { page = f.name; return true; }
    return false;
}

bool SettingsScreen::open() {
    mods_shown_ = launch_ = false;
    return open_browser(nullptr);
}

bool SettingsScreen::open_mods(const riiv::Disc& disc) {
    disc_ = disc;
    launch_ = false;
    mods_ = riiv::Mods();
    if (Volume* card = s_.open_volume ? s_.open_volume(0) : nullptr) mods_ = riiv::read(*card, disc_);
    // A section to a page, and as many pages as its options need: three of them, under them "Launch".
    mod_pages_.clear();
    for (int i = 0; i < (int)mods_.sections.size(); i++)
        for (int at = 0; at < (int)mods_.sections[i].options.size(); at += kModRows) mod_pages_.push_back({i, at});
    mods_shown_ = true;
    return open_browser("mnw_mods0.html");
}

bool SettingsScreen::open_browser(const char* own) {
    browser_.reset();
    changed_ = false;
    leaving_ = to_menu_ = false;
    title_ = 0;
    title_wait_ = 0;
    withdraw_ = kNotAsked;
    country_asked_ = pin_said_ = told_ = wire_ = false;
    backup_asked_ = -1;
    scanned_ = false;
    test_ = kNoTest;
    draft_.reset();
    ap_list_.drop();
    searching_ = false;
    turn_ = -1;
    hold_ = way_ = 0;
    asked_ = se_ = 0;
    page_kept_.clear();
    holding_ = -1;
    reshape_ = -1;
    camera_ = done_ = -1;
    typed_.clear();
    clock_set_.clear();
    if (s_.look_for_lan) s_.look_for_lan();          // its address is known by the time it is asked for
    keyboard_.load();                                 // now, so that neither has the player waiting later
    dialog_.load();
    try {
        std::string archive, page;
        if (!start_page(archive, page)) return false;
        if (!gothic_) {
            // A Korean console has a Korean face of its own where the others have a collection of two.
            Bytes file = load_shared_file(s_.nand, "WiiNTLG-Regular.ttc");
            if (file.empty()) file = load_shared_file(s_.nand, "Wii-kr_Round Gothic B.ttf");
            const auto font = std::make_shared<const Bytes>(std::move(file));
            gothic_.reset(new Font(font, 0));
            pgothic_.reset(new Font(font, 1));
        }
        if (!now_) { now_ = gfx::tex_page(web::kWidth, web::kHeight); before_ = gfx::tex_page(web::kWidth, web::kHeight); }
        // The ratings are those of the pages' region; a European console keeps the ones it has.
        board_ = archive.compare(0, 8, "html/us2") == 0 ? 1 : archive.compare(0, 8, "html/jp2") == 0 ? 0 : -1;
        read_console();
        const Arc pages = pages_;
        const auto file = [pages](const std::string& path, Bytes& out) {
            const View* v = pages->find(path);
            if (!v) return false;
            if (decompress(*v, out).empty()) out.assign(v->p, v->p + v->n);
            return true;
        };
        browser_.reset(new web::Browser(
            [this, file](const std::string& path, Bytes& out) {
                return settings_page(path, out, file, [this](const std::string& name, ListPage& p) { return list_page(name, p); });
            },
            {gothic_.get(), pgothic_.get()}, *this));
        browser_->open(own ? page.substr(0, page.rfind('/') + 1) + own : page);
    } catch (const Error& e) { log(e.what()); browser_.reset(); return false; }
    loads_ = browser_->loads();
    way_ = 0;
    shown_ = ~0u;
    show();
    return true;
}

void SettingsScreen::read_console() {
    values_.clear();
    const Sysconf c(s_.nand);
    // "Ver. 4.3U": the System Menu's own version number says which.
    std::string version = "Ver. ";
    Bytes tmd;
    if (s_.nand.read("/title/00000001/00000002/content/title.tmd", tmd) && tmd.size() > 0x1DE) {
        const u32 v = View(tmd).r16(0x1DC);
        static const std::pair<u32, const char*> kNames[] = {{6, "2.2"}, {7, "3.0"}, {8, "3.1"}, {9, "3.2"}, {10, "3.3"}, {11, "3.3"}, {12, "3.4"}, {13, "4.0"}, {14, "4.1"}, {15, "4.2"}, {16, "4.3"}, {19, "4.3"}};
        for (const auto& n : kNames) if (v >> 5 == n.first) version += n.second;
        version += (v & 31) == 0 ? "J" : (v & 31) == 1 ? "U" : (v & 31) == 2 ? "E" : "K";
    }
    values_["version"] = js::Value(version);
    auto take = [&](const char* name, const char* setting, u32 otherwise) { values_[name] = js::Value((int)c.number(setting, otherwise)); };
    take("soundId", "IPL.SND", 1);
    take("sensorBar", "BT.BAR", 1);
    take("light", "BT.SENS", 3);
    take("dis_wide", "IPL.AR", 0);
    take("progressive", "IPL.PGS", 0);
    take("screensaver", "IPL.SSV", 1);
    take("language", "IPL.LNG", 1);
    const View idle = c.bytes("IPL.IDL"), place = c.bytes("IPL.SADR");
    values_["standby"] = js::Value(idle.n > 0 ? idle.p[0] : 0);
    values_["LED"] = js::Value(idle.n > 1 ? idle.p[1] : 1);
    values_["country"] = js::Value(place.n ? place.p[0] : 0);
    values_["nwc24"] = js::Value(c.number("NET.WCFG", 0) ? 1 : 0);
    values_["nickname"] = js::Value(c.nickname());
    values_["dis_pos"] = js::Value(16 - (s8)c.number("IPL.DH", 0));       // the pages count the other way
    values_["pal"] = js::Value(c.number("IPL.E60", 0) ? 1 : 0);   // a PAL console at 60 Hz: the only pages with it are those
    values_["directUrl"] = js::Value(0);
    values_["dtv"] = js::Value(s_.component_cable ? 1 : 0);
    values_["funcResult"] = js::Value(1);             // whatever a page asks the console to do has worked
    values_["language"] = js::Value(s_.set.language);                    // as the menu runs, saved or not
    if (s_.set.sensor_bar >= 0) values_["sensorBar"] = js::Value(s_.set.sensor_bar);
    saved_ = values_;
    read_parental();
}

void SettingsScreen::read_parental() {
    parental_.load(Sysconf(s_.nand));
    console_parental_ = parental_;
    if (board_ >= 0) parental_.board = (u8)board_;
    page_kept_.clear();
}

// Unless the whole record is asked for, it is left as it is while nothing in it has been changed:
// the pages' own board of ratings alone is no reason to write it.
void SettingsScreen::save_parental(bool whole) {
    if (!parental_.complete() || (!whole && parental_.same_choices(console_parental_))) return;
    const std::map<std::string, Bytes> c = parental_.changes(Sysconf(s_.nand));
    if (!c.empty() && !(s_.save_settings && s_.save_settings(c))) { log("Parental Controls were not saved"); return; }
    // The messages' permission is in the network's file.
    auto held = [](const Parental& p) { return p.on && (p.restrict & 2); };
    Bytes file;
    if (held(parental_) != held(console_parental_) && Sysconf(s_.nand).number("NET.WCFG", 0) && s_.nand.read(kNetworkFile, file) && parental_.network(file) &&
        !(s_.save_file && s_.save_file(kNetworkFile, file)))
        log("the network settings were not saved");
    console_parental_ = parental_;
}

void SettingsScreen::set_parental(const std::string& name, const js::Value& v) {
    const int n = (int)v.number();
    if (name == "pare_flag") parental_.on = n != 0;
    else if (name == "rate") { if (n >= 0 && n <= 0xFF) parental_.rating = (u8)n; }       // 0x100: as it is
    else if (name == "secQ") { if (n >= 0 && n <= 5) parental_.question = (u8)n; }
    else if (name == "rateSave") page_kept_["rate"] = parental_.rating;
    else if (name == "secQSave") page_kept_["secQ"] = parental_.question;
    // One bit of them at a time: with 0x80 it is lifted, without it is set.
    else if (name == "restrictions") parental_.restrict = (u8)(n & 0x80 ? parental_.restrict & ~n : parental_.restrict | (n & 0x0F));
}

// What the pages now say that the console's file does not: the file's settings, with their new bytes.
// Only settings the file has, only values the console knows.
std::map<std::string, Bytes> SettingsScreen::changes() {
    struct Kept { const char* name; const char* item; u8 at; int least, most; };          // at: the byte of the setting
    static const Kept kItems[] = {
        {"soundId", "IPL.SND", 0, 0, 2}, {"sensorBar", "BT.BAR", 0, 0, 1}, {"light", "BT.SENS", 3, 1, 5},
        {"dis_wide", "IPL.AR", 0, 0, 1}, {"progressive", "IPL.PGS", 0, 0, 1}, {"pal", "IPL.E60", 0, 0, 1}, {"screensaver", "IPL.SSV", 0, 0, 1},
        {"language", "IPL.LNG", 0, 0, 9}, {"standby", "IPL.IDL", 0, 0, 1}, {"LED", "IPL.IDL", 1, 0, 2},
        {"dis_pos", "IPL.DH", 0, 0, 32},
        {"nwc24", "NET.WCFG", 3, 0, 1}};        // the country is kept by change_country()
    const Sysconf c(s_.nand);
    std::map<std::string, Bytes> out;
    for (const Kept& k : kItems) {
        const View v = c.bytes(k.item);
        if (v.n <= k.at) continue;
        const bool position = std::string(k.name) == "dis_pos";          // kept as steps to the right of the middle
        const int now = (int)get(k.name).number(), was = position ? 16 - (s8)v.p[k.at] : v.p[k.at];
        if (now == was || now < k.least || now > k.most) continue;
        Bytes& b = out[k.item];
        if (b.empty()) b.assign(v.p, v.p + v.n);
        b[k.at] = (u8)(position ? 16 - now : now);
    }
    // The nickname: ten UTF-16 letters, then how many of them are used.
    const std::string name = get("nickname").string();
    const View v = c.bytes("IPL.NIK");
    if (v.n == 22 && !name.empty() && name != c.nickname()) {
        Bytes b(22, 0);
        size_t n = 0;
        for (u32 ch : utf8_chars(name))
            if (n < 10 && ch < 0x10000) { b[n * 2] = (u8)(ch >> 8); b[n * 2 + 1] = (u8)ch; n++; }
        b[21] = (u8)n;
        out["IPL.NIK"] = b;
    }
    return out;
}

void SettingsScreen::save() {
    const std::map<std::string, Bytes> c = changes();
    if (!c.empty() && !(s_.save_settings && s_.save_settings(c))) log("the console's settings were not saved");
}

// The console keeps the time as its clock chip's count plus a number in the settings file,
// IPL.CB, so setting the date or time moves that number. A new time starts at its minute's first
// second; a new date keeps the time of day.
void SettingsScreen::set_clock() {
    const Clock& c = s_.clock;
    auto part = [this](const char* name, int now) { const auto f = clock_set_.find(name); return f == clock_set_.end() ? now : f->second; };
    const bool time = clock_set_.count("hour") || clock_set_.count("minute");
    const int year = part("year", c.year - 2000) + 2000, month = part("month", c.month), day = part("date", c.day),
              hour = part("hour", c.hour), minute = part("minute", c.minute);
    clock_set_.clear();
    if (year < 2000 || year > 2035 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59) return;
    const std::int64_t by = seconds(year, month, day, hour, minute, time ? 0 : c.second) - seconds(c.year, c.month, c.day, c.hour, c.minute, c.second);
    const Sysconf file(s_.nand);
    const View now = file.bytes("IPL.CB");
    if (!by || now.n != 4) return;
    const u32 bias = file.number("IPL.CB", 0) + (u32)by;
    const std::map<std::string, Bytes> change{{"IPL.CB", {(u8)(bias >> 24), (u8)(bias >> 16), (u8)(bias >> 8), (u8)bias}}};
    if (s_.save_settings && s_.save_settings(change)) s_.clock_shift += by;
    else log("the console's clock was not set");
}

void SettingsScreen::set_picture(bool kept) {
    if (s_.set_picture) s_.set_picture(s_.proj.wide, 16 - (int)get(kept ? "dis_posSave" : "dis_pos").number());
}

void SettingsScreen::camera() {
    if (camera_ < 0 || dialog_.active()) return;
    camera_++;
    if (done_ >= 0) {
        if (++done_ < kViewStays) return;
        camera_ = done_ = -1;
        values_["funcResult"] = js::Value(1);         // the page looks for this once a second, and leaves
    } else if (camera_ > kBeforeView && (s_.down() & kA)) {     // from anywhere: there is no pointer to aim
        s_.play("WIPL_SE_BT_PUSH");
        done_ = 0;
    }
}

bool SettingsScreen::hides_pointer() const { return camera_ >= kBeforeView; }

void SettingsScreen::draw_camera(float light) {
    const int t = camera_ - kBeforeView - 1;          // frames the box has been up
    if (camera_ < 0 || t < 0) return;
    const float narrow = s_.proj.wide ? 608.0f / 832 : 1;
    auto across = [narrow](float x) { return gfx::kW / 2 + (x - gfx::kW / 2) * narrow; };
    gfx::fill(across(kViewX), kViewY, kViewW * narrow, kViewH, fade(rgba(102, 102, 102, 180), light));
    if (t >= kFirstBlink && (t - kFirstBlink) % kBlink < kBlinkDark) return;
    const Pointer* p = &s_.ptr[pointer_];             // the remote in use, or else the first that sees anything
    for (int i = 0; i < kPads && !p->lights; i++) p = &s_.ptr[i];
    for (int i = 0; i < p->lights; i++) {
        const float x = kViewX + p->light_x[i] * kViewW, y = kViewY + p->light_y[i] * kViewH;
        for (int row = (int)(y - kLightHigh); row <= (int)(y + kLightHigh); row++) {  // a disc, a row at a time
            const float dy = (row + 0.5f - y) / kLightHigh, half = kLight * std::sqrt(std::max(0.0f, 1 - dy * dy));
            if (half > 0 && row >= kViewY && row < kViewY + kViewH)
                gfx::fill(across(x - half), row, 2 * half * narrow, 1, grey(light));
        }
    }
}

// The page the press leads to waits, unseen, until the screen is black: only then does the
// picture change its shape.
void SettingsScreen::reshape() {
    reshape_++;
    const Dip& d = new_mode_ ? kModeDip : kShapeDip;
    const bool wide = get("dis_wide").number() == 1;
    if (reshape_ == d.notice) dialog_.notice(s_.files.text(wide ? 445 : 457));
    if (reshape_ == d.dark) {
        if (new_mode_) {
            if (s_.set_mode) s_.set_mode(get("progressive").number() == 1, get("pal").number() == 1);
        } else {
            dialog_.drop();
            s_.proj.wide = wide;
            set_picture(true);
        }
        turn_ = -1;
        hold_ = 0;
    }
    if (reshape_ >= d.bright) reshape_ = -1;
}

void SettingsScreen::ask() {
    const int id = asked_;
    asked_ = 0;
    std::string value;
    int most = 0;
    if (!browser_->field(value, most)) return;
    for (const Field& f : kFields)
        if (f.id == id) {
            // A secret's field shows asterisks: the keyboard opens with what was typed, if anything.
            if (secret(id)) value = typed_.count(id) ? typed_[id] : "";
            const bool two_lines = f.id == 18 || f.id == 19 || f.id == 2 || f.id == 22;      // a secret answer, a network's key
            keyboard_.open({value, s_.files.text(f.prompt), most > 0 ? most : f.most, f.digits, two_lines, false, f.id >= 4 && f.id <= 8, f.id == 1});
            editing_ = id;
        }
}

// What the page then reads in funcResult: 3 once it is kept, 0 while there is nothing to keep, and for a
// PIN entered again 1 if it is the same one and 2 if not.
void SettingsScreen::take(int what) {
    int result = 3;
    switch (what) {
    case 3: case 4: case 5: case 6: case 7: case 8: case 9: result = take_network(what); break;
    case 2:                                           // the nickname
        if (typed_.count(1)) {
            if (typed_[1].empty()) { result = 0; break; }
            values_["nickname"] = saved_["nickname"] = js::Value(typed_[1]);
            save();
        }
        break;
    case 10:
        pin_ = typed_[15];
        if (pin_.size() != 4) result = 0;
        break;
    case 11:
        result = typed_[16] == pin_ ? 1 : 2;
        if (result == 1) parental_.pin = pin_;
        break;
    case 12: result = tried(0, typed_[17] == parental_.pin); break;
    case 13: {                                        // the secret answer
        const std::string answer = typed_.count(18) ? typed_[18] : parental_.answer;
        if (Parental::letters(answer) < Parental::kAnswerLeast) {
            dialog_.notice(s_.files.text(443), kShortNotice);
            result = 0;
            break;
        }
        parental_.answer = answer;
        page_kept_.erase("secQ");
        break;
    }
    case 14: result = tried(1, typed_[19] == parental_.answer); break;
    case 15: {                                        // the master key, which is good on one day
        u8 mac[6] = {};
        if (s_.mac_address) s_.mac_address(mac);
        result = tried(2, typed_[20] == master_key(confirmation_number(mac), s_.clock.month, s_.clock.day));
        break;
    }
    }
    values_["funcResult"] = js::Value(result);
}

// A check of one kind forgets the wrong tries at the other two. 1: it was right, 2: it was not.
int SettingsScreen::tried(int which, bool right) {
    for (int i = 0; i < 3; i++)
        if (i != which) tries_[i] = 0;
    if (right) tries_[which] = 0;
    else if (tries_[which] < 255) tries_[which]++;
    return right ? 1 : 2;
}

js::Value SettingsScreen::get(const std::string& name) {
    if (of_clock(name)) {
        const Clock& c = s_.clock;
        return js::Value(name == "year" ? c.year - 2000 : name == "month" ? c.month : name == "date" ? c.day : name == "hour" ? c.hour : c.minute);
    }
    // Parental Controls. "rateSave" and "secQSave" are what Cancel goes back to.
    if (name == "master") {                           // the confirmation number
        u8 mac[6] = {};
        if (s_.mac_address) s_.mac_address(mac);
        return js::Value(confirmation_number(mac));
    }
    if (name == "pare_flag") return js::Value(parental_.on ? 1 : 0);
    if (name == "rate") return js::Value((int)parental_.rating);
    if (name == "secQ") return js::Value((int)parental_.question);
    if (name == "secA") return js::Value(parental_.answer);
    if (name == "restrictions") return js::Value((int)parental_.restrict);
    if (name == "rateSave") return js::Value(page_kept_.count("rate") ? page_kept_["rate"] : (int)console_parental_.rating);
    if (name == "secQSave") return js::Value(page_kept_.count("secQ") ? page_kept_["secQ"] : (int)console_parental_.question);
    if (name == "connectType1" || name == "connectType2" || name == "connectType3") return js::Value((int)network().type(name.back() - '1'));
    if (name == "useID") return js::Value(network().used());
    if (name == "connectTest" || name == "changeEnable") return js::Value(1);        // both are offered
    if (name == "macAddr" || name == "lanMac") {
        u8 mac[6] = {};
        if (name == "macAddr" && s_.mac_address) s_.mac_address(mac);
        if (name == "lanMac" && s_.lan_address) s_.lan_address(mac);
        char text[18];
        std::snprintf(text, sizeof text, "%02x-%02x-%02x-%02x-%02x-%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return js::Value(std::string(text));
    }
    if (name == "macAvailable") {                     // a USB LAN adapter in use
        u8 mac[6];
        return js::Value(s_.lan_address && s_.lan_address(mac) ? 1 : 0);
    }
    js::Value network_value;
    if (get_network(name, network_value)) return network_value;
    // Reading these keeps a copy to go back to, or goes back to it.
    if (name == "backupNCD") { draft(); return js::Value(0); }
    if (name == "resetNCD") { draft_.reset(); return js::Value(0); }
    // "languageSave": what was last confirmed, which Back goes back to.
    const bool kept = ends_with(name, "Save");
    const std::map<std::string, js::Value>& from = kept ? saved_ : values_;
    const auto f = from.find(kept ? name.substr(0, name.size() - 4) : name);
    return f == from.end() ? js::Value(0) : f->second;
}

void SettingsScreen::set(const std::string& name, const js::Value& v) {
    if (name == "se" || name == "excse") {
        // Heard once, however often a press asks for it (a link's handler and its script both do).
        se_ = (int)v.number();
        if (se_ == 4 && !mods_shown_) {                                          // Back: what was picked but not confirmed
            for (const char* k : kKept) values_[k] = saved_[k];
            set_picture(false);
            if (page_kept_.count("rate")) parental_.rating = (u8)page_kept_["rate"];
            if (page_kept_.count("secQ")) parental_.question = (u8)page_kept_["secQ"];
            page_kept_.clear();
        }
        return;
    }
    if (name == "menewii") {
        if (mods_shown_) mod_pressed((int)v.number());
        else backup_pressed((int)v.number());
        return;
    }
    if (name == "finish") { leaving_ = true; return; }
    if (of_clock(name)) { clock_set_[name] = (int)v.number(); return; }
    if (name == "formID") { asked_ = (int)v.number(); return; }
    if (name == "setstring") { take((int)v.number()); return; }
    for (const char* p : {"pare_flag", "rate", "rateSave", "secQ", "secQSave", "restrictions"})
        if (name == p) { set_parental(name, v); return; }
    if (name == "flush") { write_back(); return; }
    if (name == "profileID") { profile_ = (int)v.number(); wire_ = false; draft_.reset(); }
    if (set_network(name, v)) return;
    if (name == "selectWire") wire_ = true;
    if (name == "useID") {                                    // "Use this connection"
        NetConfig n = network();
        n.use(profile_);
        save_network(n);
        return;
    }
    // The Sensitivity page: its message, then the camera view, while the page waits for funcResult.
    if (name == "pageID" && v.number() == 30) {
        values_["funcResult"] = js::Value(0);
        dialog_.open(s_.files.text(447), s_.files.text(46));
        camera_ = 0;
        done_ = -1;
    }
    if (name == "funcID") {
        // The Sound page does without the music, so that its test sounds are heard.
        const int id = (int)v.number();
        Sounds* a = s_.sounds;
        // Parental Controls: keep them, clear them, read them afresh, take back the other restrictions.
        if (id == 21) save_parental(true);
        if (id == 22) {
            parental_.on = false;
            parental_.pin.clear();
            parental_.answer.clear();
            parental_.rating = 20;
            parental_.question = parental_.restrict = 0;
            save_parental(true);
        }
        if (id == 23) {
            read_parental();
            tries_[0] = tries_[1] = tries_[2] = 0;
        }
        // After "incorrect": the third wrong try in a row goes on to the next way in (PIN, secret
        // answer, master key), or gives up.
        if (id >= 12 && id <= 14) values_["funcResult"] = js::Value(tries_[id - 12] < 3 ? 2 : 1);
        if (id == 25) parental_.restrict = console_parental_.restrict;
        // What Parental Controls guards (77: the country, 78: WiiConnect24, 29: the rest). The page
        // waits while funcResult is 0; 1 lets it go on and 2 keeps it where it is.
        if (id == 29 || id == 77 || id == 78) {
            guarded_ = id;
            bool held = console_parental_.on && console_parental_.pin.size() == Parental::kPinDigits;
            if (held) { pin_window_.open(); held = pin_window_.active(); }
            if (held) values_["funcResult"] = js::Value(0);
            else if (id == 78) open_wiiconnect();
            else values_["funcResult"] = js::Value(1);
        }
        if (id == 82 && a && music_) { a->stop(music_, 20); music_ = 0; }
        if (id == 81 && a && !music_) music_ = a->play("WIPL_BGM_MENU");
        if (id == 81) { values_["soundId"] = saved_["soundId"]; apply_sound_mode(); }
        // Before a PIN is chosen: the warning that forgetting it has consequences. The page waits
        // while funcResult is 0, then goes on if it is 1 and back if it is 2.
        if (id == 26) ask_with(s_.files.text(351), 35, 46, 2, 1);
        if (id == 87) read_agreement();
        if (id == 88) {
            dialog_.open(s_.files.text(367), s_.files.text(321), s_.files.text(322));
            withdraw_ = dialog_.active() ? kAsked : kNotAsked;
        }
        // The Internet's pages: clear the connection, keep the wired one just chosen, test it, and
        // what is said once it is through.
        if (id == 24 && draft_) {                          // saved by hand
            NetConfig n = network();
            n.put(profile_, *draft_);
            save_network(n);
            draft_.reset();
        }
        if (id == 10 || (id == 24 && wire_)) {
            NetConfig n = network();
            if (id == 10) n.clear(profile_); else n.wire(profile_);
            save_network(n);
            wire_ = false;
        }
        if (id == 1) start_test();
        // Wireless networks: look for them (the page waits: 1 some were found, 2 none), show the list of
        // them (it waits for one to be picked: 1 it wants a key, 2 it does not), and take the list away.
        if (id == 2) {
            found_.clear();
            searching_ = true;
            values_["funcResult"] = js::Value(0);
            if (s_.start_scan) s_.start_scan();
        }
        if (id == 3 || id == 7) values_["funcResult"] = js::Value(0);
        if (id == 3 && !ap_list_.up()) ap_list_.open(found_);
        if (id >= 4 && id <= 6) ap_list_.close();
        if (id == 9) {
            // The console says it got through and asks about an update at once: only the first is said.
            std::string said = s_.files.text(365);
            const size_t latin = said.find('.'), wide = said.find("\xE3\x80\x82");
            if (latin != std::string::npos) said.erase(latin + 1);
            else if (wide != std::string::npos) said.erase(wide + 3);
            dialog_.open(said, s_.files.text(46));
            test_ = dialog_.active() ? kPassed : kNoTest;
            values_["funcResult"] = js::Value(dialog_.active() ? 0 : 2);
        }
        // A country has been confirmed: another one than the console's takes settings with it.
        if (id == 83) {
            const View place = Sysconf(s_.nand).bytes("IPL.SADR");
            if (place.n && place.p[0] != (int)get("country").number()) {
                ask_with(s_.files.text(452), 35, 46, 2, 1);
                country_asked_ = dialog_.active();
            } else values_["funcResult"] = js::Value(1);
        }
    }
    values_[name] = v;
    if (name == "dis_pos") set_picture(false);       // moved at once, to be judged
    if (name == "soundId") { apply_sound_mode(); s_.play("WIPL_SE_OUTPUT_MODE_SELECT"); }
}

NetConfig SettingsScreen::network() const {
    Bytes file;
    s_.nand.read(kNetworkFile, file);
    return NetConfig(file);
}

void SettingsScreen::save_network(const NetConfig& n) {
    if (n.ok() && !(s_.save_file && s_.save_file(kNetworkFile, n.file()))) log("the network settings were not saved");
}

void SettingsScreen::load_spinner() {
    try {
        if (!spinner_) spinner_.reset(new Layout(s_.files.layout("setting"), "it_waiting_a", s_.files.fonts));
        spin_.start(spinner_->anim("it_waiting_a_wait"));
    } catch (const Error&) { spinner_.reset(); }
}

// The console's network settings say which connection is used, so the one to be tried is made that
// first, and the file is put back if it does not get through.
void SettingsScreen::start_test() {
    NetConfig n = network();
    before_test_ = n.file();
    n.use(profile_);
    save_network(n);
    values_["funcResult"] = js::Value(0);
    test_ = kRunning;
    test_frames_ = 0;
    load_spinner();
    if (s_.start_net_test) s_.start_net_test();
}

void SettingsScreen::step_test() {
    if (test_ != kRunning || ++test_frames_ < kTestShown) return;
    const int result = s_.poll_net_test ? s_.poll_net_test() : -1;
    if (!result) return;
    if (result > 0) {
        NetConfig n = network();
        n.passed(profile_);
        save_network(n);
        test_ = kThrough;                              // the page notices within a second
        values_["funcResult"] = js::Value(1);
    } else {
        const int code = network_error_code(result, network().kind(profile_));
        save_network(NetConfig(before_test_));
        dialog_.open(s_.files.text(400) + std::to_string(code) + "\n" + s_.files.text(network_error_message(code, s_.set.region == 2)), s_.files.text(46));
        test_ = dialog_.active() ? kFailed : kNoTest;
        if (test_ == kNoTest) values_["funcResult"] = js::Value(2);
    }
}

Connection SettingsScreen::connection() const { return draft_ ? *draft_ : network().get(profile_); }

Connection& SettingsScreen::draft() {
    if (!draft_) draft_.reset(new Connection(network().get(profile_)));
    return *draft_;
}

bool SettingsScreen::get_network(const std::string& name, js::Value& v) const {
    static const char* const kNames[] = {"connectType", "selectSecKey", "securityKey", "dummySec", "ssID", "autoIP", "autoDNS", "autoProxy",
                                         "autoBasic", "ipAddr", "subnet", "gateway", "dns1", "dns2", "proxy", "proxyPort", "basicName", "basicPass", "mtu"};
    bool ours = false;
    for (const char* n : kNames) ours = ours || name == n;
    if (!ours) return false;
    const Connection c = connection();
    if (name == "connectType") v = js::Value(c.wired ? 1 : 2);
    else if (name == "selectSecKey") v = js::Value(security_choice(c.security));
    else if (name == "securityKey") v = js::Value(std::string(c.key.size(), '*'));
    else if (name == "dummySec") v = js::Value(std::string());             // the key asked for after a search: none yet
    else if (name == "ssID") v = js::Value(c.ssid);
    else if (name == "autoIP") v = js::Value(c.auto_ip ? 1 : 0);
    else if (name == "autoDNS") v = js::Value(c.auto_dns ? 1 : 0);
    else if (name == "autoProxy") v = js::Value(c.proxy ? 1 : 0);
    else if (name == "autoBasic") v = js::Value(c.proxy_auth ? 1 : 0);
    else if (name == "ipAddr") v = js::Value(dotted(c.ip));
    else if (name == "subnet") v = js::Value(dotted(c.mask));
    else if (name == "gateway") v = js::Value(dotted(c.gateway));
    else if (name == "dns1") v = js::Value(dotted(c.dns1));
    else if (name == "dns2") v = js::Value(dotted(c.dns2));
    else if (name == "proxy") v = js::Value(c.server);
    else if (name == "proxyPort") v = js::Value(c.port ? std::to_string(c.port) : std::string());
    else if (name == "basicName") v = js::Value(c.user);
    else if (name == "basicPass") v = js::Value(std::string(c.password.size(), '*'));
    else v = js::Value(std::to_string(c.mtu));
    return true;
}

bool SettingsScreen::set_network(const std::string& name, const js::Value& v) {
    const int n = (int)v.number();
    if (name == "changeConnectType") draft().wired = n == 1;
    else if (name == "selectSecKey") { security_before_ = draft().security; draft().security = security_number(n); }
    else if (name == "backSecKey") draft().security = security_before_;
    else if (name == "autoIP") { draft().auto_ip = n != 0; if (!n) draft().auto_dns = false; }   // no address, no servers either
    else if (name == "autoDNS") draft().auto_dns = n != 0;
    else if (name == "autoProxy") draft().proxy = n != 0;
    else if (name == "autoBasic") draft().proxy_auth = n != 0;
    else return false;
    return true;
}

int SettingsScreen::take_network(int what) {
    Connection c = connection();
    auto typed = [this](int id, std::string& s) { if (typed_.count(id)) s = typed_[id]; return typed_.count(id) != 0; };
    std::string s, t;
    switch (what) {
    case 3:                                           // the key: it has to suit the kind of security
        if (typed(2, s) || typed(22, s)) {             // by hand, or after a search
            std::string key;
            const bool wep = security_choice(c.security) == 1;
            if (!make_key(s, wep, key)) return 0;
            c.key = key;
            if (wep) c.security = key.size() == 13 ? 2 : 1;
        } else if (c.key.empty()) return 0;
        break;
    case 4: typed(3, c.ssid); break;
    case 5: {
        u8 ip[4], mask[4], router[4];
        std::memcpy(ip, c.ip, 4); std::memcpy(mask, c.mask, 4); std::memcpy(router, c.gateway, 4);
        if ((typed(4, s) && !address(s, ip)) || (typed(5, s) && !address(s, mask)) || (typed(6, s) && !address(s, router))) return 0;
        std::memcpy(c.ip, ip, 4); std::memcpy(c.mask, mask, 4); std::memcpy(c.gateway, router, 4);
        break;
    }
    case 6: {
        u8 first[4], second[4];
        std::memcpy(first, c.dns1, 4); std::memcpy(second, c.dns2, 4);
        if ((typed(7, s) && !address(s, first)) || (typed(8, s) && !address(s, second))) return 0;
        std::memcpy(c.dns1, first, 4); std::memcpy(c.dns2, second, 4);
        break;
    }
    case 7:
        typed(10, c.server);
        if (typed(11, t)) c.port = std::min(std::atoi(t.c_str()), 0xFFFF);
        break;
    case 8: typed(12, c.user); typed(13, c.password); break;
    case 9:
        if (typed(14, t)) { const int mtu = std::atoi(t.c_str()); if (!mtu || (mtu >= 576 && mtu <= 1500)) c.mtu = mtu; }
        break;
    }
    draft() = c;
    return 3;
}

bool SettingsScreen::refuses(const std::string& path) {
    if (mods_shown_ && ends_with(path, "mnwexit.html")) { leaving_ = true; return true; }
    // These two are left to the Wii Menu: their pages would claim to have done it.
    static const struct { const char* page; const char* said; } kElsewhere[] = {
        {"ommon0201", "To use the Nintendo Wi-Fi\nUSB Connector, please go to\nthe regular Wii Menu."},
        {"ommon0209", "To set up an AOSS connection,\nplease go to the regular\nWii Menu."}};
    for (const auto& n : kElsewhere)
        if (path.find(n.page) != std::string::npos) {
            dialog_.open(n.said, s_.files.text(46));
            told_ = dialog_.active();
            return true;
        }
    return false;
}

void SettingsScreen::ask_with(const std::string& message, int left, int right, int if_left, int if_right) {
    answers_[0] = if_left;
    answers_[1] = if_right;
    dialog_.open(message, s_.files.text(left), s_.files.text(right));
    values_["funcResult"] = js::Value(dialog_.active() ? 0 : if_right);
}

// WiiConnect24's page asks where to go: 6 to its own pages, 5 to the Internet's (where the user
// agreement is), 7 back. The console lets nobody in who has not agreed.
void SettingsScreen::open_wiiconnect() {
    if (Sysconf(s_.nand).number("IPL.EULA", 0)) values_["funcResult"] = js::Value(6);
    else ask_with(s_.files.text(370), 37, 46, 7, 5);
}

// Off puts standby and the disc slot's light out with it, and on brings both back, the light dim. The
// network's file says it too, in the bits Parental Controls takes from it for messages.
void SettingsScreen::switch_wiiconnect() {
    const bool on = get("nwc24").number() != 0;
    if (on == (Sysconf(s_.nand).number("NET.WCFG", 0) != 0)) return;
    values_["standby"] = values_["LED"] = saved_["standby"] = saved_["LED"] = js::Value(on ? 1 : 0);
    Bytes file;
    if (!s_.nand.read(kNetworkFile, file) || file.size() < 8) return;
    file[5] = !on ? 0 : console_parental_.on && (console_parental_.restrict & 2) ? 4 : 7;
    if (!(s_.save_file && s_.save_file(kNetworkFile, file))) log("the network settings were not saved");
}

// "Yes" at the user agreement: the console's own title for it (HAKx) shows the text and takes the answer.
// The page stays a moment before the menu goes dark for it.
void SettingsScreen::read_agreement() {
    for (const std::string& n : s_.nand.list("/title/00010008")) {
        Bytes tmd;
        if (n.size() != 8 || n.compare(0, 6, "48414b") || !s_.nand.read("/title/00010008/" + n + "/content/title.tmd", tmd)) continue;
        title_ = 0x0001000800000000ull | std::strtoul(n.c_str(), nullptr, 16);
        title_wait_ = kBeforeAgreement;
        return;
    }
    dialog_.open("This console has no user agreement\nto show.", s_.files.text(46));
    told_ = dialog_.active();
}

// What the console takes back with the agreement: WiiConnect24 goes with it, and so do standby and the
// disc slot's light.
void SettingsScreen::withdraw_agreement() {
    const Sysconf c(s_.nand);
    std::map<std::string, Bytes> changes;
    for (const char* name : {"IPL.EULA", "NET.WCFG", "IPL.IDL"}) { const View v = c.bytes(name); if (v.n) changes[name] = Bytes(v.n, 0); }
    if (!(s_.save_settings && s_.save_settings(changes))) { log("the agreement was not withdrawn"); return; }
    Bytes file;
    if (s_.nand.read(kNetworkFile, file) && file.size() >= 8 && file[5]) {
        file[5] = 0;
        if (!(s_.save_file && s_.save_file(kNetworkFile, file))) log("the network settings were not saved");
    }
    for (const char* k : {"nwc24", "standby", "LED"}) values_[k] = saved_[k] = js::Value(0);
}

// The ratings, the user agreement and WiiConnect24 all belong to the country they were chosen in.
void SettingsScreen::change_country() {
    const Sysconf c(s_.nand);
    const View place = c.bytes("IPL.SADR");
    if (!place.n) return;
    Bytes where(place.n, 0);                          // the address belonged to the old country
    where[0] = (u8)get("country").number();
    std::map<std::string, Bytes> changes{{"IPL.SADR", where}};
    auto clear = [&](const char* name) { const View v = c.bytes(name); if (v.n) changes[name] = Bytes(v.n, 0); };
    clear("IPL.EULA");
    clear("IPL.IDL");
    clear("NET.WCFG");
    if (!(s_.save_settings && s_.save_settings(changes))) { log("the country was not saved"); return; }
    Bytes file;
    if (s_.nand.read(kNetworkFile, file) && file.size() >= 8 && file[5]) {
        file[5] = 0;
        if (!(s_.save_file && s_.save_file(kNetworkFile, file))) log("the network settings were not saved");
    }
    parental_.on = false;
    parental_.pin.clear();
    parental_.answer.clear();
    parental_.rating = 20;
    parental_.question = parental_.restrict = 0;
    save_parental(true);
    read_parental();
    values_["nwc24"] = values_["standby"] = values_["LED"] = js::Value(0);
    for (const char* k : {"country", "nwc24", "standby", "LED"}) saved_[k] = values_[k];
}

void SettingsScreen::write_back() {
    if (mods_shown_) return;                          // nothing of the console's is shown, and nothing written
    auto changed = [this](const char* name) { return get(name).number() != get(std::string(name) + "Save").number(); };
    if (changed("dis_wide") || changed("progressive") || changed("pal")) {
        reshape_ = 0;
        new_mode_ = !changed("dis_wide");
    }
    saved_ = values_;
    page_kept_.clear();
    save_parental();
    switch_wiiconnect();
    s_.set.mono = get("soundId").number() == 0;
    s_.set.sensor_bar = (int)get("sensorBar").number();
    s_.set.dim_when_idle = get("screensaver").number() != 0;
    const int language = (int)get("language").number();
    if (language != s_.set.language) {                 // what settings itself says and types changes at once
        s_.set.language = language;
        s_.files.set_language(language);
        keyboard_.forget();
        ap_list_.forget();
        dialog_.forget();
        pin_window_.forget();
        keyboard_.load();
        dialog_.load();
    }
    apply_sound_mode();
    save();
    if (!clock_set_.empty()) set_clock();
}

void SettingsScreen::apply_sound_mode() {
    if (Sounds* a = s_.sounds) a->mono = get("soundId").number() == 0;
}

void SettingsScreen::sound(int n) {
    static const char* const kSounds[] = {"WIPL_SE_BT_PUSH", "WIPL_SE_BT_TARGETTING", "WIPL_SE_DECIDE", "WIPL_SE_CANCEL", "WIPL_SE_CHOICE_CHG", "WIPL_SE_GRAY_BUTTON"};
    if (n >= 1 && n <= 6) s_.play(kSounds[n - 1]);
    if (n == 2 && s_.ptr[pointer_].on) s_.shake(pointer_);
}

// MeNeWii's own pages: what is on the card and on a drive, and what of it is on the menu.
bool SettingsScreen::list_page(const std::string& name, ListPage& page) {
    if (mods_shown_) return mods_page(name, page);
    if (name == "mnw.html") {
        scanned_ = false;                             // looked for afresh each time from here
        page.title = "MeNeWii Settings";
        page.rows = {{"Game Backups", "mnw_games0.html", ""}, {"WAD Channels", "mnw_wads0.html", ""}};
        page.back = "index01.html";
        return true;
    }
    const bool games = !name.compare(0, 9, "mnw_games");
    if (!games && name.compare(0, 8, "mnw_wads")) return false;
    scan_backups();
    std::vector<int> of;
    for (size_t i = 0; i < backups_.size(); i++)
        if (backups_[i].disc == games) of.push_back((int)i);
    constexpr int kRows = 4;
    const int pages = std::max(1, ((int)of.size() + kRows - 1) / kRows);
    const int n = std::max(0, std::min(pages - 1, std::atoi(name.c_str() + (games ? 9 : 8))));
    const std::string stem = games ? "mnw_games" : "mnw_wads";
    page.title = games ? "Game Backups" : "WAD Channels";
    if (pages > 1) page.title += fmt("  %d/%d", n + 1, pages);
    for (int i = n * kRows; i < (int)of.size() && i < (n + 1) * kRows; i++) {
        const Backup& b = backups_[of[i]];
        std::string label = b.name;
        const std::vector<u32> letters = utf8_chars(label);
        if (letters.size() > 30) {
            label.clear();
            for (int k = 0; k < 28; k++) put_utf8(label, letters[k]);
            label += "...";
        }
        if (b.path.empty()) label = "(missing) " + label;
        else if (b.damaged) label = "(damaged) " + label;
        else if (s_.library.is_added(b.key)) label = "\xe2\x97\x8f " + label;  // a dot: on the menu
        page.rows.push_back({label, "", fmt("wii.menewii = %d", of[i])});
    }
    if (of.empty()) page.rows.push_back({games ? "No games found" : "No WAD files found", "", "wii.menewii = -1"});
    if (n > 0) page.left = stem + std::to_string(n - 1) + ".html";
    if (n + 1 < pages) page.right = stem + std::to_string(n + 1) + ".html";
    page.back = "mnw.html";
    return true;
}

// A section of Riivolution's mods, or a part of one: each option with its choice.
bool SettingsScreen::mods_page(const std::string& name, ListPage& page) {
    if (name.compare(0, 8, "mnw_mods")) return false;
    const int pages = std::max(1, (int)mod_pages_.size());
    const int n = std::max(0, std::min(pages - 1, std::atoi(name.c_str() + 8)));
    auto shortened = [](const std::string& s, size_t most) {
        const std::vector<u32> letters = utf8_chars(s);
        if (letters.size() <= most) return s;
        std::string out;
        for (size_t k = 0; k + 2 < most; k++) put_utf8(out, letters[k]);
        return out + "...";
    };
    page.title = "Riivolution";
    if (mod_pages_.empty())
        page.rows.push_back({mods_.unread ? "The XML files could not be read" : "No mods found for this game", "", "wii.menewii = -2"});
    else {
        const riiv::Section& section = mods_.sections[mod_pages_[n].first];
        page.title = shortened(section.name, 24);
        if (pages > 1) page.title += fmt("  %d/%d", n + 1, pages);
        const int from = mod_pages_[n].second;
        for (int i = from; i < (int)section.options.size() && i < from + kModRows; i++) {
            const riiv::Option& o = section.options[i];
            const std::string choice = o.chosen ? o.choices[o.chosen - 1] : "Disabled";
            page.rows.push_back({shortened(o.name, 18) + ": " + shortened(choice, 13), "", fmt("wii.menewii = %d", i)});
        }
    }
    page.rows.push_back({"Launch", "", "wii.menewii = -1"});
    // Round from the last page to the first, as in Riivolution.
    if (pages > 1) {
        page.left = "mnw_mods" + std::to_string((n + pages - 1) % pages) + ".html";
        page.right = "mnw_mods" + std::to_string((n + 1) % pages) + ".html";
    }
    page.back = "mnwexit.html";
    return true;
}

// A press moves an option on to its next choice, and from the last back to disabled.
void SettingsScreen::mod_pressed(int i) {
    s_.play("WIPL_SE_BT_PUSH");
    if (i == -1) {
        if (!mod_pages_.empty() && (!s_.card_store || !riiv::save(*s_.card_store, disc_, mods_))) {
            tell("The choices could not be saved\nto the SD card.");
            return;
        }
        launch_ = leaving_ = true;
        return;
    }
    const std::string at = browser_->path();
    const int n = std::atoi(at.c_str() + at.rfind("mnw_mods") + 8);
    if (i < 0 || n < 0 || n >= (int)mod_pages_.size()) return;
    std::vector<riiv::Option>& options = mods_.sections[mod_pages_[n].first].options;
    if (i >= (int)options.size()) return;
    options[i].chosen = (options[i].chosen + 1) % ((int)options[i].choices.size() + 1);
    changed_ = true;                                  // the page is made anew once its script has finished
}

void SettingsScreen::scan_backups() {
    if (scanned_) return;
    scanned_ = true;
    backups_.clear();
    for (int i = 0; s_.open_volume && i < kVolumes; i++)
        if (Volume* v = s_.open_volume(i))
            for (Backup& b : find_backups(*v, i))
                // One copy of each: the card's, where the drive has it too.
                if (std::none_of(backups_.begin(), backups_.end(), [&](const Backup& o) { return o.key == b.key; })) backups_.push_back(std::move(b));
    // What was put on the menu and is not where it was: followed if it turned up elsewhere, and
    // listed if it did not, so that it can be taken off. So is one that can no longer be read.
    BackupSource source;
    source.volume = s_.open_volume;
    source.common_key = s_.common_key;
    source.store = s_.card_store;
    u8 key[16];
    const bool can_read = s_.common_key && s_.common_key(key);
    const int language = Sysconf(s_.nand).number("IPL.LNG", 1);
    bool moved = false;
    const std::vector<Library::Added> added = s_.library.added();
    for (const Library::Added& a : added) {
        std::uint64_t size = 0;
        Volume* v = s_.open_volume ? s_.open_volume(a.volume) : nullptr;
        auto found = std::find_if(backups_.begin(), backups_.end(), [&](const Backup& b) { return b.key == a.key; });
        const bool there = v && v->size(a.path, size);
        if (!there && found != backups_.end()) {
            s_.library.moved(a.key, found->volume, found->path);
            moved = true;
            continue;
        }
        Backup gone = backup_of(a);
        if (there) {
            Channel c;
            if (!can_read || source.load(gone, language, c)) continue;
            // In the place of what was listed for it, or for the file.
            backups_.erase(std::remove_if(backups_.begin(), backups_.end(), [&](const Backup& b) { return b.key == a.key || (b.damaged && b.volume == a.volume && b.path == a.path); }), backups_.end());
            gone.damaged = true;
        }
        const std::string name = source.kept_name(a.key);
        if (!name.empty()) gone.name = name;
        if (!there) gone.path.clear();
        backups_.push_back(std::move(gone));
    }
    if (moved) { s_.library.save(s_); s_.channels_changed = true; }
}

void SettingsScreen::tell(const std::string& message) {
    dialog_.open(message, s_.files.text(46));
    told_ = dialog_.active();
}

void SettingsScreen::backup_pressed(int i) {
    s_.play("WIPL_SE_BT_PUSH");
    if (i < 0) { tell("Put .wbfs or .iso files in /wbfs or\n/games, and .wad files in /wad, on an\nSD card or a USB drive."); return; }
    if (i >= (int)backups_.size()) return;
    const bool there = s_.library.is_added(backups_[i].key);
    if (backups_[i].damaged && !there) { tell("That file is damaged or incomplete."); return; }
    dialog_.open(backups_[i].damaged ? "The file is damaged or incomplete.\nTake it off the Wii Menu?" : backups_[i].path.empty() ? "The file is not there. Take it off\nthe Wii Menu?" : there ? "Take this off the Wii Menu?\n(The file is not deleted.)" : "Put this on the Wii Menu?",
                 std::string("Yes"), std::string("No"));
    if (dialog_.active()) backup_asked_ = i;
}

void SettingsScreen::backup_toggle(int i) {
    const Backup b = backups_[i];
    BackupSource source;
    source.volume = s_.open_volume;
    source.common_key = s_.common_key;
    source.store = s_.card_store;
    source.can_play = find_cios(s_.nand) != 0;
    const char* told = nullptr;
    if (s_.library.is_added(b.key)) {
        s_.library.remove(b.key);
        source.forget(b.key);
        if (b.path.empty() || b.damaged) scanned_ = false;       // the list is made again
    } else {
        // Only what can be shown is added.
        u8 key[16];
        if (!s_.common_key || !s_.common_key(key)) { tell("This console's key could not be\nread, so the file cannot be opened."); return; }
        Volume* v = s_.open_volume ? s_.open_volume(b.volume) : nullptr;
        Channel c;
        if (!v || !source.load(b, s_.set.language, c)) { tell("This file could not be read. It\nmay be damaged or incomplete."); return; }
        s_.library.add(b.key, b.volume, b.path);
        if (!b.disc && !c.startable) told = wad_channel(*v, b.path) ? "Added. Starting it needs the d2x\ncIOS, which MeNeWii does not\ninstall." : "Added. It is not a kind of WAD\nthat can be started.";
    }
    s_.channels_changed = true;
    if (!s_.library.save(s_)) tell("The change could not be kept:\nthere is no SD card to write to.");
    const std::string at = browser_->path();          // a copy: the page that holds it goes
    browser_->open(at);                               // the list as it is now
    if (told) tell(told);
}

void SettingsScreen::log(const std::string& what) {
#ifndef GEKKO
    std::fprintf(stderr, "settings: %s\n", what.c_str());
#else
    (void)what;
#endif
}

void SettingsScreen::show() {
    browser_->update();
    if (browser_->drawn() == shown_) return;
    // The picture for a new page has whatever the one before last left in it.
    web::Area a = browser_->take_changed();
    if (shown_ == ~0u) a = {0, 0, web::kWidth, web::kHeight};
    shown_ = browser_->drawn();
    gfx::page_pixels(*now_, browser_->page().rgba.data(), a.x0, a.y0, a.x1, a.y1);
}

// A page asked for since last time: the one on the screen is kept to be turned away from.
void SettingsScreen::turned() {
    if (browser_->loads() == loads_) return;
    loads_ = browser_->loads();
    std::swap(now_, before_);
    shown_ = ~0u;
    typed_.clear();
    // The user agreement's page looks for this once a second and leaves unless it finds 0: it waits for a button.
    std::string at = browser_->path();
    for (char& ch : at) ch = (char)std::tolower((unsigned char)ch);
    if (at.find("eula_index") != std::string::npos) values_["funcResult"] = js::Value(0);
    holding_ = -1;
    turn_ = 0;
    turning_ = way_;
    way_ = 0;
}

void SettingsScreen::input() {
    if (!s_.ptr[pointer_].on)
        for (int i = 0; i < kPads; i++) if (s_.ptr[i].on) { pointer_ = i; break; }
    const Pointer& p = s_.ptr[pointer_];
    browser_->pointer(p.on && !hides_pointer(), page_x(p.x), p.y);
    turned();
    if (holding_ >= 0 && !(s_.ptr[holding_].held & kA)) { browser_->release(); holding_ = -1; }
    for (int i = 0; i < kPads && turn_ < 0 && !leaving_ && !keyboard_.active() && !dialog_.active() && !pin_window_.active(); i++) {
        const Pointer& q = s_.ptr[i];
        if ((q.down & kA) && q.on && camera_ < 0) {
            pointer_ = i;
            browser_->pointer(true, page_x(q.x), q.y);
            show();                                   // as it looks when it is left
            browser_->click();
            holding_ = i;
            if (asked_) ask();
        } else if (q.down & kPrev) browser_->key(37);     // only - and + turn the pages, not the D-pad
        else if (q.down & kNext) browser_->key(39);
        turned();
    }
}

bool SettingsScreen::step(bool input_on) {
    if (!browser_) return true;
    browser_->step(Shared::kStepMs);
    turned();
    // The keyboard and the pop-up take over from the page, from the frame after they are asked for.
    const bool typing = keyboard_.active(), asking = dialog_.active(), guarded = pin_window_.active();
    if (typing) {
        const bool gone = keyboard_.step(input_on);
        if (guarded) {                                // the PIN is in its window as the keypad leaves
            if (keyboard_.confirmed()) pin_window_.set_pin(keyboard_.text());
        } else if (gone && keyboard_.confirmed()) {
            typed_[editing_] = keyboard_.text();
            browser_->set_field(secret(editing_) ? std::string(typed_[editing_].size(), '*') : typed_[editing_]);
        }
    }
    // The sensitivity page's pop-up leads on to its camera view; the other one is a question.
    if (asking && dialog_.step(input_on)) {
        // What was said about a PIN has gone: then its window goes too, or starts again.
        if (backup_asked_ >= 0) {
            const int i = backup_asked_;
            backup_asked_ = -1;
            if (dialog_.chosen() == 0) backup_toggle(i);
        } else if (pin_said_) {
            pin_said_ = false;
            if (!pin_right_) pin_window_.clear();
            else {
                pin_window_.leave();
                if (guarded_ == 78 && !Sysconf(s_.nand).number("IPL.EULA", 0)) open_wiiconnect();
            }
        } else if (told_) {
            told_ = false;
        } else if (withdraw_ == kAsked) {
            withdraw_ = kNotAsked;
            if (dialog_.chosen() == 0) {
                withdraw_agreement();
                dialog_.open(s_.files.text(368), s_.files.text(46));
                withdraw_ = dialog_.active() ? kWithdrawn : kNotAsked;
            }
        } else if (withdraw_ == kWithdrawn) {
            withdraw_ = kNotAsked;
            values_["funcResult"] = js::Value(1);     // the page goes back to the Internet's
        } else if (test_ != kNoTest) {                // back to the connection's page
            test_ = kNoTest;
            values_["funcResult"] = js::Value(2);
        } else if (dialog_.chosen() >= 0 && camera_ < 0) {
            if (country_asked_ && dialog_.chosen() == 1) change_country();
            country_asked_ = false;
            values_["funcResult"] = js::Value(answers_[dialog_.chosen()]);
        }
    }
    if (guarded) switch (pin_window_.step(input_on && !typing && !asking)) {
        case PinWindow::kField:
            keyboard_.open({"", s_.files.text(345), Parental::kPinDigits, true, false, true});             // always empty
            break;
        case PinWindow::kQuit: values_["funcResult"] = js::Value(2); break;
        case PinWindow::kOk:
            pin_right_ = pin_window_.pin() == console_parental_.pin;
            pin_said_ = true;
            if (pin_right_) {                         // the page goes on behind the notice
                dialog_.notice(s_.files.text(330), kShortNotice);
                if (guarded_ != 78) values_["funcResult"] = js::Value(1);
                else if (Sysconf(s_.nand).number("IPL.EULA", 0)) values_["funcResult"] = js::Value(6);
            } else dialog_.open(s_.files.text(331), s_.files.text(46));
            break;
        case PinWindow::kNone: break;
    }
    if (input_on && !asking) camera();
    spin_.next();
    step_test();
    if (searching_) {
        const int done = s_.poll_scan ? s_.poll_scan(found_) : -1;
        if (done) {
            searching_ = false;
            values_["funcResult"] = js::Value(found_.empty() ? 2 : 1);
        }
    }
    const int picked = ap_list_.step(input_on && !typing && !asking && !guarded && turn_ < 0 && !hold_);
    if (picked >= 0) {
        Connection& c = draft();
        const Network& w = ap_list_.found()[picked];
        c.wired = false;
        c.ssid = w.ssid;
        c.security = w.security;
        c.key.clear();                                // another network's is of no use
        values_["funcResult"] = js::Value(w.security ? 1 : 2);
    }
    if (reshape_ >= 0) reshape();
    else if (turn_ >= 0) {
        if (++turn_ > (turning_ ? kBeforeSlide + kSlide : kBeforeCross + kCross)) {
            turn_ = -1;
            hold_ = turning_ ? kAfterSlide : kAfterCross;
        }
    } else if (hold_) hold_--;
    else if (input_on && !leaving_ && !title_ && !typing && !asking && !guarded) input();
    if (changed_) {                                   // the same page with the new choice: no turn, no sound
        changed_ = false;
        const std::string at = browser_->path();
        browser_->open(at);
        loads_ = browser_->loads();
        shown_ = ~0u;
        const Pointer& p = s_.ptr[pointer_];
        const int heard = se_;
        browser_->pointer(p.on, page_x(p.x), p.y);
        se_ = heard;
    }
    if (title_wait_ && !--title_wait_) leaving_ = true;
    sound(se_);
    se_ = 0;
    show();
    return leaving_;
}

// The page is as wide as the menu's own screens: on a 16:9 TV it keeps its shape in the middle. Its
// outermost pixels carry on as far as the screen goes, also while it slides.
float SettingsScreen::page_left() const { return gfx::kW / 2 - web::kWidth / 2 * page_scale(); }
float SettingsScreen::page_scale() const { return (float)gfx::kW / (s_.proj.wide ? 832 : web::kWidth); }
float SettingsScreen::page_x(float screen) const { return (screen - page_left()) / page_scale(); }

void SettingsScreen::draw(float light) {
    if (!browser_) return;
    const float left = page_left(), wide = web::kWidth * page_scale();
    auto page = [left, wide](const Tex& t, float moved, u32 tint) {
        const float u = -(left + moved) / wide, uv[4] = {u, 0, u + gfx::kW / wide, 1};
        gfx::image(*t, 0, 0, gfx::kW, gfx::kH, tint, uv);
    };
    const int k = turn_ - (turning_ ? kBeforeSlide : kBeforeCross);         // how far into the change
    if (turn_ < 0) page(now_, 0, grey(light));
    else if (k <= 0 || reshape_ >= 0) page(before_, 0, grey(light));
    else if (turning_) {
        const int i = std::min(k, kSlide) - 1;
        const float way = (float)turning_ * (s_.proj.wide ? 608.0f / 832 : 1);      // distances on a 16:9 screen are the narrower page's
        page(before_, -way * kSlid[i], grey(1));
        page(now_, way * (kApart - kSlid[i]), grey(1, kShown[i]));
    } else {
        page(before_, 0, grey(1));
        page(now_, 0, grey(1, (float)k / kCross));
    }
    draw_camera(light);
    ap_list_.draw();
    if (spinner_ && (test_ == kRunning || test_ == kThrough || test_ == kFailed)) {
        spin_.apply();
        spinner_->draw(s_.proj);
    }
    pin_window_.draw();
    if (keyboard_.active()) keyboard_.draw();
    dialog_.draw();
    const Dip& d = new_mode_ ? kModeDip : kShapeDip;
    if (reshape_ > d.darken) {
        const float dark = reshape_ <= d.dark ? (float)(reshape_ - d.darken) / (d.dark - d.darken) : clamp01((float)(d.bright - reshape_) / (d.bright - d.brighten));
        gfx::fill(0, 0, gfx::kW, gfx::kH, (u32)(255 * dark + 0.5f));
    }
}

}  // namespace mnw
