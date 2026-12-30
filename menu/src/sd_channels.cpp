#include "sd_channels.h"

#include <algorithm>
#include <cstring>

namespace mnw {

namespace {
const char* const kRoot = "/private/wii/title";
constexpr u32 kHead = 0x640;                          // a channel's header: title, sizes, checksums, names
constexpr u32 kIconMost = 0x20000;                    // the largest icon the menu takes
constexpr u32 kLocSize = 0x3E0;                       // "sdal", a checksum, 240 codes and padding

// The two 16-byte values the menu encrypts its card files with besides the key: where the encryption
// starts from, and what stands in a checksum's place while it is worked out. Both are in the console's
// own menu program, and are taken from there.
struct Values { u8 start[16], blank[16]; };

std::string content_file(const std::string& code) { return std::string(kRoot) + "/" + code + "/content.bin"; }

u32 code_of(const std::string& code) { return (u32)(u8)code[0] << 24 | (u32)(u8)code[1] << 16 | (u32)(u8)code[2] << 8 | (u8)code[3]; }

// Finds them by what they do: decrypted from nothing, the first 8 bytes of a channel's file are its
// title's number mixed with the starting value.
bool find_values(Nand& console, Nand& card, const CardDecrypt& decrypt, const std::string& code, Values& out) {
    static const u8 kNothing[16] = {};
    Bytes first;
    if (!card.read(content_file(code), first, 0, 16) || first.size() != 16 || !decrypt(kNothing, first)) return false;
    const u32 low = code_of(code);
    const std::string dir = "/title/00000001/00000002/content";
    std::vector<std::string> names = console.list(dir);
    // Where Priiloader has been put in, the menu's program is in a file whose name starts with 1.
    std::stable_sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return (a[0] == '1') > (b[0] == '1'); });
    for (const std::string& name : names) {
        Bytes dol;
        if (!console.read(dir + "/" + name, dol, 0, 4) || dol.size() != 4 || View(dol).r32(0) != 0x100) continue;   // a program
        if (!console.read(dir + "/" + name, dol) || dol.size() < 32) continue;
        for (size_t at = 0; at + 32 <= dol.size(); at += 4) {
            const u8* s = &dol[at];
            u32 mixed[2];
            for (int k = 0; k < 2; k++) {
                u32 v = 0;
                for (int i = 0; i < 4; i++) v = v << 8 | (u8)(first[k * 4 + i] ^ s[k * 4 + i]);
                mixed[k] = v;
            }
            if (mixed[1] != low || mixed[0] < 0x00010001 || mixed[0] > 0x00010008) continue;
            std::memcpy(out.start, s, 16);
            std::memcpy(out.blank, s + 16, 16);
            return true;
        }
    }
    return false;
}

// Whether a checksum kept at `at` is that of the whole block with the blank value in its place.
bool sums_right(Bytes block, size_t at, const Values& v) {
    u8 kept[16], sum[16];
    std::memcpy(kept, &block[at], 16);
    std::memcpy(&block[at], v.blank, 16);
    md5(block.data(), block.size(), sum);
    return !std::memcmp(kept, sum, 16);
}

bool header(Nand& card, const CardDecrypt& decrypt, const std::string& code, const Values& v, Bytes& head) {
    if (!card.read(content_file(code), head, 0, kHead) || head.size() != kHead || !decrypt(v.start, head)) return false;
    return sums_right(head, 0x0C, v) && View(head).r32(4) == code_of(code);
}

Values values;                                        // found once: they are the console's
bool found = false;

bool ready(Nand& console, Nand& card, const CardDecrypt& decrypt, const std::string& code) {
    if (!found) found = find_values(console, card, decrypt, code, values);
    return found;
}
}  // namespace

std::vector<std::shared_ptr<Channel>> SdChannels::read(Nand& card, Nand& console, const CardDecrypt& decrypt, int language) {
    std::vector<std::shared_ptr<Channel>> places(kSdPlaces), there;
    try {
        for (const std::string& code : card.list(kRoot)) {
            if (code.size() != 4 || !ready(console, card, decrypt, code)) continue;
            Bytes head;
            if (!header(card, decrypt, code, values, head)) continue;
            std::shared_ptr<Channel> c = std::make_shared<Channel>();
            c->id = View(head).r64(0);
            c->code = code;
            if (!banner_names(View(head), 0x80, language, *c)) continue;
            there.push_back(std::move(c));
        }
        // Each where the menu last had it, then the others in the first free places.
        Bytes loc;
        for (const char* name : {"/private/wii/loc.dat", "/private/wii/loc.bak"}) {
            if (!found || !card.read(name, loc, 0, kLocSize) || loc.size() != kLocSize || !decrypt(values.start, loc) ||
                std::memcmp(loc.data(), "sdal", 4) || !sums_right(loc, 4, values))
                continue;
            for (int i = 0; i < kSdPlaces; i++) {
                const u32 wanted = View(loc).r32(0x14 + 4 * (size_t)i);
                for (std::shared_ptr<Channel>& c : there)
                    if (c && code_of(c->code) == wanted) { places[i] = std::move(c); break; }
            }
            break;
        }
    } catch (const Error&) {}
    size_t free = 0;
    for (std::shared_ptr<Channel>& c : there) {
        if (!c) continue;
        while (free < places.size() && places[free]) free++;
        if (free == places.size()) break;
        places[free] = std::move(c);
    }
    return places;
}

bool SdChannels::icon(Nand& card, Nand& console, const CardDecrypt& decrypt, Channel& c) {
    try {
        Bytes head;
        if (!ready(console, card, decrypt, c.code) || !header(card, decrypt, c.code, values, head)) return false;
        const u32 size = View(head).r32(8), rounded = (size + 63) & ~63u;
        if (!size || size > kIconMost) return false;
        Bytes data;
        if (!card.read(content_file(c.code), data, kHead, rounded) || data.size() != rounded || !decrypt(values.start, data)) return false;
        u8 sum[16];
        md5(data.data(), data.size(), sum);
        if (std::memcmp(sum, &head[0x1C], 16)) return false;
        data.resize(size);
        c.data = std::make_shared<const Bytes>(std::move(data));
        c.icon = {0, size};
        return true;
    } catch (const Error&) { return false; }
}

}  // namespace mnw
