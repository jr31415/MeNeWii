// What the menu needs from the machine it runs on. Implemented for the console (src/wii)
// and for the desktop preview (src/host).
#pragma once
#include <array>
#include <memory>
#include <vector>

#include "util.h"

namespace mnw {

// Read-only view of the console's internal memory. The menu never writes to it.
struct Nand {
    virtual ~Nand() {}
    virtual bool read(const std::string& path, Bytes& out, u32 off = 0, u32 len = 0xFFFFFFFF) = 0;   // short files give short results
    virtual std::vector<std::string> list(const std::string& path) = 0;
    // The installed titles as the console's title manager counts them off, which is the order the
    // menu goes by. Empty: there is none to ask, and the folders are read instead.
    virtual std::vector<std::uint64_t> titles() { return {}; }
    // A file's length; false if there is no file there (nothing, or a folder).
    virtual bool size(const std::string& path, u32& bytes) {
        Bytes all;
        if (!read(path, all)) return false;
        bytes = (u32)all.size();
        return true;
    }
    // Who may do what with a file or folder (owner, group, others: two bits each) and its attribute.
    // Left as they are if this cannot be told.
    virtual void attributes(const std::string&, u8&, u8&) {}
    // What a folder and all in it take up: blocks of 16 KB, and files and folders. False: cannot say.
    virtual bool usage(const std::string&, u32&, u32&) { return false; }
};
// An SD card or a USB drive with backups on it: only read, and files there may be bigger than 4 GB
// all told.
struct Volume {
    struct Entry { std::string name; bool folder; };
    virtual ~Volume() {}
    virtual std::vector<Entry> entries(const std::string& dir) = 0;
    virtual bool size(const std::string& path, std::uint64_t& bytes) = 0;
    virtual bool read(const std::string& path, std::uint64_t off, u32 len, Bytes& out) = 0;    // all of len, or false
};

// Putting a save back into a title's data folder, owned by the title, as the Wii Menu does: the files
// are put aside first, and moved in only when all are written. Names are from the data folder; a
// folder comes before what it holds. Nothing else may use internal memory from begin() to end().
struct SaveStore {
    enum Result { kOk, kNotPlayed, kExists, kFailed };
    virtual ~SaveStore() {}
    virtual Result check(std::uint64_t title) = 0;    // whether begin() would take it: installed, and no save yet
    virtual Result begin(std::uint64_t title) = 0;
    virtual bool folder(const std::string& name, u8 perm, u8 attr) = 0;
    virtual bool create(const std::string& name, u8 perm, u8 attr) = 0;
    virtual bool write(const u8* data, size_t len) = 0;           // at the end of the file last created
    virtual bool commit() = 0;
    virtual void end() = 0;                           // drops what was not committed
};

// Reading an installed title out of the console as IOS hands it over for a card: its contents come
// encrypted with a key that only this console has.
struct TitleExport {
    virtual ~TitleExport() {}
    virtual bool begin(std::uint64_t title, const Bytes& tmd) = 0;   // tmd: the installed one, which IOS must give back
    virtual bool open(u32 content) = 0;
    // The next len bytes of the open content (16 KB at most; all but the last a multiple of 64), then zeros up to a multiple of 64.
    virtual bool read(size_t len, Bytes& out) = 0;
    virtual bool close() = 0;
    virtual void end() = 0;
};

// Installing a title from the form a card has it in, through IOS. Nothing of it is kept unless commit().
struct TitleImport {
    virtual ~TitleImport() {}
    virtual bool begin(const Bytes& tmd) = 0;         // its description, which IOS checks the signature of
    virtual bool open(std::uint64_t title, u32 content) = 0;
    virtual bool write(const u8* data, size_t len) = 0;       // of the open content, encrypted: 16 KB at most
    virtual bool close() = 0;                         // false: not what the description says it is
    virtual bool commit() = 0;
    virtual void end() = 0;
};

// Writing to the SD card, one file at a time, while the card stays as open_card() took it up.
struct CardStore {
    virtual ~CardStore() {}
    virtual std::uint64_t room() = 0;                 // bytes free
    // An empty file at this path, its folders made; then written in any order, and closed.
    virtual bool create(const std::string& path) = 0;
    virtual bool write(u32 at, const u8* data, size_t len) = 0;
    virtual bool close() = 0;
    virtual bool remove(const std::string& path) = 0;
};

// The disc in the drive, sector by sector: for a copy of it.
struct DiscReader {
    virtual ~DiscReader() {}
    // off and len are whole sectors of 2 KB. False: the disc would not give them.
    virtual bool read(std::uint64_t off, u32 len, u8* to) = 0;
    virtual std::string trouble() const { return ""; }            // a few letters on why the last read() failed
};

// The card or drive a disc is copied to.
struct CopyTarget {
    virtual ~CopyTarget() {}
    virtual std::uint64_t room() = 0;                 // bytes free
    virtual std::uint64_t size(const std::string& path) = 0;      // 0: there is no such file
    virtual bool create(const std::string& path) = 0; // empty, its folders made
    virtual bool write(const u8* data, u32 len) = 0;  // at the end of the one made
    virtual bool close() = 0;
    virtual bool rename(const std::string& from, const std::string& to) = 0;
    virtual void remove(const std::string& path) = 0;
};

// The Memory Cards in the GameCube slots (0 is A, 1 is B). A file is the card's 64-byte directory
// entry for it and its blocks of 8 KB. One card is taken up at a time, from open() to close().
struct GcCards {
    enum State { kNone, kOk, kUnusable, kUnformatted };  // unformatted: or damaged, and only formatting would help
    using Entry = std::array<u8, 64>;
    virtual ~GcCards() {}
    virtual State open(int slot) = 0;
    virtual void close() = 0;
    virtual bool files(std::vector<Entry>& out, u32& free_blocks) = 0;   // in the order of the card's directory
    virtual bool read(const Entry& file, u32 off, u32 len, Bytes& out) = 0;     // off and len multiples of 512
    // A new file with this entry (all of it but where its blocks are). Nothing of it is left if it fails.
    virtual bool create(const Entry& file, const Bytes& data) = 0;
    virtual bool remove(const Entry& file) = 0;
};

enum Button : u32 {
    kA = 1, kB = 2, kHome = 4, kPrev = 8, kNext = 16,
    kLeftKey = 32, kRightKey = 64, kUpKey = 128, kDownKey = 256,
    kArrows = kLeftKey | kRightKey | kUpKey | kDownKey,
};
constexpr int kPads = 5;                              // four remotes, then all GameCube controllers together
struct Pad {
    bool on = false, pointing = false;
    float x = 0, y = 0, roll = 0;                     // pointer in logical units; roll in radians
    u32 held = 0, down = 0, up = 0;
    int battery = -1;                                 // 0..4, -1 unknown
};

struct Clock { int year = 2006, month = 11, day = 19, weekday = 0, hour = 12, minute = 0, second = 0; };

// What is in the disc drive. Reading a disc takes a while: kReading until there is something to show.
struct DiscInfo {
    enum State { kEmpty, kReading, kWii, kGameCube, kUnreadable } state = kEmpty;
    std::string id;                                   // "RMGE01"
    int number = 0, version = 0;                      // of a set of discs, and of the pressing
    int region = -1;                                  // the disc's: 0 Japan, 1 America, 2 Europe, 4 Korea
    std::shared_ptr<const Bytes> banner;              // a Wii disc's opening.bnr
    std::array<u8, 16> ratings{};                     // ... and its age ratings
    bool playable() const { return state == kWii || state == kGameCube; }
};

struct Settings {
    int language = 1;                                 // SYSCONF numbering: ja en de fr es it nl zh-Hans zh-Hant ko
    int region = 1;                                   // 0 J, 1 U, 2 E, 4 K
    bool rumble = true, dim_when_idle = true, mono = false;
    int sensor_bar = -1;                              // as set in the menu: 0 below the screen, 1 above; -1: the console's
    bool vwii = false;                                // a Wii U's Wii mode, whose menu has no Wii Settings
};

// The console's own menu as a title, under which Priiloader stands.
constexpr std::uint64_t kSystemMenuTitle = 0x0000000100000002ull;

enum class Leave { kNone, kTitle, kDisc, kBackup, kRiivolution, kWiiMenu, kPriiloader, kHomebrew, kRestart, kPowerOff };

}  // namespace mnw
