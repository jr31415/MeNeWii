#include "parental.h"

#include <algorithm>
#include <cstdio>

namespace mnw {

// IPL.PC: 0x80 when on; the rating board; the rating; the PIN's digits as text; the question; then the
// answer in 32 UTF-16 letters, and at the end how many of them are used.
namespace {
constexpr size_t kSize = 74, kPin = 3, kQuestion = 7, kAnswer = 8, kUsed = 72;
}

int Parental::letters(const std::string& s) {
    int n = 0;
    for (u32 c : utf8_chars(s)) n += c < 0x10000 ? 1 : 0;
    return n;
}

void Parental::load(const Sysconf& c) {
    *this = Parental();
    const View v = c.bytes("IPL.PC");
    if (v.n >= kSize) {
        on = v.p[0] & 0x80;
        board = v.p[1];
        rating = v.p[2];
        if (on) {
            for (size_t i = 0; i < kPinDigits; i++)
                if (v.p[kPin + i] >= '0' && v.p[kPin + i] <= '9') pin += (char)v.p[kPin + i];
            question = v.p[kQuestion];
            const size_t used = std::min<size_t>((u32)v.p[kUsed] << 8 | v.p[kUsed + 1], kAnswerMost);
            for (size_t i = 0; i < used; i++) put_utf8(answer, (u32)v.p[kAnswer + i * 2] << 8 | v.p[kAnswer + i * 2 + 1]);
        }
    }
    const u32 net = c.number("NET.CTPC", 0);
    restrict = (net & 4 ? 1 : 0) | (net & 2 ? 2 : 0) | (c.number("WWW.RST", 0) ? 4 : 0) | (net & 1 ? 8 : 0);
}

bool Parental::same_choices(const Parental& o) const {
    return on == o.on && rating == o.rating && question == o.question && restrict == o.restrict && pin == o.pin && answer == o.answer;
}

bool Parental::complete() const {
    return !on || ((int)pin.size() == kPinDigits && letters(answer) >= kAnswerLeast);
}

// As the Wii Menu has it: a rating above the limit, and "none" (0x80) is above every limit, "any"
// too; and the News Channel when it is restricted. The Internet and Shop channels see to themselves.
bool Parental::blocks(const u8* ratings, u64 title) const {
    if (!on) return false;
    const bool news = title >> 8 == 0x00010002484147ull;          // HAG, whatever the region
    return (board < 16 && ratings[board] > rating) || (news && (restrict & 8));
}

std::map<std::string, Bytes> Parental::changes(const Sysconf& c) const {
    std::map<std::string, Bytes> out;
    auto put = [&](const char* name, const Bytes& now) {
        const View was = c.bytes(name);
        if (was.n == now.size() && !std::equal(now.begin(), now.end(), was.p)) out[name] = now;
    };
    Bytes b(kSize, 0);
    b[0] = on ? 0x80 : 0;
    b[1] = board;
    b[2] = on ? rating : 20;
    if (on) {
        std::copy(pin.begin(), pin.end(), b.begin() + kPin);
        b[kQuestion] = question;
        size_t n = 0;
        for (u32 ch : utf8_chars(answer))
            if (ch < 0x10000 && n < kAnswerMost) { b[kAnswer + n * 2] = (u8)(ch >> 8); b[kAnswer + n * 2 + 1] = (u8)ch; n++; }
        b[kUsed + 1] = (u8)n;
    }
    put("IPL.PC", b);
    const u8 r = on ? restrict : 0;
    put("NET.CTPC", {0, 0, 0, (u8)((r & 1 ? 4 : 0) | (r & 2 ? 2 : 0) | (r & 8 ? 1 : 0))});
    put("WWW.RST", {(u8)(r & 4 ? 1 : 0)});
    return out;
}

bool Parental::network(Bytes& file) const {
    if (file.size() < 8) return false;
    const u8 was = file[5], now = on && (restrict & 2) ? was & ~3 : was | 3;
    file[5] = now;
    return now != was;
}

std::string confirmation_number(const u8 mac[6]) {
    u64 n = 0;
    for (int i = 0; i < 6; i++) n = n << 8 | mac[i];
    char s[9];
    std::snprintf(s, sizeof s, "%08u", (unsigned)(n % 100000000));
    return s;
}

std::string master_key(const std::string& number, int month, int day) {
    char date[5];
    std::snprintf(date, sizeof date, "%02u%02u", (unsigned)month % 100, (unsigned)day % 100);
    // The date and the number's last four digits, through a CRC-32 that is not inverted at the end.
    u32 crc = 0xFFFFFFFF;
    for (const char c : date + number.substr(4)) {
        crc ^= (u8)c;
        for (int bit = 0; bit < 8; bit++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    char key[6];
    std::snprintf(key, sizeof key, "%05u", (unsigned)(((crc ^ 0xAAAA) + 0x14C1) % 100000));
    return key;
}

}  // namespace mnw
