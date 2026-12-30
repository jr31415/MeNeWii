// Riivolution's mods for a disc, listed and chosen as Riivolution does it: the XML files on the card,
// those meant for this disc, their options put together, and the choices kept where Riivolution reads
// them. Riivolution itself applies them. How it does all this was learned from the source of its
// launcher, by AerialX and others (github.com/AerialX/rawksd); none of that code is used here.
#pragma once
#include "platform.h"

namespace mnw {
namespace riiv {

struct Option {
    std::string id, name;
    std::vector<std::string> choices;                 // by name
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
// Keeps the choices. False: the card could not be written.
bool save(CardStore& card, const Disc& disc, const Mods& mods);

}  // namespace riiv
}  // namespace mnw
