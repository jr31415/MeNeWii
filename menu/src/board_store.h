// What is on the Message Board: the records in the console's cdb.vff. The layout of a record is as
// hbc-reborn's docs/mboard (Monsterray), riiwind (DeekyJay) and mailboxbomb (giantpune) describe it,
// checked against what the Wii Menu shows for records written that way.
#pragma once
#include "vff.h"

namespace mnw {

struct Letter {
    enum Kind { kMemo = 0, kLetter = 1, kCard = 2 };  // a note on white paper, a yellow and a white envelope
    std::string path;                                 // of its record in cdb.vff
    u32 sent = 0;                                     // seconds since 2000
    float x = 0, y = 0;                               // where it lies on the board; centre 0, y up
    u32 kind = kMemo;
    std::string sender, title, body;                  // UTF-8
};

class BoardStore {
public:
    bool open(Nand& nand);                            // false if the console has no board yet
    // A day's messages, the oldest first: that is the order they lie on top of each other.
    std::vector<Letter> day(int year, int month, int mday);
    bool any(int year, int month, int mday);          // is there a message on that day?
    bool is_open() const { return open_; }
    bool remove(const Letter& letter, const Vff::Patch& patch) { return open_ && vff_.remove(letter.path, patch); }

private:
    std::vector<std::string> records(int year, int month, int mday);          // paths of a day's messages
    bool read(const std::string& path, Letter& out);
    Vff vff_;
    bool open_ = false;
};

}  // namespace mnw
