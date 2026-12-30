// The Wii Menu's dictionary, run where it lies: the part of the menu's own program that holds it is
// read from the console into the place it was made for, and called there.
#pragma once
#include <memory>

#include "platform.h"
#include "words.h"

namespace mnw {

// Keeps the menu's memory free of ours. To be called before anything is allocated.
void reserve_words_memory();
std::unique_ptr<Words> make_wii_words(Nand& n);

}  // namespace mnw
