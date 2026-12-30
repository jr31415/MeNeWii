// What is on the Message Board: the records in the console's cdb.vff. The layout of a record is as
// hbc-reborn's docs/mboard (Monsterray), riiwind (DeekyJay) and mailboxbomb (giantpune) describe it,
// checked against what the Wii Menu shows for records written that way.
#pragma once
#include <functional>

#include "vff.h"

namespace mnw {

struct Letter {
    enum Kind { kMemo = 0, kLetter = 1, kCard = 2 };  // a note on white paper, a yellow and a white envelope
    std::string path;                                 // of its record in cdb.vff
    u32 sent = 0;                                     // seconds since 2000
    float x = 0, y = 0;                               // where it lies on the board; centre 0, y up
    u32 kind = kMemo;
    std::string sender, title, body;                  // UTF-8
    u32 from = 0;                                     // 0 this console or nobody, 1 a Wii, 2 an e-mail address
    u64 number = 0;                                   // ... the Wii's
    bool no_reply = false;
    Bytes face;                                       // a Mii that came with it, 74 bytes, or none
    Bytes photo;                                      // a picture that came with it (ODH), or none
};

// A message from someone else, as it goes on the board.
struct Delivery {
    std::string from = "HAEA_#1";                     // whose folder: the menu's own, or the sending program's
    u32 flags = Letter::kLetter;                      // kind, and 0x01000000: it can be refused from then on
    Bytes sender;                                     // a Wii's number, or an e-mail address; at most 255 bytes
    u32 sender_type = 0;                              // 0 this console, 1 a Wii, 2 an e-mail address
    bool no_reply = false;
    std::u16string title, body;
    Bytes face;                                       // a Mii's data, 74 bytes, or none
    Bytes attached[2];
    u32 attached_as[2] = {0, 0};                      // 1 picture, 2 data for the board, 4 other data
    std::string kind = "txt";                         // the record's folder: txt, odh (a picture) or dat
    int year = 0, month = 0, day = 0;                 // the day it asks to be filed under; year 0: today
};

u32 seconds_since_2000(const Clock& c);
Clock date_at(u32 seconds);                        // the other way round (no weekday)
std::u16string to_utf16(const std::string& utf8);

class BoardStore {
public:
    bool open(Nand& nand);                            // false if the console has no board yet
    // A day's messages, the oldest first: that is the order they lie on top of each other.
    std::vector<Letter> day(int year, int month, int mday);
    // The days of a month with a message or memo on them, which the calendar marks: the play history
    // alone does not count.
    std::vector<int> marked(int year, int month);
    bool any(int year, int month, int mday);          // is there a message on that day?
    bool is_open() const { return open_; }
    bool remove(const Letter& letter, const Vff::Patch& patch) { return open_ && vff_.remove(letter.path, patch); }
    // Puts a memo on the board, as the Wii Menu files one: on the day given at the time it is now.
    // False if it could not be written, or if less than a tenth of the board is free.
    // where: the path of the new record.
    bool post(const std::string& body, int year, int month, int mday, float x, float y, const Clock& now, u32 seconds, const Vff::Patch& patch,
              std::string* where = nullptr, const Bytes& face = Bytes());   // face: a Mii on it
    // Files a message as the Wii Menu files one it takes from the inbox. False if it could not be written.
    bool deliver(const Delivery& d, float x, float y, const Clock& now, u32 seconds, const Vff::Patch& patch);
    // Adds what a play record says (the 128 bytes of play_rec.dat) to the history of the day it was
    // played, as the Wii Menu does on coming up: a new white envelope, or one more entry in the day's.
    // text: the menu's messages by number.
    bool log_play(const Bytes& record, const std::function<std::string(u32)>& text, u32 seconds, const Clock& now, const Vff::Patch& patch);
    // Adds a friend written to today to the same envelope, as the Wii Menu does on sending.
    bool log_sent(const std::u16string& name, const std::function<std::string(u32)>& text, u32 seconds, const Clock& now, const Vff::Patch& patch);
    bool full() const;                                // too little room left to add to the board
    // Writes down where the message lies now, as the Wii Menu does when it is put down somewhere else.
    // now: the console's date and time, and the same as seconds since 2000.
    bool move(const Letter& letter, const Clock& now, u32 seconds, const Vff::Patch& patch);

private:
    bool history(u32 filed, const std::function<void(Bytes&)>& add, const std::function<std::string(u32)>& text, u32 seconds, const Clock& now,
                 const Vff::Patch& patch);
    std::vector<std::string> records(int year, int month, int mday);          // paths of a day's messages
    bool read(const std::string& path, Letter& out);
    // A record's file: the file's header, then the message.
    Bytes file_of(const char* description, u32 id, u32 count, u32 stamp, const Bytes& message);
    // Puts it on the board with the next number, filed at the second given (since 2000) in a folder of
    // this kind.
    bool file(const char* description, const char* kind, u32 filed, const Bytes& message, u16 date, u16 time, const Vff::Patch& patch,
              std::string* where, const std::string& whose = "HAEA_#1");
    Vff vff_;
    Nand* nand_ = nullptr;
    bool open_ = false;
};

}  // namespace mnw
