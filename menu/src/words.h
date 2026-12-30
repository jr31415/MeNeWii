// The Wii Menu's own dictionary, which offers words for the letters typed (Zi Corporation's
// eZiText, built into the menu's program). Only the console can run it.
#pragma once
#include <string>
#include <vector>

namespace mnw {

// eZiText's numbers for the languages there are dictionaries of.
enum ZiLanguage { kZiGerman = 5, kZiDutch = 13, kZiItalian = 47, kZiEnglishUK = 58, kZiEnglishUS = 59, kZiFrench = 63, kZiFrenchUS = 64,
                  kZiSpanishUS = 65, kZiSpanish = 66 };

class Words {
public:
    virtual ~Words() = default;
    virtual bool possible() = 0;                      // cheap: is this a menu whose dictionary can be run?
    // Readies it, the first time; false: no words are to be had after all.
    virtual bool ready() = 0;
    // What the dictionary of `language` makes of the letters typed, the likeliest first.
    virtual std::vector<std::u32string> offer(int language, const std::u32string& typed) = 0;
};

}  // namespace mnw
