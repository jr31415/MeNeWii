// Parental Controls as the console keeps them: the setting IPL.PC (on or off, the highest rating, the
// PIN, the secret question and its answer), what else is restricted in NET.CTPC and WWW.RST, and a
// byte of the network settings for the messages. Each was read off what the real menu writes.
#pragma once
#include "sysconf.h"

namespace mnw {

struct Parental {
    bool on = false;
    u8 board = 0;                                     // whose ratings: 0 CERO, 1 ESRB, 4 PEGI, ...
    u8 rating = 20;                                   // the highest allowed, an age; 20: any
    u8 question = 0;                                  // which of the pages' six
    // What the pages of "Other Settings" restrict, bit 0 the first: Wii Points, messages and online
    // features, the Internet Channel, the News Channel.
    u8 restrict = 0;
    std::string pin, answer;                          // UTF-8

    static constexpr int kPinDigits = 4, kAnswerLeast = 6, kAnswerMost = 32;
    static int letters(const std::string& s);         // as the console counts them
    void load(const Sysconf& c);
    bool same_choices(const Parental& other) const;      // all that a person chooses
    bool complete() const;                            // may be kept: off, or with a PIN and an answer
    // Whether the PIN is asked for before this title is started. ratings: its sixteen, one for each
    // board, as its TMD or the disc has them (0x80 where it has none). title: 0 for a disc.
    bool blocks(const u8* ratings, u64 title) const;
    // The settings that differ from what the console has, with their new bytes.
    std::map<std::string, Bytes> changes(const Sysconf& c) const;
    // The network settings file with the messages' permission as it should be. False: nothing to change.
    bool network(Bytes& file) const;
};

// For whoever has forgotten both the PIN and the secret answer: the number the console shows (its
// network address, modulo 100,000,000), and the key that answers it on one day. Read from the menu's
// program.
std::string confirmation_number(const u8 mac[6]);
std::string master_key(const std::string& number, int month, int day);

constexpr const char* kNetworkFile = "/shared2/sys/net/02/config.dat";

}  // namespace mnw
