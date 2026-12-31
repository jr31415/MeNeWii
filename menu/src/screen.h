// What the menu's screens share: the console, the menu's files, the picture's proportions and
// the pointers. Times are frames, as in the console's own animations.
#pragma once
#include "backups.h"
#include "words.h"
#include "sd_channels.h"
#include "files.h"
#include "netconfig.h"
#include "sound.h"
#include "titles.h"

namespace mnw {

struct Pointer {                                      // one Wii Remote, or the GameCube Controllers
    bool on = false;                                  // aimed at the screen
    float x = 0, y = 0, roll = 0;                     // pixels; degrees, anticlockwise
    bool connected = false;                           // a remote is there, aimed or not
    int battery = 0;                                  // of it: bars of four
    u32 held = 0, down = 0, up = 0;
    u32 classic = 0;                                  // of held, what only a Classic Controller holds: it takes hold of nothing
    // What the remote's camera sees: up to four lights, as parts of its view from the left and from the
    // top, as someone behind the remote would see it.
    int lights = 0;
    float light_x[4] = {}, light_y[4] = {};
};

struct Shared;
struct Dumps;
// A channel's icon, set going as the menu's grid has it; null if it cannot be made.
std::shared_ptr<Picture> channel_icon(Shared& s, const Channel& c);
// What some channels' own programs, not run here, do to their icon or banner for the console's language.
void fit_language(Picture& p, const Channel& c, int language);

// How a memo's keyboard was last left. The Wii Menu keeps this while it runs and starts again from
// these.
struct MemoKeys {
    bool page = true;                                 // the page's keys, or the keypad
    int dictionary = 0;                               // whose words (words.h), 0 for the console's language
    bool words = false;                               // the bar of words is open
    int pad_mode = 2;                                 // of the keypad: Abc, abc, ABC, 123
};

struct Shared {
    Nand& nand;
    MenuFiles& files;
    Settings& set;
    Projection proj;
    Pointer ptr[kPads];
    Clock clock;
    // A remote's motor, on or off. Empty where there is none.
    std::function<void(int pad, bool on)> motor{};
    // A sound in a remote's own speaker (16-bit samples at 6000 Hz; volume as the settings file has it,
    // 0 to 127), and the speakers put away again. Empty where there are none.
    std::function<void(int pad, std::shared_ptr<const Bytes> pcm, int volume)> speak{};
    std::function<void()> speakers_off{};
    std::atomic<Sounds*> sounds{nullptr};             // null until they are loaded
    int play(const char* name) { Sounds* s = sounds; return s ? s->play(name) : 0; }          // starts a sound of the menu
    // The short shake a remote gives when its pointer comes onto something, as the Wii Menu times it:
    // 58 ms, and no other for 0.2 s (0.3 s on a channel or a day of the calendar). A cuts it short.
    struct Buzz { float ms = -1, rest = 0; bool on = false; } buzz[kPads] = {};
    // Call when something is newly pointed at, with the test for which pointer is on it.
    template <class F> void hover(const char* sound, F&& over, bool long_rest = false) {
        play(sound);
        for (int i = 0; i < kPads; i++) if (ptr[i].on && over(ptr[i])) shake(i, long_rest);
    }
    void shake(int pad, bool long_rest = false) { if (set.rumble && buzz[pad].ms < 0) buzz[pad] = {0, long_rest ? 300.0f : 200.0f, buzz[pad].on}; }
    void step_buzz() {                                // once a frame
        for (int i = 0; i < kPads; i++) {
            Buzz& b = buzz[i];
            if (b.ms >= 0 && (ptr[i].down & kA)) b.rest = 300, b.ms = std::max(b.ms, 58.4f);
            const bool on = set.rumble && b.ms >= 0 && b.ms < 58.3f;
            if (on != b.on && motor) motor(i, on);
            b.on = on;
            if (b.ms >= 0 && (b.ms += kStepMs) >= b.rest) b.ms = -1;
        }
    }
    // Runs work beside the picture, if the machine can; otherwise at once.
    std::function<void(std::function<void()>)> background = [](std::function<void()> f) { f(); };
    Words* words = nullptr;                           // the menu's own dictionary; null where there is none
    MemoKeys memo_keys{};
    DiscInfo disc{};                                  // what the disc drive holds, kept up to date by the platform
    bool card = false;                                // an SD card is in the slot, kept up to date likewise
    // The SD card (0) and a USB drive (1) as places to find backups; null while one is not there. And
    // the console's key to what they hold. Empty where there is neither.
    std::function<Volume*(int)> open_volume{};
    std::function<bool(u8 key[16])> common_key{};
    // The card's files, opened afresh and held open until the next call; null if it cannot be read. And the console's own
    // decryption for what channels are saved as. Both empty where there is no card slot.
    std::function<Nand*()> open_card{};
    CardDecrypt card_decrypt{};
    // For putting a save on the card: the same key the other way round; the console's signature over
    // 20 bytes, with the certificate of the key that made it; the console's own certificate (both
    // 0x180 bytes) and number; and the writing itself. All empty or null where there is no card slot.
    CardDecrypt card_encrypt{};
    std::function<bool(const u8 hash[20], u8 signature[60], u8 certificate[0x180])> sign{};
    std::function<bool(u8 certificate[0x180])> device_cert{};
    std::function<bool(u32& id)> device_id{};
    CardStore* card_store = nullptr;
    Dumps* dumps = nullptr;                           // copying the disc in the drive (disc_copy.h); null: not here
    // The other way: the console's check of a signature with its certificates (the console's own,
    // then the signer's), and the writing into a title's save.
    std::function<bool(const u8 hash[20], const u8 signature[60], const Bytes& certificates)> verify{};
    SaveStore* save_store = nullptr;
    TitleExport* title_export = nullptr;
    TitleImport* title_import = nullptr;
    // The GameCube's Memory Cards, and whether there is something in each slot, kept up to date like
    // the SD card. Null where there are no slots.
    GcCards* gc_cards = nullptr;
    bool memcard[2] = {};
    // From a keyboard on a USB port, also kept up to date by the platform: what was typed since the
    // last frame (characters, 8 Backspace, 13 Enter, 27 Escape), and whether Backspace is still down.
    std::vector<u32> typed{};
    bool erase_held = false;
    // Puts new values into the console's settings file: settings the file has, each in its own size.
    // False: not saved. Empty where there is nothing to save to.
    std::function<bool(const std::map<std::string, Bytes>&)> save_settings{};
    // Writes over another file of the console's, of the same size. False: not saved.
    std::function<bool(const std::string& path, const Bytes& data)> save_file{};
    // Makes a file of the console's, open to all, or gives an existing one new contents; and deletes one.
    std::function<bool(const std::string& path, const Bytes& data)> make_file{};
    std::function<bool(const std::string& path)> remove_file{};
    // Removes a title, or only its program files, through the console's title manager. False, or
    // empty: the files are removed one by one instead.
    std::function<bool(std::uint64_t title, bool contents_only)> es_delete{};
    bool channels_changed = false;                    // one came or went: the menu's grid is to be made anew
    Library library{};                                // the menu's own record of its channels
    bool no_home = false;                             // the HOME Menu stays shut while files are being changed
    // Writes part of one of the console's files; its size stays.
    std::function<bool(const std::string& path, u32 off, const Bytes& data)> patch_file{};
    // Keeps WiiConnect24 from collecting mail while the menu changes the inbox, and lets it go on.
    // False: it is busy, leave the inbox be. Empty where nothing collects.
    std::function<bool(bool hold)> hold_mail{};
    // The universal time WiiConnect24 goes by, in seconds since 1970; 0 if the console cannot say.
    std::function<std::uint64_t()> universal_time{};
    // The network. A test tries the connection the console's settings file says is used, and runs on
    // its own: polled, it says 0 while it does, 1 once through and -1 if it failed. Empty where there is none.
    std::function<bool(u8 mac[6])> mac_address{};
    // A USB LAN adapter's: looked for when asked, and there once it is known and the link is wired.
    std::function<void()> look_for_lan{};
    std::function<bool(u8 mac[6])> lan_address{};
    std::function<void()> start_net_test{};
    std::function<int()> poll_net_test{};             // 0 at work, 1 through, else how it failed (netconfig.h)
    // A search for wireless networks, run and polled the same way: then 1 with what it found.
    std::function<void()> start_scan{};
    std::function<int(std::vector<Network>&)> poll_scan{};
    // The picture on the TV: its shape, and how far it is moved sideways (as IPL.DH has it). Empty
    // where there is no TV.
    std::function<void(bool wide, int offset)> set_picture{};
    std::function<void(bool progressive, bool rgb60)> set_mode{};     // the TV's mode; frame_ms follows
    std::function<void(bool dimmed)> set_dimmed{};    // the picture darkened against burn-in, or as it was
    // Lets the remotes go and waits for them to be connected afresh, or stops waiting.
    std::function<void(bool on)> search_remotes{};
    bool component_cable = false;                     // the TV can be given a progressive picture
    float frame_ms = 1000.0f / 60;                    // how long a frame of the TV is: 20 at 50 Hz
    static constexpr float kStepMs = 1000.0f / 60;    // and a step of the menu, on any TV
    bool fresh = true;                                // false in a frame's second step: the pointers have not moved
    std::int64_t clock_shift = 0;                     // seconds the settings have moved the clock by; the platform adds it
    u32 down() const { u32 b = 0; for (const Pointer& p : ptr) b |= p.down; return b; }
    // Button b was pressed by a pointer for which the test holds.
    template <class F> bool pressed(u32 b, F&& over) const { for (const Pointer& p : ptr) if (p.on && (p.down & b) && over(p)) return true; return false; }
    template <class F> bool any(F&& over) const { for (const Pointer& p : ptr) if (p.on && over(p)) return true; return false; }
};

// The shape of the menu's tiles, from the pictures its sheet is cut with, for tiles drawn elsewhere.
class TileShape {
public:
    explicit TileShape(Shared& s);                    // where the pictures are missing, tiles stay square
    void clip(const Mtx& at) const;                   // confines drawing to a tile at `at`; gfx::clip_end after
    void rim(const Mtx& at, float alpha) const;       // ... and the thin edge around it
private:
    Shared& s_;
    Tex outside_, edge_;
};

// The little name tags: they appear a moment after the pointer comes to rest on something.
class Balloons {
public:
    explicit Balloons(Shared& s);
    // Centre; edges it may not cross (as on a 4:3 screen); frames until it appears and is heard; whether it names a tile.
    struct Place { float x = 0, y = 0, left = -274, right = 274; int delay = 17, sound = 17; bool tile = false; };
    // Call every frame with what is under the pointer now ("" for nothing).
    void point(const std::string& text, const Place& at);
    void drop();                                      // fade out now
    void clear() { items_.clear(); now_.clear(); }    // gone at once
    void step();
    void draw(const Mtx& view = Mtx());
private:
    struct Item { std::string text; Place at; int age; Play play; bool leaving; };
    Shared& s_;
    Layout lyt_;
    const Anim* inout_;
    std::vector<Item> items_;
    std::string now_;
};

// The hands that show where the remotes point: open, or closed while something is held.
class Cursors {
public:
    explicit Cursors(Shared& s);
    void draw();
    bool grab[kPads] = {};
    // A pointer pulling at a page shows no hand: in its place a mark where it took hold, or while the
    // page moves an arrow from there, up or down. (x, y) pixels; dy how far down it has pulled.
    struct Pull { bool on = false, moving = false; float x = 0, y = 0, dy = 0; } pull[kPads];
private:
    Shared& s_;
    std::vector<std::unique_ptr<Layout>> open_, shut_;
    std::unique_ptr<Layout> arrow_;
};

// Fades between screens: brightness goes from black to full in equal steps.
struct Fade {
    int at = 0, len = 0;                              // at counts from 0 (black) to len (clear)
    int dir = 0;
    void in(int n) { len = n; at = 0; dir = 1; }
    void out(int n) { len = n; at = n; dir = -1; }
    void step() { at += dir; if (at <= 0) { at = 0; if (dir < 0) dir = 0; } if (at >= len) { at = len; if (dir > 0) dir = 0; } }
    bool busy() const { return dir != 0; }
    float shown() const { return std::max(0.0f, std::min((float)len, at + dir * between_frames)); }         // as drawn
    // The console rounds down the opacity of whatever is coming: the picture, or the black.
    void draw(u32 rgb = 0) const {
        const float a = shown();
        if (a < len) gfx::fill(0, 0, gfx::kW, gfx::kH, rgb | (u32)(dir < 0 ? (int)(255 * (len - a) / len) : 255 - (int)(255 * a / len)));
    }
};

}  // namespace mnw
