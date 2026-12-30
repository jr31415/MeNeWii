// Putting a card's channel back into the console's memory, as the Wii Menu does: its description and
// its parts, as they are on the card, handed to IOS's title import, which checks the description's
// signature and, decrypting with the console's own key, every part's checksum. IOS does not ask on
// this way in whether the console has a ticket for the title, or whether all of it came: that is
// looked into here before anything is written.
#pragma once
#include "screen.h"

namespace mnw {

// kShown: it was installed all along, only erased from the menu, and the card's copy is not the same.
enum class CardInstall { kOk, kShown, kExists, kNoRoom, kNewer, kCantHere, kBad, kFailed };

// Whether a card's channel can be put on the console (or back on the menu). Writes nothing.
CardInstall may_install_channel(Shared& s, Nand& card, u64 id);
// Does so. kOk: what the card holds is now on the console and on the menu.
CardInstall install_channel_from_card(Shared& s, Nand& card, u64 id);

}  // namespace mnw
