// A Mii's face, as the console's face library draws it into a small picture: the head's parts from the
// menu's own RFL_Res.dat, the features painted onto one texture, lit from the front right. Worked out
// from the library as koopthekoopa/wii-ipl has decompiled it (libs/RVLFaceLib); none of its code is
// used here. It is drawn in software, the same on the console and on the desktop.
#pragma once
#include "screen.h"

namespace mnw {

// Could these be a Mii's 74 bytes? By the ranges its parts have; the menu shows none that could not.
bool mii_ok(View mii);

// The one that goes by these eight bytes of identity among the places of the console's database
// (`places`: a hundred of 74 bytes, from its fifth byte on). Empty if there is none.
Bytes mii_by_id(View places, View id);

class MiiFaces {
public:
    static constexpr int kSize = 76;                  // the size the menu draws them at
    explicit MiiFaces(Shared& s) : s_(s) {}
    // The picture of a Mii's 74 bytes. Null until it has been made, one a frame as the console makes
    // them, and for what is no Mii or a console without the parts.
    Tex icon(const Bytes& mii);
    void step();                                      // makes the next one asked for
private:
    Tex make(const Bytes& mii);
    Shared& s_;
    Bytes parts_;
    bool tried_ = false;
    std::map<Bytes, Tex> made_;                       // and those still to be made: null, and in wanted_
    std::vector<Bytes> wanted_;
};

}  // namespace mnw
