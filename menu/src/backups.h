// Disc backups (.wbfs and .iso) and channel files (.wad) on an SD card or a USB drive: finding them,
// reading the banner each carries, and putting the chosen ones on the menu as channels. The files
// are only read, and nothing is installed on the console.
#pragma once
#include <functional>

#include "library.h"

namespace mnw {

constexpr int kVolumes = 2;                           // the SD card, then a USB drive
extern const char* const kVolumeNames[kVolumes];

struct Backup {
    bool disc = true;                                 // a disc's image; otherwise a WAD
    int volume = 0;
    std::string path;                                 // from the volume's root
    std::string key;                                  // "game:RMCE01", "wad:0001000148414241"
    std::string code;                                 // "RMCE", "HABA"
    std::string name;                                 // the disc's or the file's, until the banner is read
};

// Those on a volume: discs in /wbfs and /games, WADs in /wad, and in folders there. Only their first
// bytes are read, so no key is needed.
std::vector<Backup> find_backups(Volume& v, int which);

// The banner file of one (a disc's opening.bnr, a WAD's first content), decrypted. `common_key` is
// the console's. Throws Error if the file is not what it should be.
Bytes read_banner(Volume& v, const Backup& b, const u8 common_key[16]);

// The channels the menu's record says have been added.
struct BackupSource : ChannelSource {
    std::function<Volume*(int)> volume;               // null while it is not there
    std::function<bool(u8 key[16])> common_key;
    const Library* library = nullptr;
    std::vector<Channel> channels(Nand& console, int language) override;
    // One of them as a channel, its banner read now and again whenever a part of it is wanted.
    bool load(const Backup& b, int language, Channel& c);

private:
    std::shared_ptr<const Bytes> banner(const Backup& b);
    std::string last_key_;                            // the banner read last is kept: icon, picture and
    std::shared_ptr<const Bytes> last_;               // sound are asked for one after another
};

}  // namespace mnw
