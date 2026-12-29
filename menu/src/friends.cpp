#include "friends.h"

#include <cstring>

#include "board_store.h"

namespace mnw {

namespace {
const char* const kFile = "/shared2/wc24/nwc24fl.bin";
const char* const kConfig = "/shared2/wc24/nwc24msg.cfg";
// The file: a header with a bit and an identifier for every place, then the places.
constexpr u32 kHeader = 0x360, kEntry = 0x140, kSize = kHeader + FriendList::kPlaces * kEntry;
constexpr u32 kCount = 0x0C, kMarks = 0x10, kIds = 0x40;
constexpr u32 kName = 0x08, kAddress = 0x40;          // within a place
constexpr int kNameRoom = 12;                         // 16-bit letters, the last of them nought

u32 word(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
std::uint64_t wide(const u8* p) { return (std::uint64_t)word(p) << 32 | word(p + 4); }
void put(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
}  // namespace

std::string wii_number(std::uint64_t n) {
    const std::string all = fmt("%016llu", (unsigned long long)n);
    return all.substr(0, 4) + " " + all.substr(4, 4) + " " + all.substr(8, 4) + " " + all.substr(12);
}

std::string FriendList::own(Nand& nand) {
    Bytes b;
    if (!nand.read(kConfig, b, 0, 16) || b.size() != 16 || std::memcmp(b.data(), "WcCf", 4)) return wii_number(0);
    return wii_number(wide(b.data() + 8));
}

bool FriendList::load(Nand& nand) {
    for (Friend& f : friends_) f = Friend();
    if (!nand.read(kFile, data_) || data_.size() != kSize || std::memcmp(data_.data(), "WcFl", 4)) { data_.clear(); return false; }
    for (int i = 0; i < kPlaces; i++) parse(i);
    return true;
}

void FriendList::parse(int place) {
    Friend& f = friends_[place];
    f = Friend();
    if (!wide(data_.data() + kIds + 8 * place)) return;
    const u8* e = data_.data() + kHeader + kEntry * place;
    const u32 type = word(e);
    if (type != 1 && type != 2) return;
    f.there = true;
    f.wii = type == 1;
    // The console also marks in the header those that have since answered.
    f.confirmed = word(e + 4) == 2 || (word(data_.data() + kMarks + 4 * (place / 32)) >> (place % 32) & 1);
    for (int i = 0; i < kNameRoom; i++) {
        u32 c = (u32)e[kName + 2 * i] << 8 | e[kName + 2 * i + 1];
        if (!c) break;
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < kNameRoom) {
            i++;
            c = 0x10000 + ((c - 0xD800) << 10) + ((((u32)e[kName + 2 * i] << 8 | e[kName + 2 * i + 1]) - 0xDC00) & 0x3FF);
        }
        put_utf8(f.name, c);
    }
    if (f.wii) f.address = wii_number(wide(e + kAddress));
    else for (u32 i = kAddress; i < kEntry && e[i]; i++) f.address += (char)e[i];
}

bool FriendList::rename(int place, const std::string& name, Shared& s) {
    if (data_.empty() || !friends_[place].there || !s.patch_file) return false;
    const std::u16string letters = to_utf16(name);
    Bytes out(2 * kNameRoom, 0);
    for (size_t i = 0; i < letters.size() && i + 1 < (size_t)kNameRoom; i++) {
        out[2 * i] = (u8)(letters[i] >> 8);
        out[2 * i + 1] = (u8)letters[i];
    }
    const u32 at = kHeader + kEntry * place + kName;
    if (!s.patch_file(kFile, at, out)) return false;
    std::copy(out.begin(), out.end(), data_.begin() + at);
    parse(place);
    return true;
}

// The place first, then the header without it.
bool FriendList::erase(int place, Shared& s) {
    if (data_.empty() || !friends_[place].there || !s.patch_file) return false;
    const u32 at = kHeader + kEntry * place;
    if (!s.patch_file(kFile, at, Bytes(kEntry, 0))) return false;
    Bytes head(data_.begin(), data_.begin() + kHeader);
    std::fill_n(head.begin() + kIds + 8 * place, 8, (u8)0);
    put(&head[kCount], word(&head[kCount]) - 1);
    u8* marks = &head[kMarks + 4 * (place / 32)];
    put(marks, word(marks) & ~(1u << (place % 32)));
    if (!s.patch_file(kFile, 0, head)) return false;
    std::copy(head.begin(), head.end(), data_.begin());
    std::fill_n(data_.begin() + at, kEntry, (u8)0);
    parse(place);
    return true;
}

}  // namespace mnw
