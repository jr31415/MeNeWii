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
constexpr u32 kName = 0x08, kMii = 0x20, kAddress = 0x40;   // within a place
constexpr int kNameRoom = 12;                         // 16-bit letters, the last of them nought

u32 word(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
std::uint64_t wide(const u8* p) { return (std::uint64_t)word(p) << 32 | word(p + 4); }
void put(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
void put_wide(u8* p, std::uint64_t v) { put(p, (u32)(v >> 32)); put(p + 4, (u32)v); }
constexpr u32 kTouched = 0x3C;                        // the library sets it when a friend is added
constexpr u32 kAddressRoom = 0x100;

char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
bool same(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) if (lower(a[i]) != lower(b[i])) return false;
    return true;
}
// What an e-mail address goes by in the header: a mark, its first seven letters and its length.
std::uint64_t mail_id(const std::string& a) {
    std::uint64_t v = 0x80;
    for (size_t i = 0; i < 7; i++) {
        if (i < a.size()) v |= (u8)lower(a[i]);
        v <<= 8;
    }
    return v | (a.size() & 0xFF);
}
}  // namespace

std::string wii_number(std::uint64_t n) {
    const std::string all = fmt("%016llu", (unsigned long long)n);
    return all.substr(0, 4) + " " + all.substr(4, 4) + " " + all.substr(8, 4) + " " + all.substr(12);
}

// After NWC24CheckUserId (the menu's own copy of it) and Dolphin's NWC24MakeUserID, which builds such
// a number: undone step by step, what is left must divide by the check polynomial.
bool wii_number_ok(std::uint64_t n) {
    constexpr std::uint64_t k53 = 0x001FFFFFFFFFFFFFULL;
    static const u8 kWhere[6] = {1, 5, 0, 4, 2, 3};
    static const u8 kNibble[16] = {13, 5, 9, 7, 0, 15, 10, 2, 12, 3, 14, 1, 8, 6, 11, 4};
    std::uint64_t x = (n ^ 0x00005E5E5E5E5E5EULL) & k53;
    x = (x >> 1) | ((x & 1) << 52);
    std::uint64_t m = x & ~0xFFFFFFFFFFFFULL;
    for (int i = 0; i < 6; i++) {
        const u8 b = (u8)(x >> (8 * kWhere[i]));
        m |= (std::uint64_t)(u8)(kNibble[b >> 4] << 4 | kNibble[b & 15]) << (8 * i);
    }
    m = (((m << 10) | (m >> 43)) & k53) ^ 0x0000B3B3B3B3B3B3ULL;
    for (int i = 0; i <= 42; i++) if (m >> (52 - i) & 1) m ^= 0x635ULL << (42 - i);
    return m == 0;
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
    if (wide(e + kMii)) f.mii.assign(e + kMii, e + kMii + 8);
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

bool FriendList::set_mii(int place, const Bytes& id, Shared& s) {
    if (data_.empty() || !friends_[place].there || id.size() != 8 || !s.patch_file) return false;
    const u32 at = kHeader + kEntry * place + kMii;
    if (!s.patch_file(kFile, at, id)) return false;
    std::copy(id.begin(), id.end(), data_.begin() + at);
    parse(place);
    return true;
}

bool FriendList::full() const {
    int n = 0;
    for (const Friend& f : friends_) n += f.there;
    return n >= kPlaces;
}

FriendList::Refusal FriendList::refuses_wii(std::uint64_t number, Nand& nand) const {
    if (wii_number(number) == own(nand)) return kOwn;
    if (number > 9999999999999999ULL || !wii_number_ok(number)) return kIncorrect;
    for (int i = 0; i < kPlaces && !data_.empty(); i++) if (wide(data_.data() + kIds + 8 * i) == number) return kTaken;
    return kNone;
}

// After NWC24CheckPublicMailAddr: something before the @, and a host's name after it.
FriendList::Refusal FriendList::refuses_mail(const std::string& a, Nand& nand) const {
    const size_t at = a.find('@');
    if (a.empty() || a.size() >= kAddressRoom || at == std::string::npos || at == 0) return kIncorrect;
    for (size_t i = 0; i < at; i++) if (a[i] <= ' ' || a[i] > '~' || std::strchr("()<>[]:;\\,\"", a[i])) return kIncorrect;
    const std::string host = a.substr(at + 1);
    if (host.empty() || host.front() == '.' || host.back() == '.' || host.find("..") != std::string::npos) return kIncorrect;
    for (char c : host) if (!((c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z') || c == '-' || c == '_' || c == '.')) return kIncorrect;
    // The configuration holds this console's own address: nobody else's ends the same way.
    Bytes config;
    if (nand.read(kConfig, config, 0x18, 0x40) && config.size() == 0x40) {
        const std::string mine((const char*)config.data(), strnlen((const char*)config.data(), config.size()));
        const size_t m = mine.find('@');
        if (m != std::string::npos && same(mine.substr(m), a.substr(at))) return kOwn;
    }
    for (const Friend& f : friends_) if (f.there && !f.wii && same(f.address, a)) return kTaken;
    return kNone;
}

int FriendList::add_wii(std::uint64_t number, const std::string& name, const Bytes& mii, Shared& s) {
    Bytes address(8);
    put_wide(address.data(), number);
    return add(1, number, address, name, mii, s);
}

int FriendList::add_mail(const std::string& a, const std::string& name, const Bytes& mii, Shared& s) {
    return add(2, mail_id(a), Bytes(a.begin(), a.end()), name, mii, s);
}

// The place first, then the header that says it is taken, as the console's library writes them.
int FriendList::add(u32 type, std::uint64_t id, const Bytes& address, const std::string& name, const Bytes& mii, Shared& s) {
    if (data_.empty() || !s.patch_file || address.size() > kAddressRoom) return -1;
    int place = 0;
    while (place < kPlaces && wide(data_.data() + kIds + 8 * place)) place++;
    if (place == kPlaces) return -1;
    Bytes entry(kEntry, 0);
    put(&entry[0], type);
    put(&entry[4], 1);                                // waiting to be answered
    const std::u16string letters = to_utf16(name);
    for (size_t i = 0; i < letters.size() && i + 1 < (size_t)kNameRoom; i++) {
        entry[kName + 2 * i] = (u8)(letters[i] >> 8);
        entry[kName + 2 * i + 1] = (u8)letters[i];
    }
    std::copy(address.begin(), address.end(), entry.begin() + kAddress);
    if (mii.size() == 8) std::copy(mii.begin(), mii.end(), entry.begin() + kMii);
    const u32 at = kHeader + kEntry * place;
    if (!s.patch_file(kFile, at, entry)) return -1;
    Bytes head(data_.begin(), data_.begin() + kHeader);
    put_wide(&head[kIds + 8 * place], id);
    put(&head[kCount], word(&head[kCount]) + 1);
    put(&head[kTouched], word(&head[kTouched]) | 1);
    u8* marks = &head[kMarks + 4 * (place / 32)];
    put(marks, word(marks) & ~(1u << (place % 32)));
    if (!s.patch_file(kFile, 0, head)) return -1;
    std::copy(entry.begin(), entry.end(), data_.begin() + at);
    std::copy(head.begin(), head.end(), data_.begin());
    parse(place);
    return place;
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
