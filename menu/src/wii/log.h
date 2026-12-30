#pragma once
// The log that goes to the SD card: lines are gathered here from any thread and written out by
// whoever may use the card.
#include <string>

namespace mnw {

void wii_log_start();                                 // from now on report() is kept
std::string wii_log_take();                           // what has gathered since last asked

}  // namespace mnw
