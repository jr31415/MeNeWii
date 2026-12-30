// Riivolution's mods for a disc, listed and chosen as Riivolution does it: the XML files on the card,
// those meant for this disc, their options put together, and the choices kept where Riivolution reads
// them. How it does all this was learned from the source of its launcher, by AerialX and others
// (github.com/AerialX/rawksd). The mods are applied by RiftWii (github.com/KakarottoCake/Riftwii),
// started with a file of the choices and told which disc: it shows no menu of its own then. What the
// file holds was learned from its source. None of either's code is used here.
#pragma once
#include "platform.h"

namespace mnw {
namespace riiv {

// An option as one file has it. Options of one id in several files are one to choose from, but RiftWii
// is told what each file's own is set to.
struct Part {
    std::string file, section, option;                // the file's name, and the names in it
    size_t choices = 0;                               // how many of the option's are this file's
};
struct Option {
    std::string id, name;
    std::vector<std::string> choices;                 // by name
    std::vector<Part> parts;                          // in the choices' order
    int chosen = 0;                                   // 0: disabled; else the choice, counted from 1
};
struct Section {
    std::string id, name;
    std::vector<Option> options;
};
struct Mods {
    std::vector<Section> sections;
    int unread = 0;                                   // XML files that could not be made sense of
};

// The disc a file says it is for.
struct Disc {
    std::string id;                                   // "RMGE01"
    int number = 0, version = 0;
};

// What is on the card for this disc, with the choices kept from last time.
Mods read(Volume& card, const Disc& disc);
constexpr const char* kRiftChoices = "menewii.txt";  // in riftwii/choices on the card
// Keeps the choices, for Riivolution and for RiftWii. False: the card could not be written.
bool save(CardStore& card, const Disc& disc, const Mods& mods);

}  // namespace riiv
}  // namespace mnw
