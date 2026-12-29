// The Wii's address book: the friend list it keeps for WiiConnect24, /shared2/wc24/nwc24fl.bin.
// Read and changed as the console's own library does it, after the decompilation of it in
// koopthekoopa/wii-ipl (libs/RevoEX, NWC24FriendList.c).
#pragma once
#include "screen.h"

namespace mnw {

struct Friend {
    bool there = false;                               // is the place taken?
    bool confirmed = false;                           // or still waiting to be added by the other side
    bool wii = false;                                 // a Wii, or an e-mail address
    std::string name, address;                        // UTF-8; a Wii's number in four fours
};

// Sixteen figures in four fours, as a Wii number is written.
std::string wii_number(std::uint64_t n);

class FriendList {
public:
    static constexpr int kPlaces = 100;
    bool load(Nand& nand);                            // false if the console has no list; all places are then empty
    const Friend& at(int place) const { return friends_[place]; }
    bool rename(int place, const std::string& name, Shared& s);     // false: not written
    bool erase(int place, Shared& s);
    // This console's own number; all noughts if it was never given one.
    static std::string own(Nand& nand);

private:
    Bytes data_;                                      // the file, as it is on the console
    Friend friends_[kPlaces];
    void parse(int place);
};

}  // namespace mnw
