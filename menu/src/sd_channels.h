// The channels saved on an SD card, as the Wii Menu lists them (its functions are those of the
// wii-ipl decompilation, iplNandSDWorker): /private/wii/title/<code>/content.bin holds a channel, the
// start of it (its names and its icon) encrypted with the console's own key for SD cards, and
// /private/wii/loc.dat which of the 240 places each one is in. Nothing is written to the card.
#pragma once
#include <functional>

#include "titles.h"

namespace mnw {

// Decrypts, in place, a multiple of 16 bytes (AES-128 in CBC mode) with the console's SD card key,
// which never leaves the console. False: it could not be done.
using CardDecrypt = std::function<bool(const u8 iv[16], Bytes& data)>;

constexpr int kSdPlaces = 240;                        // twenty pages of twelve

// Where the card keeps the channel with this title.
std::string card_channel_path(u64 id);

// A channel file on the card, as Data Management lists it.
struct CardChannel {
    Channel channel;
    u32 bytes = 0;
    bool broken = false;                              // its header cannot be read
};

class SdChannels {
public:
    // Every channel file of the card, in the order the card lists its folders.
    static std::vector<CardChannel> list(Nand& card, Nand& console, const CardDecrypt& decrypt, int language);
    // The channels of the card by place; null where a place is empty. Names only: see icon().
    static std::vector<std::shared_ptr<Channel>> read(Nand& card, Nand& console, const CardDecrypt& decrypt, int language);
    // A channel file's header, decrypted and found whole. False: there is none such.
    static bool header(Nand& card, Nand& console, const CardDecrypt& decrypt, u64 id, Bytes& head);
    // Reads a channel's icon off the card into it, to be taken out with load_part. False: damaged.
    static bool icon(Nand& card, Nand& console, const CardDecrypt& decrypt, Channel& c);
};

}  // namespace mnw
