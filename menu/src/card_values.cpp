#include "card_values.h"

#include "titles.h"

namespace mnw {

const CardValues* card_values(Nand& console) {
    // They are known by their fingerprint, not by what they are: the sum of their eight words, to
    // pass over almost every place at once, and then their SHA-1.
    constexpr u32 kSum = 0x1e6d488d;
    static const u8 kPrint[20] = {0x23, 0x6d, 0x04, 0x3e, 0x30, 0xc9, 0x23, 0x37, 0xed, 0xe6,
                                  0xe4, 0xb6, 0xac, 0x4b, 0x01, 0x1d, 0x51, 0xf8, 0x42, 0xa8};
    static CardValues values;
    static bool looked = false, found = false;
    if (!looked) {
        looked = true;
        found = search_menu_programs(console, [&](const Bytes& dol) {
            for (size_t at = 0; at + 32 <= dol.size(); at += 4) {
                u32 sum = 0;
                for (int k = 0; k < 8; k++) sum += View(&dol[at], 32).r32(4 * k);
                if (sum != kSum) continue;
                u8 print[20];
                sha1(&dol[at], 32, print);
                if (std::memcmp(print, kPrint, 20)) continue;
                std::memcpy(values.start, &dol[at], 16);
                std::memcpy(values.blank, &dol[at + 16], 16);
                return true;
            }
            return false;
        });
    }
    return found ? &values : nullptr;
}

}  // namespace mnw
