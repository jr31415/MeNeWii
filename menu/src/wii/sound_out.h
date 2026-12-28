// Sends the sound to the console's audio output.
#pragma once
#include "sound.h"

namespace mnw {

// While one exists the output runs. There may be only one.
struct SoundOut {
    SoundOut();                                       // silence until there is something to play
    ~SoundOut();
    void play(Sounds* s);                             // from now on this is what one hears; must outlive this
};

}  // namespace mnw
