// What was played, for the Message Board: as the Wii Menu starts something it writes play_rec.dat, the
// program keeps the time in it up to date, and the next menu to come up adds it to the day's history.
#pragma once
#include <string>

namespace mnw {

struct Shared;

// name, line2: as the channel or disc calls itself. code: four characters; maker: two.
void note_play(Shared& s, const std::string& name, const std::string& line2, const std::string& code, const std::string& maker);
// Whether something that was started has only this moment handed back: its record says it was running
// less than a minute ago. (Games write the time down every minute and as they leave.)
bool just_returned(Shared& s);
// Puts what play_rec.dat holds on the board, and removes it.
void file_play(Shared& s);

}  // namespace mnw
