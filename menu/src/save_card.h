// A save or a channel as the Wii Menu puts it on an SD card. A save, /private/wii/title/XXXX/data.bin: the banner and
// its checksum, encrypted with the card key; then each file of the save, encrypted likewise; then
// the console's signature over those, with the certificates to check it by.
#pragma once
#include "saves.h"
#include "screen.h"

namespace mnw {

std::string card_save_path(u64 id);
// The saves on the card, in the order of its folders, as Data Management shows them: one whose file
// is damaged is there too, marked broken.
std::vector<Save> list_card_saves(Shared& s, Nand& card);
// "Blocks Open" for the card. -1: unknown.
int card_free_blocks(Shared& s);
// The card holds a save of this title already (a file too short to be one does not count).
bool save_on_card(Nand& card, u64 id);

enum class CardCopy { kOk, kExists, kNoRoom, kFailed };
// Whether a title's save can go to this card, without writing anything.
CardCopy may_copy_save_to_card(Shared& s, Nand& card, u64 id);
// Copies it to the card that s.open_card() took up. A save marked not to be copied is refused; its
// "nocopy" folder stays on the console. Nothing is left on the card if it fails.
CardCopy copy_save_to_card(Shared& s, u64 id);

enum class CardRestore { kOk, kPartly, kExists, kNotPlayed, kNoRoom, kBad, kFailed };
// Whether there is nothing in the way of copying a card's save back to the console: kOk or kExists.
// What else may stop it shows while copying, as in the Wii Menu.
CardRestore may_restore_save(Shared& s, u64 id);
// Copies it back. kBad: the file is damaged or not signed by a console. kPartly: it held files that
// are not to be copied, which were left. A save that is there already is never written over.
CardRestore restore_save_from_card(Shared& s, Nand& card, u64 id);

// A channel is /private/wii/title/XXXX/content.bin: its names and icon, encrypted with the card key,
// then what a save file ends with, around the title's description and its contents as IOS exports
// them. Contents shared with other titles stay on the console.
CardCopy may_copy_channel_to_card(Shared& s, Nand& card, u64 id);
// Copies it to the card that s.open_card() took up. Nothing is left on the card if it fails.
CardCopy copy_channel_to_card(Shared& s, u64 id);

}  // namespace mnw
