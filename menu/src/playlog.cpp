#include "playlog.h"

#include <zlib.h>

#include <algorithm>

#include "board_store.h"
#include "screen.h"

// What the note says and how it is laid out follow wii-ipl (koopthekoopa), a decompilation of the Wii
// Menu, and were checked against notes the Wii Menu itself wrote.

namespace mnw {

namespace {
const char* const kPlayFile = "/title/00000001/00000002/data/play_rec.dat";
constexpr u32 kPlay = 128, kName = 21;                // the play record, and each line of the name in it
constexpr u64 kTicks = 60750000;                      // of the console's clock, a second
constexpr u32 kFileHead = 0x400, kRecord = 0x148, kSum = 0x140, kHistory = 2;    // the record's kind

// The list attached to the note: ten plays, the time of those beyond them, ten people written to and
// the number of further ones.
constexpr u32 kEntries = 10, kEntry = 0x88, kExtra = 8 + kEntries * kEntry, kSent = kExtra + 8;
constexpr u32 kPerson = 26, kMore = kSent + kEntries * kPerson, kList = kMore + 4, kOldList = kSent;
constexpr u32 kLongest = 2100;                        // characters of the note
constexpr size_t kNameKept = 10;                      // of a friend's name

void put32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
void put64(u8* p, u64 v) { put32(p, (u32)(v >> 32)); put32(p + 4, (u32)v); }
u32 get32(const u8* p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
u64 get64(const u8* p) { return (u64)get32(p) << 32 | get32(p + 4); }

u32 sum_of(const u8* record) {
    u32 sum = 0;
    for (u32 at = 4; at < kPlay; at += 4) sum += get32(record + at);
    return sum;
}

// UTF-16 as it lies in a record: up to max characters, ended by a nought.
std::u16string text_at(const u8* p, size_t max) {
    std::u16string out;
    for (size_t i = 0; i < max && (p[2 * i] || p[2 * i + 1]); i++) out += (char16_t)(p[2 * i] << 8 | p[2 * i + 1]);
    return out;
}

std::u16string hours_and_minutes(u32 minutes, const std::u16string& between) {
    const u32 h = minutes / 60, m = minutes % 60;
    std::u16string out{(char16_t)(u'0' + h / 10 % 10), (char16_t)(u'0' + h % 10)};
    out += between;
    out += (char16_t)(u'0' + m / 10);
    out += (char16_t)(u'0' + m % 10);
    return out;
}

// The note's words, from its list.
std::u16string note_text(const Bytes& list, const std::function<std::string(u32)>& text) {
    const std::u16string between = to_utf16(text(138));
    const std::u16string indent = u"\n     ";
    std::u16string out;
    bool played = false, sent = false;
    for (u32 i = 0; i < kEntries; i++) {
        played = played || list[8 + i * kEntry];
        sent = sent || list[kSent + i * kPerson];
    }
    if (played) {
        out = to_utf16(text(132));                    // "Today's Play History"
        u32 total = 0;
        for (u32 i = 0; i < kEntries; i++) {
            const u8* e = &list[8 + i * kEntry];
            if (!e[0]) continue;
            const u8* r = e + 8;
            const u64 start = get64(r + 0x58), end = get64(r + 0x60);
            u32 minutes = end > start ? (u32)std::min<u64>((end - start) / kTicks / 60, 1439) : 0;
            minutes = std::max(minutes, 1u);
            total += minutes;
            out += u"\n\n" + text_at(r + 4, kName);
            const std::u16string second = text_at(r + 4 + 2 * kName, kName);
            if (!second.empty()) out += u"\n" + second;
            out += indent + hours_and_minutes(minutes, between);
        }
        if (const u64 extra = get64(&list[kExtra])) {
            const u32 minutes = std::max((u32)(extra / kTicks / 60), 1u);
            total += minutes;
            out += u"\n\n" + to_utf16(text(137)) + indent + hours_and_minutes(minutes, between);       // "Others"
        }
        out += u"\n\n" + to_utf16(text(135)) + indent + hours_and_minutes(total, between);            // "Total Play Time"
    }
    if (sent) {                                       // written down by the Wii Menu as messages go out
        if (!out.empty()) out += u"\n\n\u2606 \u2606 \u2606 \u2606 \u2606\n\n";
        out += to_utf16(text(144)) + u"\n";
        for (u32 i = 0; i < kEntries; i++)
            if (list[kSent + i * kPerson]) out += u"\n" + text_at(&list[kSent + i * kPerson + 2], 12);
        if (u32 more = get32(&list[kMore])) {
            if (more > 100) more = 99;
            out += u"\n\n" + to_utf16(text(145)) + u" " + to_utf16(fmt("%u", (unsigned)more)) + u" " + to_utf16(text(146));
        }
    }
    if (out.size() > kLongest - 1) out.resize(kLongest - 1);
    return out;
}

// The message: its header, the title, the words and the list. header: what an existing note's keeps.
Bytes message_of(Bytes header, const std::u16string& title, const std::u16string& body, const Bytes& list) {
    const auto room = [](const std::u16string& s) { return s.empty() ? 0u : ((u32)(s.size() + 4) * 2) & ~7u; };
    u32 at = kRecord;
    const u32 title_at = title.empty() ? 0 : at;
    at += room(title);
    const u32 body_at = body.empty() ? 0 : at;
    at += room(body);
    at = (at + 31) & ~31u;
    Bytes b(at + (((u32)list.size() + 31) & ~31u), 0);
    std::memcpy(b.data(), header.data(), 0x11C);
    put32(&b[0x11C], title_at);
    put32(&b[0x120], body_at);
    put32(&b[0x128], 3);                              // attached: a play history
    put32(&b[0x12C], at);
    put32(&b[0x130], (u32)list.size());
    auto write = [&](u32 to, const std::u16string& s) {
        for (size_t i = 0; i < s.size(); i++) { b[to + 2 * i] = (u8)(s[i] >> 8); b[to + 2 * i + 1] = (u8)s[i]; }
    };
    write(title_at, title);
    write(body_at, body);
    std::copy(list.begin(), list.end(), b.begin() + at);
    put32(&b[kSum], (u32)crc32(0, b.data(), kSum));
    return b;
}

void add_play(Bytes& list, const Bytes& record) {
    for (u32 i = 0; i < kEntries; i++) {
        u8* e = &list[8 + i * kEntry];
        if (e[0]) continue;
        e[0] = 1;
        std::memcpy(e + 8, record.data(), kPlay);
        return;
    }
    const u64 start = get64(&record[0x58]), end = get64(&record[0x60]);
    put64(&list[kExtra], get64(&list[kExtra]) + (end > start ? end - start : 0));
}
// Who has been written to: ten by name, the rest counted.
void add_sent(Bytes& list, const std::u16string& name) {
    for (u32 i = 0; i < kEntries; i++) {
        u8* e = &list[kSent + i * kPerson];
        if (e[0]) continue;
        std::memset(e, 0, kPerson);
        e[0] = 1;
        for (size_t c = 0; c < name.size() && c < kNameKept; c++) {
            e[2 + 2 * c] = (u8)(name[c] >> 8);
            e[3 + 2 * c] = (u8)name[c];
        }
        return;
    }
    put32(&list[kMore], get32(&list[kMore]) + 1);
}
}  // namespace

bool BoardStore::log_play(const Bytes& record, const std::function<std::string(u32)>& text, u32 seconds, const Clock& now, const Vff::Patch& patch) {
    if (!open_ || record.size() != kPlay) return false;
    // Filed by when it ended, within the years the console's calendar has.
    const u64 end = get64(&record[0x60]) / kTicks;
    const u32 first = seconds_since_2000(Clock{2000, 1, 1, 6, 0, 0, 0}), last = seconds_since_2000(Clock{2035, 12, 31, 1, 0, 0, 0});
    u32 filed = (u32)std::min<u64>(end, last + 86399);
    if (end > last + 86399) filed = last + filed % 86400;
    filed = std::max(filed, first);
    return history(filed, [&](Bytes& list) { add_play(list, record); }, text, seconds, now, patch);
}

bool BoardStore::log_sent(const std::u16string& name, const std::function<std::string(u32)>& text, u32 seconds, const Clock& now,
                          const Vff::Patch& patch) {
    return open_ && history(seconds, [&](Bytes& list) { add_sent(list, name); }, text, seconds, now, patch);
}

// The day's white envelope, made or added to.
bool BoardStore::history(u32 filed, const std::function<void(Bytes&)>& add, const std::function<std::string(u32)>& text, u32 seconds, const Clock& now,
                         const Vff::Patch& patch) {
    u16 date, time;
    date = (u16)((now.year - 1980) << 9 | now.month << 5 | now.day);
    time = (u16)(now.hour << 11 | now.minute << 5 | now.second / 2);
    const u64 written = (u64)seconds * kTicks;

    // The day's note, if it has one.
    const Clock on = date_at(filed);
    std::vector<std::string> paths = records(on.year, on.month, on.day);
    std::sort(paths.begin(), paths.end(), [](const std::string& a, const std::string& b) { return a.substr(a.rfind('/')) < b.substr(b.rfind('/')); });
    for (const std::string& path : paths) {
        if (path.find("/log/") == std::string::npos) continue;
        Bytes old;
        if (!vff_.read(path, old) || old.size() < kFileHead + kRecord) continue;
        const u8* m = &old[kFileHead];
        const size_t len = old.size() - kFileHead;
        if (std::memcmp(&old[0], "CDBFILE", 7) || std::memcmp(m, "RI_5", 4) || get32(m + 0x0C) != kHistory) continue;
        if ((u32)crc32(0, m, kSum) != get32(m + kSum)) continue;                     // not as understood: leave it be
        const u32 title_at = get32(m + 0x11C), at = get32(m + 0x12C), size = get32(m + 0x130);
        if (at > len || size > len - at || (size != kList && size != kOldList) || title_at >= len) continue;
        Bytes list(kList, 0);
        std::copy(m + at, m + at + size, list.begin());                              // an older note has plays only
        add(list);
        Bytes header(m, m + 0x11C);
        put64(&header[0x10], written);
        std::u16string title;
        if (title_at) title = text_at(m + title_at, (len - title_at) / 2);
        const Bytes message = message_of(header, title, note_text(list, text), list);
        Bytes whole(old.begin(), old.begin() + kFileHead);
        put32(&whole[0x74], get32(&whole[0x74]) + 1);
        put32(&whole[0x7C], seconds);
        whole.insert(whole.end(), message.begin(), message.end());
        return vff_.replace(path, whole, date, time, patch);
    }

    if (full()) return false;
    Bytes list(kList, 0);
    std::memcpy(list.data(), "03_0", 4);
    add(list);
    Bytes header(0x11C, 0);                           // in the middle of the board, from no one
    std::memcpy(header.data(), "RI_5", 4);
    put32(&header[0x0C], kHistory);
    put64(&header[0x10], written);
    header[0x11B] = 1;                                // no reply
    const Bytes message = message_of(header, to_utf16(text(136)), note_text(list, text), list);       // "Today's Accomplishments"
    return file("playtimelog", "log", filed, message, date, time, patch, nullptr);
}

void note_play(Shared& s, const std::string& name, const std::string& line2, const std::string& code, const std::string& maker) {
    if (!s.make_file) return;
    Bytes r(kPlay, 0);
    const std::string* const lines[2] = {&name, &line2};
    for (int n = 0; n < 2; n++) {
        const std::u16string u = to_utf16(*lines[n]);
        for (size_t i = 0; i < u.size() && i < kName - 1; i++) {
            r[4 + n * 2 * kName + 2 * i] = (u8)(u[i] >> 8);
            r[5 + n * 2 * kName + 2 * i] = (u8)u[i];
        }
    }
    const u64 now = (u64)seconds_since_2000(s.clock) * kTicks;
    put64(&r[0x58], now);                             // the program moves the second on while it runs
    put64(&r[0x60], now);
    std::memcpy(&r[0x68], code.data(), std::min<size_t>(code.size(), 4));
    std::memcpy(&r[0x6C], maker.data(), std::min<size_t>(maker.size(), 2));
    put32(&r[0], sum_of(r.data()));
    s.make_file(kPlayFile, r);
}

bool just_returned(Shared& s) {
    Bytes r;
    if (!s.nand.read(kPlayFile, r, 0, kPlay) || r.size() != kPlay || sum_of(r.data()) != get32(r.data())) return false;
    const long long ago = (long long)seconds_since_2000(s.clock) - (long long)(get64(&r[0x60]) / kTicks);
    return ago > -60 && ago < 60;
}

void file_play(Shared& s) {
    Bytes r;
    if (!s.remove_file || !s.patch_file || !s.nand.read(kPlayFile, r, 0, kPlay) || r.size() != kPlay || sum_of(r.data()) != get32(r.data())) return;
    BoardStore board;
    if (!board.open(s.nand) || board.full()) return;  // it keeps until there is room
    board.log_play(r, [&](u32 n) { return s.files.text(n); }, seconds_since_2000(s.clock), s.clock, s.patch_file);
    s.remove_file(kPlayFile);
}

}  // namespace mnw
