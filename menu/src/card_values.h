// The two 16-byte values the Wii Menu uses with the SD card key for the files it keeps on a card:
// where encrypting starts from, and what stands in a checksum's place while it is worked out. They
// are in the console's own menu program, and are taken from there. So are the certificates above
// the console's own, which checking a card file's signature takes.
#pragma once
#include "platform.h"

namespace mnw {

struct CardValues {
    u8 start[16], blank[16];
    Bytes issuers;      // as the menu hands them to the check, one after another
};

// Null if this console's menu program does not show them. Looked for once.
const CardValues* card_values(Nand& console);

}  // namespace mnw
