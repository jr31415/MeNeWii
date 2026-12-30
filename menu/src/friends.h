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
    Bytes mii;                                        // the Mii given to them, by its identity's 8 bytes; empty: none
};

// Sixteen figures in four fours, as a Wii number is written.
std::string wii_number(std::uint64_t n);

// Do the figures of a Wii number add up? The check is the console's own, so a mistyped number is told.
bool wii_number_ok(std::uint64_t n);

class FriendList {
public:
    static constexpr int kPlaces = 100;
    bool load(Nand& nand);                            // false if the console has no list; all places are then empty
    const Friend& at(int place) const { return friends_[place]; }
    bool rename(int place, const std::string& name, Shared& s);     // false: not written
    bool erase(int place, Shared& s);
    bool set_mii(int place, const Bytes& id, Shared& s);

    // What an address may be refused for. kOwn is this console, or for e-mail one at the Wii's own domain.
    enum Refusal { kNone, kIncorrect, kOwn, kTaken };
    Refusal refuses_wii(std::uint64_t number, Nand& nand) const;
    Refusal refuses_mail(const std::string& address, Nand& nand) const;
    bool full() const;
    // Puts a friend in the first free place, still waiting for the other side; -1: not written.
    int add_wii(std::uint64_t number, const std::string& name, const Bytes& mii, Shared& s);
    int add_mail(const std::string& address, const std::string& name, const Bytes& mii, Shared& s);
    // This console's own number; all noughts if it was never given one.
    static std::string own(Nand& nand);

private:
    Bytes data_;                                      // the file, as it is on the console
    Friend friends_[kPlaces];
    void parse(int place);
    int add(u32 type, std::uint64_t id, const Bytes& address, const std::string& name, const Bytes& mii, Shared& s);
};

}  // namespace mnw
