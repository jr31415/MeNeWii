// What a Wii Remote does besides being read: its motor, its speaker, and connecting it afresh.
#pragma once
#include <memory>

#include "util.h"

namespace mnw {

void wii_motor(int pad, bool on);
// A sound of 16-bit samples at 6000 Hz in a remote's speaker; volume 0 to 127, as SYSCONF has it.
void wii_speak(int pad, std::shared_ptr<const Bytes> pcm, int volume);
void wii_speakers_off();
// Lets every remote go and looks for remotes holding 1 and 2, or stops looking.
void wii_search_remotes(bool on);
void wii_step_remotes();                              // once for each step of the menu
void wii_remotes_quiet();                             // motors and speakers off, before the menu is left

}  // namespace mnw
