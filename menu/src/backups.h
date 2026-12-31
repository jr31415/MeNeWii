// What an SD card or a USB drive holds that can be on the menu: disc backups (.wbfs and .iso), channel
// files (.wad), GameCube games (.iso and .gcm) and homebrew apps (/apps): finding them, reading the
// banner each carries or making one (channel_art.h), and putting the chosen ones on the menu as
// channels. The files are only read, and nothing is installed on the console.
#pragma once
#include <functional>

#include "disk_fs.h"
#include "library.h"

namespace mnw {

constexpr int kVolumes = 2;                           // the SD card, then a USB drive
extern const char* const kVolumeNames[kVolumes];

struct Backup {
    enum Kind { kDisc, kWad, kGameCube, kApp };       // a Wii disc's image, a WAD, a GameCube disc's, an app
    Kind kind = kDisc;
    int volume = 0;
    std::string path;                                 // from the volume's root
    std::string key;                                  // "game:RMCE01", "wad:0001000148414241", "gc:GALE01", "app:name"
    std::string code;                                 // "RMCE", "HABA"
    std::string name;                                 // the disc's or the file's, until the banner is read
    bool damaged = false;                             // named as a backup, and cannot be read as one
};

// The one the menu's record says was added.
Backup backup_of(const Library::Added& a);

// Those on a volume: discs (Wii's and GameCube's) in /wbfs and /games, WADs in /wad, and in folders
// there; apps in /apps. Only their first bytes are read, so no key is needed.
std::vector<Backup> find_backups(Volume& v, int which);

// A disc image's first eight bytes: the game, then which disc and which revision it is.
bool disc_header(Volume& v, const std::string& path, u8 head[8]);

// The banner file of one (a disc's opening.bnr, a WAD's first content), decrypted. `common_key` is
// the console's. Throws Error if the file is not what it should be.
Bytes read_banner(Volume& v, const Backup& b, const u8 common_key[16]);

// The banner of the disc in the drive, from its sectors as they are on it: decrypted here, without the
// console's system opening its partition. Throws Error if they will not read, or are not this key's.
Bytes drive_banner(DiscReader& disc, const u8 common_key[16]);

// The program of a WAD channel that has all it needs in it (homebrew, or a forwarder to an app on the
// card), to be run straight from the file. False for one that has its data in other parts, which only
// an installed title can reach (Virtual Console, WiiWare). Where there is a small loader that would
// read the program from an installed title, the program itself is taken. `dol` null: only asked whether.
bool wad_program(Volume& v, const std::string& path, const u8 common_key[16], Bytes* dol);

// A channel with data of its own (Virtual Console, WiiWare) reaches it through the system, by the
// channel's number. So it is unpacked onto the SD card in the shape of the console's memory, and d2x
// is told to serve that in the memory's place (booter.cpp). Its saves are made there too.
constexpr const char* kEmuNand = "/menewii/nand";
bool wad_channel(Volume& v, const std::string& path);   // whether a WAD is such a channel
struct Unpacked {
    std::uint64_t title = 0;
    Bytes program;                                    // ready to run (.dol)
};
// Unpacks what is not on the card already, and hands back the channel's program. `console`: its own
// memory, only read, for the parts channels share. False, with `why`, if it cannot be done.
bool wad_unpack(Volume& from, const std::string& path, const u8 common_key[16], Nand& console, Volume& card, CardStore& store, Unpacked& out, std::string& why);

// Where a program may be put: between the low words the system keeps and the program that puts it
// there, or in the second memory below where it waits to be put.
constexpr u32 kProgramLow = 0x80003400, kProgramHigh = 0x81330000, kProgramLow2 = 0x90000000, kProgramHigh2 = 0x92000000;
constexpr u32 kMostProgram = 16u << 20;
// Whether these first 0x100 bytes are those of a program (a .dol) of `size` bytes that can be run so.
bool is_program(const u8* head, u64 size);
// Makes a program's file one that can be run: a .dol stays as it is, an .elf is laid out as a .dol.
bool to_program(Bytes& file);
// The app in a folder of the card, as the Homebrew Channel has them (boot.dol or boot.elf). `dol` null:
// only asked whether there is one.
bool app_program(Volume& card, const std::string& folder, Bytes* dol);

// Where a disc's image lies on its card or drive, as the d2x cIOS takes it: which sectors of the
// device hold which of the disc. What no run covers, up to `size`, reads as noughts.
struct DiscMap {
    struct Run { u32 at, sector, count; };            // the disc's sector, the device's, how many
    std::vector<Run> runs;
    u32 size = 0;                                     // of the whole disc, in sectors
    u32 sector_size = 512;
};
constexpr size_t kMostRuns = 20000;                   // what d2x takes
// False, with `why`, if the file cannot be followed.
bool map_disc(Volume& v, Disk& disk, const std::string& path, DiscMap& out, std::string& why);

// The words an app is to be started with besides its own path: those its meta.xml lists.
std::vector<std::string> app_arguments(Volume& v, const std::string& folder);

// Nintendont, which starts GameCube games from a card or drive: the volume whose apps/nintendont has
// it, the card's before the drive's; -1 if neither has.
constexpr const char* kNintendont = "/apps/nintendont/boot.dol";
int find_nintendont(const std::function<Volume*(int)>& volume);
// The settings it is started with (its NIN_CFG, as its source has it), for the game at `path` of the
// volume `which`: those of its own nincfg.bin where `saved` has one, else its usual ones.
// A virtual Memory Card (/saves/*.raw, on the card or drive) holds the game's saves unless the user has
// chosen otherwise there and a real card is in slot A to take them.
Bytes nintendont_settings(const Bytes& saved, int which, const std::string& path, const u8 game_id[4], bool card_in_slot);

// The channels the menu's record says have been added.
struct BackupSource : ChannelSource {
    std::function<Volume*(int)> volume;               // null while it is not there
    std::function<bool(u8 key[16])> common_key;
    const Library* library = nullptr;
    GcCards* memory_cards = nullptr;                  // for the icons of GameCube games' saves
    bool can_play = false;                            // there is a cIOS to start disc backups with
    std::vector<Channel> channels(Nand& console, int language) override;
    // One of them as a channel, its banner read now and again whenever a part of it is wanted.
    bool load(const Backup& b, int language, Channel& c);
    // What is kept on the card of each, so that the menu does not have to open every image each time:
    // in /menewii/cache, its name and icon in one file and its whole banner in another.
    CardStore* store = nullptr;
    void forget(const std::string& key);              // removes both
    std::string kept_name(const std::string& key);    // "" if there is none

private:
    bool make(const Backup& b, int language, Channel& c);           // a GameCube game's or an app's
    bool load_made(const Backup& b, int language, Channel& c);      // ... kept small
    std::shared_ptr<const Bytes> banner(const Backup& b);
    bool from_cache(const Backup& b, int language, std::uint64_t size, Channel& c);
    void to_cache(const Backup& b, int language, std::uint64_t size, u32 runs, const Channel& c, const Bytes& data);
    std::string last_key_;                            // the banner read last is kept: icon, picture and
    std::shared_ptr<const Bytes> last_;               // sound are asked for one after another
};

}  // namespace mnw
