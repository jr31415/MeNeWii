#include "mail.h"

#include <cctype>

#include "friends.h"
#include "sysconf.h"

namespace mnw {

namespace {
const char* const kIndex = "/shared2/wc24/mbox/wc24recv.ctl";
const char* const kBox = "/shared2/wc24/mbox/wc24recv.mbx";
constexpr u32 kEntry = 128;                           // the index's header and each of its entries
constexpr u32 kTextMost = 3000;                       // letters the menu takes of a message

u32 get32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
void put32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

// What a message is for, from its flags.
enum : u32 { kForRecipient = 1, kForAll = 2, kForProgram = 4, kForMenu = 8, kIncoming = 0x20, kFromAbove = 0x1000, kArrived = 0x200, kWhole = 0x200000 };

std::string lowered(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// The value of a header line, if the message has it; a line that goes on is one with the next.
bool header(const std::string& head, const char* name, std::string& value) {
    const std::string all = lowered(head), key = std::string(name) + ":";
    size_t at = 0;
    while ((at = all.find(key, at)) != std::string::npos && at && all[at - 1] != '\n') at++;
    if (at == std::string::npos) return false;
    at += key.size();
    value.clear();
    while (at < head.size()) {
        while (at < head.size() && (head[at] == ' ' || head[at] == '\t')) at++;
        const size_t end = std::min(head.find("\r\n", at), head.size());
        value += head.substr(at, end - at);
        at = end + 2;
        if (at >= head.size() || (head[at] != ' ' && head[at] != '\t')) break;
    }
    return true;
}

int digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)std::tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// Exactly this many hexadecimal figures at the start.
bool hex(const std::string& s, size_t figures, u32& out) {
    size_t n = 0;
    for (out = 0; n < s.size() && digit(s[n]) >= 0; n++) out = out << 4 | (u32)digit(s[n]);
    return n == figures;
}

std::string decode64(const std::string& s) {
    std::string out;
    u32 bits = 0;
    int have = 0;
    for (char c : s) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') break;
        else continue;
        bits = bits << 6 | (u32)v;
        if ((have += 6) >= 8) out += (char)(bits >> (have -= 8));
    }
    return out;
}

std::string decode_quoted(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '=') out += s[i];
        else if (i + 2 < s.size() && s[i + 1] == '\r' && s[i + 2] == '\n') i += 2;
        else if (i + 2 < s.size() && digit(s[i + 1]) >= 0 && digit(s[i + 2]) >= 0) { out += (char)(digit(s[i + 1]) << 4 | digit(s[i + 2])); i += 2; }
        else out += s[i];
    }
    return out;
}

bool decode(const std::string& data, const std::string& encoding, std::string& out) {
    const std::string how = lowered(encoding);
    if (how == "base64") out = decode64(data);
    else if (how == "quoted-printable") out = decode_quoted(data);
    else if (how.empty() || how == "7bit" || how == "8bit") out = data;
    else return false;
    return true;
}

// Into UTF-16 from the character sets that need no table of their own; false for the others.
bool convert(const std::string& data, const std::string& charset, std::u16string& out) {
    const std::string set = lowered(charset);
    if (set == "utf-16be") {
        for (size_t i = 0; i + 1 < data.size(); i += 2) out += (char16_t)((u8)data[i] << 8 | (u8)data[i + 1]);
    } else if (set == "utf-8" || set == "us-ascii" || set.empty()) {
        out += to_utf16(data);
    } else if (set == "iso-8859-1" || set == "windows-1252") {
        static const char16_t kHigh[32] = {0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F,
                                           0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178};
        for (char c : data) { const u8 b = (u8)c; out += b >= 0x80 && b < 0xA0 ? kHigh[b - 0x80] : (char16_t)b; }
    } else {
        return false;
    }
    return true;
}

// A header's text, with the words MIME wraps up (=?utf-8?B?...?=) unwrapped.
bool words(const std::string& s, std::u16string& out) {
    size_t at = 0;
    bool wrapped = false;                             // was the last thing such a word? Space between two is none.
    while (at < s.size()) {
        const size_t open = s.find("=?", at);
        const size_t a = open == std::string::npos ? std::string::npos : s.find('?', open + 2);
        const size_t b = a == std::string::npos ? std::string::npos : s.find('?', a + 1);
        const size_t end = b == std::string::npos ? std::string::npos : s.find("?=", b + 1);
        if (end == std::string::npos) return convert(s.substr(at), "utf-8", out);
        const std::string between = s.substr(at, open - at);
        if (!(wrapped && between.find_first_not_of(" \t") == std::string::npos) && !convert(between, "utf-8", out)) return false;
        const std::string body = s.substr(b + 1, end - b - 1);
        std::string plain;
        if (b == a + 2 && std::tolower((unsigned char)s[a + 1]) == 'b') plain = decode64(body);
        else if (b == a + 2 && std::tolower((unsigned char)s[a + 1]) == 'q') {
            std::string q = body;
            for (char& c : q) if (c == '_') c = ' ';
            plain = decode_quoted(q);
        } else return false;
        if (!convert(plain, s.substr(open + 2, a - open - 2), out)) return false;
        at = end + 2;
        wrapped = true;
    }
    return true;
}

// A part of the message that the index points to: its length in the top twelve bits, where in the rest.
bool field(const std::string& message, u32 packed, std::string& out) {
    const u32 length = packed >> 20, at = packed & 0xFFFFF;
    if ((size_t)at + length > message.size()) return false;
    out = message.substr(at, length);
    return true;
}

bool span(const std::string& message, u32 at, u32 size, std::string& out) {
    if (at > message.size() || size > message.size() - at) return false;
    out = message.substr(at, size);
    return true;
}

// Whether a Mii's 74 bytes could be one, by the ranges its parts have (wii-ipl, RFL_DataUtility.c); the
// menu leaves a Mii out of a letter if not.
bool mii_ok(const std::string& m) {
    if (m.size() != 74) return false;
    auto word = [&](int at) { return (u32)(u8)m[at] << 8 | (u8)m[at + 1]; };
    const u32 head = word(0), month = head >> 10 & 15, day = head >> 5 & 31;
    static const u8 kDays[13] = {0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month > 12 || !month != !day || (month && day > kDays[month]) || (head >> 1 & 15) >= 12) return false;
    if ((u8)m[0x16] > 128 || (u8)m[0x17] > 128 || m.compare(0x18, 8, std::string(8, '\0')) == 0) return false;
    struct Field { u8 at, from, width, low, high; };      // from: bits below the top of the word
    static constexpr Field kFields[] = {
        {0x20, 0, 3, 0, 7},  {0x20, 3, 3, 0, 5},  {0x20, 6, 4, 0, 11},                                          // face
        {0x22, 0, 7, 0, 71}, {0x22, 7, 3, 0, 7},                                                                // hair
        {0x24, 0, 5, 0, 23}, {0x24, 5, 5, 0, 11}, {0x26, 0, 3, 0, 7}, {0x26, 3, 4, 0, 8}, {0x26, 7, 5, 3, 18}, {0x26, 12, 4, 0, 12},  // brows
        {0x28, 0, 6, 0, 47}, {0x28, 6, 5, 0, 7},  {0x28, 11, 5, 0, 18}, {0x2A, 0, 3, 0, 5}, {0x2A, 3, 4, 0, 7}, {0x2A, 7, 4, 0, 12},  // eyes
        {0x2C, 0, 4, 0, 11}, {0x2C, 4, 4, 0, 8},  {0x2C, 8, 5, 0, 18},                                          // nose
        {0x2E, 0, 5, 0, 23}, {0x2E, 5, 2, 0, 2},  {0x2E, 7, 4, 0, 8},  {0x2E, 11, 5, 0, 18},                    // mouth
        {0x30, 0, 4, 0, 8},  {0x30, 4, 3, 0, 5},  {0x30, 7, 4, 0, 7},  {0x30, 11, 5, 0, 20},                    // glasses
        {0x32, 0, 2, 0, 3},  {0x32, 2, 2, 0, 3},  {0x32, 4, 3, 0, 7},  {0x32, 7, 4, 0, 8}, {0x32, 11, 5, 0, 16},  // beard
        {0x34, 1, 4, 0, 8},  {0x34, 5, 5, 0, 30}, {0x34, 10, 5, 0, 16},                                         // mole
    };
    for (const Field& f : kFields) {
        const u32 v = word(f.at) >> (16 - f.from - f.width) & ((1u << f.width) - 1);
        if (v < f.low || v > f.high) return false;
    }
    return true;
}

// Line ends as the menu's library leaves them in a message that came by e-mail.
std::u16string unix_lines(const std::u16string& s) {
    std::u16string out;
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] != u'\r' || i + 1 >= s.size() || s[i + 1] != u'\n') out += s[i];
    return out;
}

// Reads one message of the inbox into what goes on the board. False: it stays where it is.
bool understand(const u8* e, const std::string& message, const std::string& own, const FriendList& friends, u32 now, Delivery& d) {
    const u32 flags = get32(e + 4), head_size = get32(e + 16);
    if (head_size > message.size()) return false;
    const std::string head = message.substr(0, head_size);
    // For the menu from another console, or by e-mail; the rest is some program's own.
    const bool for_all = !(flags & kForRecipient) && (flags & kForAll);
    if (!for_all && !((flags & kForRecipient) && (flags & kForMenu))) return false;

    const u8* app = e + 12;
    const u8* group = e + 50;                                                 // the two after the program's code
    if (!std::memcmp(app, "HACA", 4)) return false;                           // a Mii, for the Mii Channel's parade
    const bool own_group = group[0] == 0 && group[1] <= 1;
    if (!own_group) {
        const u8 codes[6] = {app[0], app[1], app[2], app[3], group[0], group[1]};
        for (u8 c : codes) if (!(std::isupper(c) || std::isdigit(c))) return false;
        d.from = fmt("%.4s_%.2s", (const char*)app, (const char*)group);
    }
    std::string v;
    if (flags & kFromAbove && header(head, "x-wii-mb-updatesw", v)) return false;       // an "Update" letter

    // Sent with a delay: not before its hour.
    u32 hours = 0;
    if (header(head, "x-wii-mb-delay", v) && hex(v, 2, hours)) {
        const std::int64_t sent = (std::int64_t)get32(e + 40) * 60 - 3155673600;        // minutes since 1900
        if ((std::int64_t)now < sent + (std::int64_t)hours * 3600) return false;
    }
    u32 date = 0;
    if (header(head, "x-wii-mb-regdate", v) && hex(v, 4, date)) {
        d.year = 2000 + (date >> 9);
        d.month = (date >> 5) & 15;
        d.day = date & 31;
        if (d.month < 1 || d.month > 12 || d.day < 1) d.year = 0;
    }

    // Who sent it.
    std::string address;
    if (for_all) {
        std::string from;
        if (!header(head, "from", from)) return false;
        const size_t open = from.rfind('<'), close = from.rfind('>');
        address = open != std::string::npos && close != std::string::npos && close > open ? from.substr(open + 1, close - open - 1) : from;
        d.sender.assign(address.begin(), address.end());
        if (d.sender.size() > 0xFF) return false;
        d.sender_type = 2;
    } else {
        d.sender.assign(e + 32, e + 40);
        std::uint64_t id = 0;
        for (u8 c : d.sender) id = id << 8 | c;
        address = wii_number(id);
        d.sender_type = address == own ? 0 : 1;
    }
    const bool board_program = !std::memcmp(app, "HAEA", 4) || get32(app) == 2;
    const bool memo = board_program && !for_all && d.sender_type == 0;
    d.flags = memo ? Letter::kMemo : Letter::kLetter;
    u32 app_id = 0;
    if (header(head, "x-wii-mb-optout", v) && v.size() > 2 && v[0] == '1' && v[1] == '-' && hex(v.substr(2), 8, app_id)) d.flags |= 0x01000000;
    d.no_reply = header(head, "x-wii-mb-noreply", v);

    // The title: what the message calls its sender, or else the name in the address book.
    if (header(head, "x-wii-altname", v)) {
        const std::string name = decode64(v);
        if (name.size() <= 0x50) convert(name, "utf-16be", d.title);
    }
    if (d.title.empty())
        for (int i = 0; i < FriendList::kPlaces; i++) {
            const Friend& f = friends.at(i);
            if (f.there && (for_all ? !f.wii && lowered(f.address) == lowered(address) : f.wii && f.address == address)) { d.title = to_utf16(f.name); break; }
        }

    // The text; for one that came by e-mail, its subject first.
    std::string charset, encoding, data, plain;
    std::u16string subject, text;
    if (for_all && get32(e + 60) >> 20) {
        std::string s;
        if (!field(message, get32(e + 60), s) || !words(s, subject)) return false;
    }
    if (get32(e + 76)) {
        if (!field(message, get32(e + 64), charset) || !field(message, get32(e + 68), encoding)) return false;
        if (!span(message, get32(e + 72), get32(e + 76), data) || !decode(data, encoding, plain) || !convert(plain, charset, text)) return false;
    }
    text = text.substr(0, std::min<size_t>(text.find(u'\0'), kTextMost));
    subject = subject.substr(0, std::min<size_t>(subject.find(u'\0'), 256));
    if (for_all && !subject.empty()) d.body = subject + u"\n\n";
    d.body += for_all ? unix_lines(text) : text;

    // A Mii sent along.
    if (!(for_all && !(flags & kFromAbove)) && header(head, "x-wiiface", v)) {
        const std::string face = decode64(v);
        if (mii_ok(face)) d.face.assign(face.begin(), face.end());
    }

    // What is attached: at most two, and only one of them may say what kind of record it is.
    const u32 count = std::min<u32>(e[49], 2);
    for (u32 i = 0; i < count; i++) {
        const u32 type = get32(e + 104 + 4 * i);
        if (type == 0x20000) return false;                                    // a JPEG: the menu converts it
        u32 as = 0;
        std::string kind = d.kind;
        size_t most = 0;
        if (type == 0x20001 && d.kind == "txt") as = 1, kind = "odh", most = 0x14000 + 0x1400 - 1;
        else if (type == 0x30001 && !(i && d.attached_as[0] == 2)) as = 2, most = 0x1E000 - 1;
        else if (type == 0x30002 && d.kind == "txt") as = 4, kind = "dat", most = 0x2800 - 1;
        else continue;                                                        // the menu drops these too
        std::string part, bytes;
        if (!span(message, get32(e + 80 + 8 * i), get32(e + 84 + 8 * i), part)) return false;
        bytes = decode64(part);                                               // attachments travel as base64
        if (bytes.size() != get32(e + 96 + 4 * i)) return false;
        if (bytes.size() > most) continue;
        d.attached_as[i] = as;
        d.attached[i].assign(bytes.begin(), bytes.end());
        d.kind = kind;
    }
    return true;
}
}  // namespace

int receive_mail(Shared& s, BoardStore& board) {
    if (!s.patch_file || !Sysconf(s.nand).number("IPL.EULA", 0)) return 0;    // WiiConnect24 not agreed to
    Bytes index;
    auto read_index = [&]() {
        return s.nand.read(kIndex, index) && index.size() >= kEntry && !std::memcmp(index.data(), "WcTf", 4) && get32(&index[4]) == 4 &&
               get32(&index[20]) == index.size();
    };
    if (!read_index() || !get32(&index[8])) return 0;                         // no inbox, or nothing in it
    // While it is being changed the console must not be putting more into it.
    if (s.hold_mail && !s.hold_mail(true)) return 0;
    struct Release { Shared& s; ~Release() { if (s.hold_mail) s.hold_mail(false); } } release{s};
    if (!read_index() || !board.open(s.nand)) return 0;

    Vff box;
    if (!box.open(s.nand, kBox)) return 0;
    FriendList friends;
    friends.load(s.nand);
    const std::string own = FriendList::own(s.nand);
    const u32 now = seconds_since_2000(s.clock);
    const u32 places = std::min<u32>(get32(&index[12]), (u32)(index.size() - kEntry) / kEntry);
    int taken = 0;
    for (u32 n = 0; n < places && taken < 16; n++) {                          // the rest next time
        const u32 at = kEntry + n * kEntry;
        const u8* e = &index[at];
        const u32 id = get32(e), flags = get32(e + 4), size = get32(e + 8);
        if (!id || !size || size > 0x80000) continue;
        if ((flags & (kArrived | kIncoming | kWhole)) != (kArrived | kIncoming | kWhole) || flags >> 25) continue;
        const std::string name = fmt("/mb/r%07u.msg", (unsigned)id);
        Bytes bytes;
        if (!box.read(name, bytes, 0, size) || bytes.size() != size) continue;
        Delivery d;
        if (!understand(e, std::string(bytes.begin(), bytes.end()), own, friends, now, d)) continue;
        if (board.full()) break;
        // Somewhere in the part of the board that is for what comes in.
        const u32 chance = (id * 2654435761u + now * 1103515245u + 12345) >> 4;
        const float x = -230.0f + chance % 461, y = -80.0f + (chance / 461) % 261;
        if (!board.deliver(d, x, y, s.clock, now, s.patch_file)) break;

        // Out of the inbox as the menu takes it: its place is emptied and put first in the list of
        // free places, the file goes, the totals go down.
        Bytes entry(kEntry, 0), totals(index.begin(), index.begin() + kEntry);
        put32(&entry[12], get32(&totals[28]));
        put32(&totals[8], get32(&totals[8]) - 1);
        put32(&totals[16], get32(&totals[16]) - size);
        put32(&totals[28], at);
        taken++;
        if (!s.patch_file(kIndex, at, entry)) break;
        const bool gone = box.remove(name, s.patch_file);
        // The room left in the box, as the console's file system counts it: one cluster less than ours
        // (it takes the file for a disk with a first sector of its own).
        put32(&totals[36], std::max<u32>(box.free_bytes(), 512) - 512);
        if (!s.patch_file(kIndex, 0, totals) || !gone) break;
        std::copy(totals.begin(), totals.end(), index.begin());
    }
    return taken;
}

}  // namespace mnw
