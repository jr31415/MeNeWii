// GameCube save data on a Memory Card, as Data Management lists, copies, moves and erases it. A
// save is the card's 64-byte directory entry (as a .gci file begins) and its blocks of 8 KB.
#pragma once
#include "saves.h"

namespace mnw {

// The saves of the card that is open, as the screen shows them: banner (96x32) and icons (32x32)
// as RGB5A3 tiles, "blocks" the card's own blocks, "id" the place in entries. False: unreadable.
// console: whose menu program has the table that Japanese games' names are read with.
bool list_gc_saves(GcCards& cards, Nand& console, std::vector<Save>& saves, std::vector<GcCards::Entry>& entries, u32& free_blocks);

// What became of copying a file to the other slot, or what stands in the way of it.
enum class GcCopy { kOk, kNoCard, kUnusable, kProtected, kExists, kNoRoom, kFailed };
GcCopy may_copy_gc_save(GcCards& cards, int from, const GcCards::Entry& file, bool moving);
// Copies the file to the other slot; a move then erases the original, only once the copy has been
// read back and found to be the same.
// As the Wii Menu does it, a copy is dated now (seconds since 2000, by the console's clock) and
// counted as copied once more, while a moved file arrives just as it was.
GcCopy copy_gc_save(GcCards& cards, int from, const GcCards::Entry& file, bool moving, u32 now);
bool erase_gc_save(GcCards& cards, int slot, const GcCards::Entry& file);

}  // namespace mnw
