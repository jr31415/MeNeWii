// What WiiConnect24 has received, and putting it on the Message Board. The console collects messages
// into an inbox of its own (/shared2/wc24/mbox); the Wii Menu moves them to the board. Which it takes,
// what goes into the record and how a message leaves the inbox are as the decompilation of the menu and
// its libraries in koopthekoopa/wii-ipl has them (iplNwc24Manager, iplCdbManager, NWC24), checked
// against the menu itself.
#pragma once
#include "board_store.h"
#include "friends.h"
#include "screen.h"

namespace mnw {

// Moves the waiting messages to the board; returns how many. What it cannot file as the Wii Menu would
// (a notice of a system update, a Mii, a JPEG picture, a script it cannot convert) it leaves in the inbox,
// where the Wii Menu finds it.
int receive_mail(Shared& s, BoardStore& board);
// Queues the message that asks a new e-mail friend to register this console; false: nothing queued.
bool send_registration(Shared& s, const std::string& to);
// Queues a letter to a friend who has answered: the Wii's own kind, or e-mail. False: nothing queued.
bool send_letter(Shared& s, const Friend& to, const std::string& text, const Bytes& face = Bytes(), const Bytes& picture = Bytes());

}  // namespace mnw
