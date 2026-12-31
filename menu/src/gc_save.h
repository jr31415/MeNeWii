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

// A Memory Card's image in a file, as Nintendont keeps the saves it stands in for (/saves/*.raw): the
// card's own layout. Only read.
class CardImage : public GcCards {
public:
    CardImage(Volume& v, const std::string& path) : v_(v), path_(path) {}
    State open(int slot) override;
    void close() override { directory_.clear(); table_.clear(); }
    bool files(std::vector<Entry>& out, u32& free_blocks) override;
    bool read(const Entry& file, u32 off, u32 len, Bytes& out) override;
    bool create(const Entry&, const Bytes&) override { return false; }
    bool remove(const Entry&) override { return false; }

private:
    Volume& v_;
    std::string path_;
    Bytes directory_, table_;                         // the newer of each's two copies
    u32 blocks_ = 0;                                  // of the whole card
};

// The banner and icons of the save a game (its six characters) has on the card in a slot. False: none.
bool find_gc_save(GcCards& cards, int slot, const u8 game[6], Save& out);

}  // namespace mnw
