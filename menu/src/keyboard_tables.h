// The keyboard's letters and signs for each language, as the menu program has them.
#pragma once

namespace mnw {

enum KeyLayout { kKeysUS, kKeysUK, kKeysFrench, kKeysGerman, kKeysItalian, kKeysSpanish, kKeysDutch };

// The typewriter's keys 0 to 49: as they are, with Caps, with Shift, with both. A space: no such key.
const char32_t* const kKeys[][4] = {
    {   // US
        U"1234567890-qwertyuiopasdfghjkl:zxcvbnm,.=   []'`/@",
        U"1234567890-QWERTYUIOPASDFGHJKL:ZXCVBNM,.=   []'`/@",
        U"!\\#$%^&*()_QWERTYUIOPASDFGHJKL;ZXCVBNM<>+   {}\"?~|",
        U"!\\#$%^&*()_qwertyuiopasdfghjkl;zxcvbnm<>+   {}\"?~|",
    },
    {   // UK
        U"1234567890-qwertyuiopasdfghjkl;zxcvbnm,.= \u00A5\u20AC[]\\/'#",
        U"1234567890-QWERTYUIOPASDFGHJKL;ZXCVBNM,.= \u00A5\u20AC[]\\/'#",
        U"!\"\u00A3$%^&*()_QWERTYUIOPASDFGHJKL:ZXCVBNM<>+ \u00A6`{}|?@~",
        U"!\"\u00A3$%^&*()_qwertyuiopasdfghjkl:zxcvbnm<>+ \u00A6`{}|?@~",
    },
    {   // French
        U"&\u00E9\"'(-\u00E8_\u00E7\u00E0)azertyuiopqsdfghjklmwxcvbn,.;:\u0153^\u00A8[]\u00F9@!?",
        U"1234567890\u00B0AZERTYUIOPQSDFGHJKLMWXCVBN+-*/\u0152\u00C7\\[]=%<>",
        U"\u00C0\u00C2\u00C8\u00C9\u00CA\u00CB\u00CE\u00CF\u00D4\u00D9\u00DBAZERTYUIOPQSDFGHJKLMWXCVBN~#|\u00B5\u0152\u00C7\\{}\u00A7\u20AC\u00A3$",
        U"\u00E0\u00E5\u00E8\u00E9\u00EA\u00EB\u00EE\u00EF\u00F4\u00F9\u00FBazertyuiopqsdfghjklmwxcvbn~#|\u00B5\u0153^\u00A8{}\u00A7\u20AC\u00A3$",
    },
    {   // German
        U"1234567890\u00DFqwertzuiopasdfghjkl\u00FCyxcvbnm\u00F6\u00E4+[]\\#@\u00B4,.-",
        U"1234567890\u00DFQWERTZUIOPASDFGHJKL\u00DCYXCVBNM\u00D6\u00C4*{}~'\u20AC`;:_",
        U"!\"\u00A7$%&/()=?QWERTZUIOPASDFGHJKL\u00DCYXCVBNM\u00D6\u00C4*<>~'\u20AC`;:_",
        U"!\"\u00A7$%&/()=?qwertzuiopasdfghjkl\u00FCyxcvbnm\u00F6\u00E4+<>~#@\u00B4,.-",
    },
    {   // Italian
        U"1234567890'qwertyuiopasdfghjkl+zxcvbnm,.-\u00E0\u00E8\u00E9\u00EC@#\u20AC\u00F2\u00F9",
        U"1234567890'QWERTYUIOPASDFGHJKL+ZXCVBNM,.-\u00C0\u00C8\u00C9\u00CC@#\u20AC\u00D2\u00D9",
        U"!\"\u00A3$%&/()=?QWERTYUIOPASDFGHJKL*ZXCVBNM;:_^<>\u00B0[]~\\|",
        U"!\"\u00A3$%&/()=?qwertyuiopasdfghjkl*zxcvbnm;:_^<>\u00B0[]~\\|",
    },
    {   // Spanish
        U"1234567890\u00A1qwertyuiopasdfghjkl\u00F1zxcvbnm,.- \u00B7\u00E7()@\u00B4`+",
        U"1234567890\u00A1QWERTYUIOPASDFGHJKL\u00D1ZXCVBNM\u00BA\u00AA_ \u00AB\u00BB<>\u20AC#\\'",
        U"!\"$%&/{}=?\u00BFQWERTYUIOPASDFGHJKL\u00D1ZXCVBNM;:_ |\u00C7[]~\u00A8^*",
        U"!\"$%&/{}=?\u00BFqwertyuiopasdfghjkl\u00F1zxcvbnm;:_ |\u00C7[]~\u00A8^*",
    },
    {   // Dutch
        U"1234567890-qwertyuiopasdfghjkl:zxcvbnm,./  `[]\\'=\u20AC",
        U"1234567890-QWERTYUIOPASDFGHJKL:ZXCVBNM,./  `[]\\'=\u20AC",
        U"!@#$%^&*()_QWERTYUIOPASDFGHJKL;ZXCVBNM<>?  ~{}|\"+\u20AC",
        U"!@#$%^&*()_qwertyuiopasdfghjkl;zxcvbnm<>?  ~{}|\"+\u20AC",
    },
};

// The signs' first page: for English and German, French and Italian, Spanish, Dutch ...
const char32_t* const kSignFirst[4] = {
    U".,\u2018:;\u201E\u201C\u201D'\"?!()_\u00BF\u00A1\u00AB\u00BB&",   // English, German
    U".,':;\u2018\u2019\u201C\u201D\"?!()_\u00BF\u00A1\u00AB\u00BB&",   // French, Italian
    U".,:;'\u00A1!\u00BF?\"\u00AB\u00BB\u201C\u201D_\u2018\u2019()&",   // Spanish
    U".,\u2018:;&\u201C\u201D'\"?!()_\u00BF\u00A1\u00AB\u00BB\u201E",   // Dutch
};

// ... and pages 2 to 10, the same for all.
const char32_t* const kSignRest[9] = {
    U"[]{}\u00B7<>+-\u00D7\u00F7=\u00B1\u221E%\\/|\u00A7@",
    U"^~\u2122\u00A9\u00AE\u00BA\u00AA\u266D\u266A*\u2190\u2192\u2191\u2193#$\u00A2\u20AC\u00A3\u00A5",
    U"\u00E0\u00E1\u00E2\u00E4\u00E5\u00E6\u00E3\u00E7\u00E8\u00E9\u00EA\u00EB\u00EC\u00ED\u00EE\u00EF\u00F1\u00F2\u00F3\u00F4",
    U"\u00F6\u0153\u00F8\u00F5\u00DF\u00F9\u00FA\u00FB\u00FC\u00FD\u00FF\u00C0\u00C1\u00C2\u00C4\u00C5\u00C6\u00C3\u00C7\u00C8",
    U"\u00C9\u00CA\u00CB\u00CC\u00CD\u00CE\u00CF\u00D1\u00D2\u00D3\u00D4\u00D6\u0152\u00D8\u00D5\u00D9\u00DA\u00DB\u00DC\u00DD",
    U"\u0178\u03B1\u03B2\u03B3\u03B4\u03B5\u03B6\u03B7\u03B8\u03B9\u03BA\u03BB\u03BC\u03BD\u03BE\u03BF\u03C0\u03C1\u03C3\u03C4",
    U"\u03C5\u03C6\u03C7\u03C8\u03C9\u0391\u0392\u0393\u0394\u0395\u0396\u0397\u0398\u0399\u039A\u039B\u039C\u039D\u039E\u039F",
    U"\u03A0\u03A1\u03A3\u03A4\u03A5\u03A6\u03A7\u03A8\u03A9\u037E\u0384\u0385\u0386\u0387\u0388\u0389\u038A\u038C\u038E\u038F",
    U"\u0390\u03AA\u03AB\u03AC\u03AD\u03AE\u03AF\u03B0\u03C2\u03CA\u03CB\u03CC\u03CD\u03CE\u25CE\u2606\u25CB\u25C7\u25A1\u25B3",
};


// The keypad's keys 0 to 8 by layout, as the Wii Menu's program has them: what each says, and what
// its presses go through, in capitals and in small letters.
struct PadKey { const char* says; const char32_t* letters; };
const PadKey kPadKeys[][2][9] = {
    {   // US
        {{".,?@", U".,?!-':@/$#&1"}, {"ABC", U"ABC2"}, {"DEF", U"DEF3"}, {"GHI", U"GHI4"}, {"JKL", U"JKL5"}, {"MNO", U"MNO6"}, {"PQRS", U"PQRS7"}, {"TUV", U"TUV8"}, {"WXYZ", U"WXYZ9"}},
        {{".,?@", U".,?!-':@/$#&1"}, {"abc", U"abc2"}, {"def", U"def3"}, {"ghi", U"ghi4"}, {"jkl", U"jkl5"}, {"mno", U"mno6"}, {"pqrs", U"pqrs7"}, {"tuv", U"tuv8"}, {"wxyz", U"wxyz9"}},
    },
    {   // UK
        {{".,?@", U".,?!-':@/£1"}, {"ABC", U"ABC2"}, {"DEF", U"DEF3"}, {"GHI", U"GHI4"}, {"JKL", U"JKL5"}, {"MNO", U"MNO6"}, {"PQRS", U"PQRS7"}, {"TUV", U"TUV8"}, {"WXYZ", U"WXYZ9"}},
        {{".,?@", U".,?!-':@/£1"}, {"abc", U"abc2"}, {"def", U"def3"}, {"ghi", U"ghi4"}, {"jkl", U"jkl5"}, {"mno", U"mno6"}, {"pqrs", U"pqrs7"}, {"tuv", U"tuv8"}, {"wxyz", U"wxyz9"}},
    },
    {   // French
        {{".!@", U".,'!?@-_:/\"1"}, {"ABC", U"ABCÀÂÄÁÇ2"}, {"DEF", U"DEFÉÈÊË3"}, {"GHI", U"GHIÎÏÍÌ4"}, {"JKL", U"JKL5"}, {"MNO", U"MNOÑÔŒÖÓÒ6"}, {"PQRS", U"PQRS7"}, {"TUV", U"TUVÙÛÜÚ8"}, {"WXYZ", U"WXYZ9"}},
        {{".!@", U".,'!?@-_:/\"1"}, {"abc", U"abcàâäáç2"}, {"def", U"deféèêë3"}, {"ghi", U"ghiîïíì4"}, {"jkl", U"jkl5"}, {"mno", U"mnoñôœöóò6"}, {"pqrs", U"pqrsß7"}, {"tuv", U"tuvùûüú8"}, {"wxyz", U"wxyz9"}},
    },
    {   // German
        {{"'@_", U".,!?:;-()'@_/&1"}, {"ABC", U"ABCÄ2"}, {"DEF", U"DEF3"}, {"GHI", U"GHI4"}, {"JKL", U"JKL5"}, {"MNO", U"MNOÖ6"}, {"PQRS", U"PQRS7"}, {"TUV", U"TUVÜ8"}, {"WXYZ", U"WXYZ9"}},
        {{"'@_", U".,!?:;-()'@_/&1"}, {"abc", U"abcä2"}, {"def", U"def3"}, {"ghi", U"ghi4"}, {"jkl", U"jkl5"}, {"mno", U"mnoö6"}, {"pqrs", U"pqrsß7"}, {"tuv", U"tuvü8"}, {"wxyz", U"wxyz9"}},
    },
    {   // Italian
        {{".,?@", U".,?!:;'\"-()@/_1"}, {"ABC", U"ABCÀÁÄÂÇ2"}, {"DEF", U"DEFÈÉËÊ3"}, {"GHI", U"GHIÌÍÏÎ4"}, {"JKL", U"JKL5"}, {"MNO", U"MNOÒÓÖÔÑŒ6"}, {"PQRS", U"PQRS7"}, {"TUV", U"TUVÙÚÜÛ8"}, {"WXYZ", U"WXYZ9"}},
        {{".,?@", U".,?!:;'\"-()@/_1"}, {"abc", U"abcàáäâç2"}, {"def", U"defèéëê3"}, {"ghi", U"ghiìíïî4"}, {"jkl", U"jkl5"}, {"mno", U"mnoòóöôñœ6"}, {"pqrs", U"pqrsß7"}, {"tuv", U"tuvùúüû8"}, {"wxyz", U"wxyz9"}},
    },
    {   // Spanish
        {{".,?@", U".,:;'\"¡!¿?@/-_1"}, {"ABC", U"ABCÇÁÀÄÂ2"}, {"DEF", U"DEFÉÈËÊ3"}, {"GHI", U"GHIÍÌÏÎ4"}, {"JKL", U"JKL5"}, {"MNÑO", U"MNÑOÓÒÖÔŒ6"}, {"PQRS", U"PQRS7"}, {"TUV", U"TUVÚÙÜÛ8"}, {"WXYZ", U"WXYZ9"}},
        {{".,?@", U".,:;'\"¡!¿?@/-_1"}, {"abc", U"abcçáàäâ2"}, {"def", U"deféèëê3"}, {"ghi", U"ghiíìïî4"}, {"jkl", U"jkl5"}, {"mnño", U"mnñoóòöôœ6"}, {"pqrs", U"pqrsß7"}, {"tuv", U"tuvúùüû8"}, {"wxyz", U"wxyz9"}},
    },
    {   // Dutch
        {{".,:", U".,-?!'@:;/()1"}, {"ABC", U"ABCÄÁÀÂÇ2"}, {"DEF", U"DEFËÉÈÊ3"}, {"GHI", U"GHIÏÍÌÎ4"}, {"JKL", U"JKL5"}, {"MNO", U"MNOÖÓÒÔ6"}, {"PQRS", U"PQRS7"}, {"TUV", U"TUVÜÚÙÛ8"}, {"WXYZ", U"WXYZ9"}},
        {{".,:", U".,-?!'@:;/()1"}, {"abc", U"abcäáàâç2"}, {"def", U"defëéèê3"}, {"ghi", U"ghiïíìî4"}, {"jkl", U"jkl5"}, {"mno", U"mnoöóòô6"}, {"pqrs", U"pqrs7"}, {"tuv", U"tuvüúùû8"}, {"wxyz", U"wxyz9"}},
    },
};

}  // namespace mnw
