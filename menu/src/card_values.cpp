#include "card_values.h"

#include "titles.h"

namespace mnw {

namespace {
// Adds the certificate called `name`, signed by `issuer`, if the program holds it. Its kind of
// signature (`type`) says where the two names are and how long it is.
void take_certificate(const Bytes& program, u32 type, const char* issuer, const char* name, Bytes& out) {
    const bool root = type == 0x00010000;       // RSA-4096, for a CA; else RSA-2048, for an MS
    const size_t issuer_at = root ? 0x240 : 0x140, name_at = issuer_at + 0x44, size = root ? 0x400 : 0x240;
    for (size_t at = 0; at + size <= program.size(); at += 4) {
        if (View(&program[at], 4).r32(0) != type || std::memcmp(&program[at + issuer_at], issuer, std::strlen(issuer) + 1) ||
            std::memcmp(&program[at + name_at], name, std::strlen(name) + 1))
            continue;
        out.insert(out.end(), program.begin() + at, program.begin() + at + size);
        return;
    }
}
}  // namespace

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
                take_certificate(dol, 0x00010000, "Root", "CA00000001", values.issuers);
                take_certificate(dol, 0x00010001, "Root-CA00000001", "MS00000002", values.issuers);
                take_certificate(dol, 0x00010000, "Root", "CA00000002", values.issuers);
                take_certificate(dol, 0x00010001, "Root-CA00000002", "MS00000003", values.issuers);
                return true;
            }
            return false;
        });
    }
    return found ? &values : nullptr;
}

}  // namespace mnw
