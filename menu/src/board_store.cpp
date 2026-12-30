#include "board_store.h"

#include <cstdlib>
#include <zlib.h>

#include <algorithm>

namespace mnw {

namespace {
const char* const kFile = "/title/00000001/00000002/data/cdb.vff";
constexpr u32 kHeader = 0x400, kRecord = 0x148;       // a file's own header, then the message's
constexpr u32 kText = 16 * 1024;                      // no title or body is longer; what is attached follows them
constexpr u32 kPicture = 0x20000;                     // ... and no picture is longer than this
void put32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
void fat_stamp(const Clock& c, u16& date, u16& time) {
    date = (u16)((c.year - 1980) << 9 | c.month << 5 | c.day);
    time = (u16)(c.hour << 11 | c.minute << 5 | c.second / 2);
}
// A record's name is when it is filed, as eight digits, and a serial.
std::string name_of(const std::string& path) { return path.substr(path.rfind('/') + 1); }
// Days from 1 January 2000 to a date of this century or the next.
long days_from_2000(int y, int m, int d) {
    y -= m <= 2;
    const long era = y / 400, yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 730425;
}
}  // namespace

u32 seconds_since_2000(const Clock& c) {
    return (u32)days_from_2000(c.year, c.month, c.day) * 86400 + c.hour * 3600 + c.minute * 60 + c.second;
}

Clock date_at(u32 seconds) {
    const long n = (long)(seconds / 86400) + 730425;
    const long era = n / 146097, doe = n - era * 146097;
    const long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    Clock c;
    c.day = (int)(doy - (153 * mp + 2) / 5 + 1);
    c.month = (int)(mp < 10 ? mp + 3 : mp - 9);
    c.year = (int)(yoe + era * 400 + (c.month <= 2));
    c.hour = (int)(seconds / 3600 % 24);
    c.minute = (int)(seconds / 60 % 60);
    c.second = (int)(seconds % 60);
    return c;
}

std::u16string to_utf16(const std::string& utf8) {
    std::u16string out;
    for (u32 c : utf8_chars(utf8)) {
        if (c < 0x10000) out += (char16_t)c;
        else { out += (char16_t)(0xD800 + ((c - 0x10000) >> 10)); out += (char16_t)(0xDC00 + (c & 0x3FF)); }
    }
    return out;
}

bool BoardStore::open(Nand& nand) {
    nand_ = &nand;
    return open_ = vff_.open(nand, kFile);
}

// A message lies in folders by when it came: year/month (from 0)/day/hour/minute/who/kind.
std::vector<std::string> BoardStore::records(int year, int month, int mday) {
    std::vector<std::string> out;
    const std::string day = fmt("%04d/%02d/%02d", year, month - 1, mday);
    for (const Vff::Entry& hour : vff_.list(day))
        for (const Vff::Entry& minute : vff_.list(day + "/" + hour.name)) {
            const std::string at = day + "/" + hour.name + "/" + minute.name;
            for (const Vff::Entry& who : vff_.list(at))
                for (const Vff::Entry& kind : vff_.list(at + "/" + who.name)) {         // txt, log, ...
                    if (!kind.folder || kind.name[0] == '.') continue;
                    const std::string in = at + "/" + who.name + "/" + kind.name;
                    for (const Vff::Entry& f : vff_.list(in))
                        if (!f.folder) out.push_back(in + "/" + f.name);
                }
        }
    return out;
}

std::vector<int> BoardStore::marked(int year, int month) {
    std::vector<int> out;
    if (!open_) return out;
    for (const Vff::Entry& day : vff_.list(fmt("%04d/%02d", year, month - 1))) {
        if (!day.folder || day.name[0] == '.') continue;
        const int mday = std::atoi(day.name.c_str());
        for (const std::string& path : records(year, month, mday)) {
            const size_t end = path.rfind('/');                       // .../<kind>/<file>
            if (end >= 3 && path.compare(end - 3, 3, "log")) { out.push_back(mday); break; }
        }
    }
    return out;
}

bool BoardStore::read(const std::string& path, Letter& out) {
    Bytes b;
    if (!vff_.read(path, b, 0, kHeader + kRecord + kText)) return false;
    try {
        const View v(b);
        if (!v.tag(0, "CDBFILE") || !v.tag(kHeader, "RI_5")) return false;
        const View m = v.from(kHeader);
        out.path = path;
        out.x = m.rf(0x04);
        out.y = m.rf(0x08);
        out.kind = m.r32(0x0C) & 0xFF;                 // above it: whether its sender can be refused
        out.sent = (u32)(m.r64(0x10) / 60750000);     // in ticks of the console's clock
        out.sender = m.str(0x18, 0x100);
        out.number = m.r64(0x18);
        out.from = m.r16(0x118);
        out.no_reply = m.r8(0x11B) != 0;
        const u32 title = m.r32(0x11C), body = m.r32(0x120);
        if (title && title < m.n) out.title = utf16be(m, title, m.n - title);       // 0: there is none
        if (body && body < m.n) out.body = utf16be(m, body, m.n - body);
        const u32 face = m.r32(0x124);
        if (face && face < m.n && m.n - face >= 74) out.face.assign(m.p + face, m.p + face + 74);
        // What is attached: two places, each with what it is (1: a picture), where and how long.
        for (int i = 0; i < 2; i++) {
            const u32 as = m.r32(0x128 + 12 * i), at = m.r32(0x12C + 12 * i), size = m.r32(0x130 + 12 * i);
            if (as != 1 || !at || !size || size > kPicture) continue;
            if (!vff_.read(path, out.photo, kHeader + at, size) || out.photo.size() != size) out.photo.clear();
        }
        // A position that is no number, or far off the board, would be drawn nowhere.
        if (!(out.x > -1000 && out.x < 1000)) out.x = 0;
        if (!(out.y > -1000 && out.y < 1000)) out.y = 0;
    } catch (const Error&) { return false; }
    return true;
}

std::vector<Letter> BoardStore::day(int year, int month, int mday) {
    std::vector<Letter> out;
    if (!open_) return out;
    for (const std::string& path : records(year, month, mday)) {
        Letter l;
        if (read(path, l)) out.push_back(std::move(l));
    }
    // By when they are filed, not by when they were written: a memo can be posted on another day.
    std::stable_sort(out.begin(), out.end(), [](const Letter& a, const Letter& b) { return name_of(a.path) < name_of(b.path); });
    return out;
}

// What changes: the position and the message's checksum (a CRC32 of all that comes before it), the
// count of times the file was written and when, and the dates of its folder entry.
bool BoardStore::move(const Letter& letter, const Clock& now, u32 seconds, const Vff::Patch& patch) {
    constexpr u32 kSum = 0x140;
    Bytes b;
    if (!open_ || !vff_.read(letter.path, b, 0, kHeader + kSum + 4) || b.size() != kHeader + kSum + 4) return false;
    u8 *head = b.data(), *msg = b.data() + kHeader;
    if (std::memcmp(head, "CDBFILE", 7) || std::memcmp(msg, "RI_5", 4)) return false;
    u8 sum[4];
    put32(sum, (u32)crc32(0, msg, kSum));
    if (std::memcmp(sum, msg + kSum, 4)) return false;                          // not as understood: leave it be
    u32 at[2];
    std::memcpy(&at[0], &letter.x, 4);
    std::memcpy(&at[1], &letter.y, 4);
    put32(msg + 4, at[0]);
    put32(msg + 8, at[1]);
    put32(msg + kSum, (u32)crc32(0, msg, kSum));
    put32(head + 0x74, View(b).r32(0x74) + 1);
    put32(head + 0x7C, seconds);
    u16 date, time;
    fat_stamp(now, date, time);
    // The message in one piece, so that the position and its checksum go in together.
    return vff_.rewrite(letter.path, {{kHeader + 4, Bytes(msg + 4, msg + kSum + 4)}, {0x74, Bytes(head + 0x74, head + 0x80)}}, date, time, patch);
}

bool BoardStore::full() const { return vff_.free_bytes() < 0x200000; }          // a tenth of the file

Bytes BoardStore::file_of(const char* description, u32 id, u32 count, u32 stamp, const Bytes& message) {
    Bytes console, out;
    if (!nand_->read("/title/00000001/00000002/data/nocopy/cdbwiiid.dat", console, 0, 8) || console.size() != 8) return out;
    out.assign(kHeader, 0);
    std::memcpy(out.data(), "CDBFILE\x02", 8);
    std::memcpy(&out[8], console.data(), 8);
    const size_t n = std::strlen(description) + 1;
    out[0x10] = (u8)n;
    std::memcpy(&out[0x14], description, n);
    put32(&out[0x70], id);
    put32(&out[0x74], count);
    put32(&out[0x7C], stamp);
    out.insert(out.end(), message.begin(), message.end());
    return out;
}

bool BoardStore::file(const char* description, const char* kind, u32 filed, const Bytes& message, u16 date, u16 time, const Vff::Patch& patch,
                      std::string* where, const std::string& whose) {
    // The record's number: the last one given out, plus one.
    u32 id = 0;
    Bytes counter;
    const bool counted = vff_.read("/cdb.conf", counter) && counter.size() == 4;
    if (counted) id = View(counter).r32(0) + 1;
    const Bytes b = file_of(description, id, 1, filed, message);
    if (b.empty()) return false;
    u8 next[4];
    put32(next, id);
    if (counted ? !vff_.rewrite("/cdb.conf", {{0, Bytes(next, next + 4)}}, date, time, patch) : !vff_.create("/cdb.conf", Bytes(next, next + 4), date, time, patch))
        return false;
    const Clock at = date_at(filed);
    const std::string folder = fmt("%04d/%02d/%02d/%02d/%02d/%s/%s", at.year, at.month - 1, at.day, at.hour, at.minute, whose.c_str(), kind);
    for (int serial = 0; serial < 1000; serial++) {
        const std::string path = folder + fmt("/%08X.%03d", (unsigned)filed, serial);
        Bytes there;
        if (vff_.read(path, there, 0, 1)) continue;
        if (!vff_.create(path, b, date, time, patch)) return false;
        if (where) *where = path;
        return true;
    }
    return false;
}

// The real menu mails a memo to the console itself and files what arrives (wii-ipl's TextWriter and
// nwc24 Manager); the record here is what that comes to. Its file header is that of the records the
// menu writes: no signature, key or size.
bool BoardStore::post(const std::string& body, int year, int month, int mday, float x, float y, const Clock& now, u32 seconds, const Vff::Patch& patch,
                      std::string* where, const Bytes& face) {
    constexpr u32 kSum = 0x140, kFace = 76;
    if (!open_ || full()) return false;
    // The console's Wii number, the memo's sender; a console that never had one writes none.
    u8 number[8] = {};
    Bytes mail;
    if (nand_->read("/shared2/wc24/nwc24msg.cfg", mail, 0, 16) && mail.size() == 16 && !std::memcmp(mail.data(), "WcCf", 4))
        std::memcpy(number, mail.data() + 8, 8);

    const std::u16string text = to_utf16(body);
    if (text.size() > kText / 2 - 4) return false;
    const u32 length = text.empty() ? 0 : ((u32)(text.size() + 4) * 2) & ~7u;
    const bool mii = !face.empty() && face.size() <= kFace;
    Bytes b((kRecord + length + (mii ? kFace : 0) + 31) & ~31u, 0);
    u8* msg = b.data();
    std::memcpy(msg, "RI_5", 4);
    u32 at[2];
    std::memcpy(&at[0], &x, 4);
    std::memcpy(&at[1], &y, 4);
    put32(msg + 4, at[0]);
    put32(msg + 8, at[1]);
    const u64 ticks = (u64)seconds * 60750000;
    put32(msg + 0x10, (u32)(ticks >> 32));
    put32(msg + 0x14, (u32)ticks);
    std::memcpy(msg + 0x18, number, 8);               // address type 0, the console's own
    msg[0x11B] = 1;                                   // no reply
    if (length) put32(msg + 0x120, kRecord);
    for (size_t i = 0; i < text.size(); i++) { msg[kRecord + 2 * i] = (u8)(text[i] >> 8); msg[kRecord + 2 * i + 1] = (u8)text[i]; }
    if (mii) {                                        // after the text
        put32(msg + 0x124, kRecord + length);
        std::copy(face.begin(), face.end(), msg + kRecord + length);
    }
    put32(msg + kSum, (u32)crc32(0, msg, kSum));

    u16 date, time;
    fat_stamp(now, date, time);
    // Filed under the day given, at the time it is now.
    const u32 filed = (u32)(days_from_2000(year, month, mday) * 86400 + now.hour * 3600 + now.minute * 60 + now.second);
    return file("ripl_board_record", "txt", filed, b, date, time, patch, where);
}

// The menu's record for a message (wii-ipl's iplCdbManager): after the fixed part the title, the text
// and the Mii, each only if there is one, then from a boundary of 32 what is attached.
bool BoardStore::deliver(const Delivery& d, float x, float y, const Clock& now, u32 seconds, const Vff::Patch& patch) {
    constexpr u32 kSum = 0x140, kAttached = 0x128, kFace = 76;
    if (!open_ || full() || d.sender.size() > 0xFF) return false;
    auto length = [](const std::u16string& s) { return s.empty() || !s[0] ? 0u : ((u32)(s.size() + 4) * 2) & ~7u; };
    const u32 title = length(d.title), body = length(d.body);
    u32 end = kRecord + title + body + (d.face.empty() ? 0 : kFace);
    end = (end + 31) & ~31u;
    u32 at[2] = {0, 0};
    for (int i = 0; i < 2; i++)
        if (!d.attached[i].empty()) { at[i] = end; end += ((u32)d.attached[i].size() + 31) & ~31u; }

    Bytes b(end, 0);
    u8* msg = b.data();
    std::memcpy(msg, "RI_5", 4);
    u32 place[2];
    std::memcpy(&place[0], &x, 4);
    std::memcpy(&place[1], &y, 4);
    put32(msg + 4, place[0]);
    put32(msg + 8, place[1]);
    put32(msg + 0x0C, d.flags);
    const u64 ticks = (u64)seconds * 60750000;
    put32(msg + 0x10, (u32)(ticks >> 32));
    put32(msg + 0x14, (u32)ticks);
    std::copy(d.sender.begin(), d.sender.end(), msg + 0x18);
    msg[0x119] = (u8)d.sender_type;
    msg[0x11B] = d.no_reply ? 1 : 0;
    auto text = [&](u32 offset_at, u32 from, const std::u16string& s, u32 room) {
        if (!room) return;
        put32(msg + offset_at, from);
        for (size_t i = 0; i < s.size() && 2 * i + 1 < room; i++) { msg[from + 2 * i] = (u8)(s[i] >> 8); msg[from + 2 * i + 1] = (u8)s[i]; }
    };
    text(0x11C, kRecord, d.title, title);
    text(0x120, kRecord + title, d.body, body);
    if (!d.face.empty() && d.face.size() <= kFace) {
        put32(msg + 0x124, kRecord + title + body);
        std::copy(d.face.begin(), d.face.end(), msg + kRecord + title + body);
    }
    for (int i = 0; i < 2; i++) {
        if (!at[i]) continue;
        put32(msg + kAttached + 12 * i, d.attached_as[i]);
        put32(msg + kAttached + 12 * i + 4, at[i]);
        put32(msg + kAttached + 12 * i + 8, (u32)d.attached[i].size());
        std::copy(d.attached[i].begin(), d.attached[i].end(), msg + at[i]);
    }
    put32(msg + kSum, (u32)crc32(0, msg, kSum));

    u16 date, time;
    fat_stamp(now, date, time);
    const u32 filed = d.year ? (u32)(days_from_2000(d.year, d.month, d.day) * 86400 + now.hour * 3600 + now.minute * 60 + now.second) : seconds;
    return file("ripl_board_record", d.kind.c_str(), filed, b, date, time, patch, nullptr, d.from);
}

bool BoardStore::any(int year, int month, int mday) { return open_ && !records(year, month, mday).empty(); }

}  // namespace mnw
