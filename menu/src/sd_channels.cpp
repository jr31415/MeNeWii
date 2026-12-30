#include "sd_channels.h"

#include <cstring>

#include "card_values.h"

namespace mnw {

namespace {
const char* const kRoot = "/private/wii/title";
constexpr u32 kHead = 0x640;                          // a channel's header: title, sizes, checksums, names
constexpr u32 kIconMost = 0x20000;                    // the largest icon the menu takes
constexpr u32 kLocSize = 0x3E0;                       // "sdal", a checksum, 240 codes and padding

std::string content_file(const std::string& code) { return std::string(kRoot) + "/" + code + "/content.bin"; }

u32 code_of(const std::string& code) { return (u32)(u8)code[0] << 24 | (u32)(u8)code[1] << 16 | (u32)(u8)code[2] << 8 | (u8)code[3]; }

// Whether a checksum kept at `at` is that of the whole block with the blank value in its place.
bool sums_right(Bytes block, size_t at, const CardValues& v) {
    u8 kept[16], sum[16];
    std::memcpy(kept, &block[at], 16);
    std::memcpy(&block[at], v.blank, 16);
    md5(block.data(), block.size(), sum);
    return !std::memcmp(kept, sum, 16);
}

bool read_header(Nand& card, const CardDecrypt& decrypt, const std::string& code, const CardValues& v, Bytes& head) {
    if (!card.read(content_file(code), head, 0, kHead) || head.size() != kHead || !decrypt(v.start, head)) return false;
    return sums_right(head, 0x0C, v) && View(head).r32(4) == code_of(code);
}

}  // namespace

std::string card_channel_path(u64 id) {
    const u32 low = (u32)id;
    return content_file(fmt("%c%c%c%c", low >> 24, (low >> 16) & 255, (low >> 8) & 255, low & 255));
}

std::vector<CardChannel> SdChannels::list(Nand& card, Nand& console, const CardDecrypt& decrypt, int language) {
    std::vector<CardChannel> out;
    const CardValues* values = nullptr;
    for (const std::string& code : card.list(kRoot)) {
        u32 size = 0;
        if (code.size() != 4 || !card.size(content_file(code), size) || size <= kHead) continue;
        if (!values) values = card_values(console);
        CardChannel c;
        c.bytes = size;
        c.channel.id = 0x0001000100000000ull | code_of(code);
        c.channel.code = code;
        Bytes head;
        c.broken = !values || !read_header(card, decrypt, code, *values, head) || !banner_names(View(head), 0x80, language, c.channel);
        if (!c.broken) c.channel.id = View(head).r64(0);
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<std::shared_ptr<Channel>> SdChannels::read(Nand& card, Nand& console, const CardDecrypt& decrypt, int language) {
    std::vector<std::shared_ptr<Channel>> places(kSdPlaces), there;
    try {
        const CardValues* values = nullptr;
        for (const std::string& code : card.list(kRoot)) {
            if (code.size() != 4 || (!values && !(values = card_values(console)))) continue;
            Bytes head;
            if (!read_header(card, decrypt, code, *values, head)) continue;
            std::shared_ptr<Channel> c = std::make_shared<Channel>();
            c->id = View(head).r64(0);
            c->code = code;
            if (!banner_names(View(head), 0x80, language, *c)) continue;
            there.push_back(std::move(c));
        }
        // Each where the menu last had it, then the others in the first free places.
        Bytes loc;
        for (const char* name : {"/private/wii/loc.dat", "/private/wii/loc.bak"}) {
            if (!values || !card.read(name, loc, 0, kLocSize) || loc.size() != kLocSize || !decrypt(values->start, loc) ||
                std::memcmp(loc.data(), "sdal", 4) || !sums_right(loc, 4, *values))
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

bool SdChannels::header(Nand& card, Nand& console, const CardDecrypt& decrypt, u64 id, Bytes& head) {
    const u32 low = (u32)id;
    const std::string code = fmt("%c%c%c%c", low >> 24, (low >> 16) & 255, (low >> 8) & 255, low & 255);
    try {
        const CardValues* values = card_values(console);
        return values && read_header(card, decrypt, code, *values, head);
    } catch (const Error&) { return false; }
}

bool SdChannels::icon(Nand& card, Nand& console, const CardDecrypt& decrypt, Channel& c) {
    try {
        Bytes head;
        const CardValues* values = card_values(console);
        if (!values || !read_header(card, decrypt, c.code, *values, head)) return false;
        const u32 size = View(head).r32(8), rounded = (size + 63) & ~63u;
        if (!size || size > kIconMost) return false;
        Bytes data;
        if (!card.read(content_file(c.code), data, kHead, rounded) || data.size() != rounded || !decrypt(values->start, data)) return false;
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
