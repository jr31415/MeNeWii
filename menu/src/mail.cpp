#include "mail.h"
#include "mii.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>

#include "charset_tables.h"
#include "files.h"
#include "friends.h"
#include "jpeg.h"
#include "sysconf.h"

namespace mnw {

namespace {
const char* const kIndex = "/shared2/wc24/mbox/wc24recv.ctl";
const char* const kBox = "/shared2/wc24/mbox/wc24recv.mbx";
const char* const kOutIndex = "/shared2/wc24/mbox/wc24send.ctl";
const char* const kOutBox = "/shared2/wc24/mbox/wc24send.mbx";
const char* const kConfig = "/shared2/wc24/nwc24msg.cfg";
constexpr u32 kEntry = 128;                           // the index's header and each of its entries
constexpr u32 kTextMost = 3000;                       // letters the menu takes of a message

u32 get32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
void put32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

// What a message is for, from its flags.
enum : u32 { kForRecipient = 1, kForAll = 2, kForProgram = 4, kForMenu = 8, kIncoming = 0x20, kFromAbove = 0x1000, kArrived = 0x200, kWhole = 0x200000 };
constexpr size_t kPictureMost = 0x14000;          // bytes of a picture on the board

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

// Shift JIS's two bytes to the character, 0 for none.
char16_t shift_jis(u8 lead, u8 trail) {
    if (trail < 0x40 || trail > 0xFC || !((lead >= 0x81 && lead <= 0x9F) || (lead >= 0xE0 && lead <= 0xFC))) return 0;
    return kShiftJis[(lead - (lead <= 0x9F ? 0x81 : 0xC1)) * 189 + trail - 0x40];
}

void from_shift_jis(const std::string& data, std::u16string& out) {
    for (size_t i = 0; i < data.size(); i++) {
        const u8 b = (u8)data[i];
        if (b < 0x80) out += (char16_t)b;
        else if (b >= 0xA1 && b <= 0xDF) out += (char16_t)(0xFF61 + b - 0xA1);      // half-width katakana
        else {
            const char16_t c = i + 1 < data.size() ? shift_jis(b, (u8)data[i + 1]) : 0;
            if (c) i++;
            out += c ? c : u'?';
        }
    }
}

// ISO-2022-JP: escape sequences switch between ASCII, JIS Roman, half-width katakana and the two-byte
// set, whose pairs are Shift JIS's rows and places counted another way.
void from_iso_2022_jp(const std::string& data, std::u16string& out) {
    enum { kAscii, kRoman, kKana, kKanji } set = kAscii;
    for (size_t i = 0; i < data.size(); i++) {
        const u8 b = (u8)data[i];
        if (b == 0x1B && i + 2 < data.size()) {
            const char a = data[i + 1], c = data[i + 2];
            if (a == '$' && (c == '@' || c == 'B')) set = kKanji;
            else if (a == '(' && c == 'B') set = kAscii;
            else if (a == '(' && c == 'J') set = kRoman;
            else if (a == '(' && c == 'I') set = kKana;
            else { out += (char16_t)b; continue; }
            i += 2;
        } else if (b < 0x21 || b > 0x7E) {
            out += (char16_t)b;                         // spaces and line ends, whatever the set
        } else if (set == kKanji && i + 1 < data.size()) {
            const u8 row = b - 0x21, place = (u8)data[++i] - 0x21;
            const u8 lead = row / 2 + (row < 62 ? 0x81 : 0xC1);
            const u8 trail = row % 2 ? place + 0x9F : place + 0x40 + (place >= 63);
            const char16_t c = place < 94 ? shift_jis(lead, trail) : 0;
            out += c ? c : u'?';
        } else if (set == kKana && b <= 0x5F) {
            out += (char16_t)(0xFF61 + b - 0x21);
        } else {
            out += set == kRoman && b == 0x5C ? u'\u00A5' : set == kRoman && b == 0x7E ? u'\u203E' : (char16_t)b;
        }
    }
}

void from_euc_kr(const std::string& data, std::u16string& out) {
    for (size_t i = 0; i < data.size(); i++) {
        const u8 a = (u8)data[i];
        if (a < 0x80) { out += (char16_t)a; continue; }
        const u8 b = i + 1 < data.size() ? (u8)data[i + 1] : 0;
        const char16_t c = a >= 0xA1 && a <= 0xFE && b >= 0xA1 && b <= 0xFE ? kEucKr[(a - 0xA1) * 94 + b - 0xA1] : 0;
        if (c) i++;
        out += c ? c : u'?';
    }
}

// Into UTF-16; false for a character set that the Wii Menu of this console has no way to read either.
// All of them read Japanese; only the Korean one has a table for Korean, and none one for Chinese.
bool convert(const std::string& data, const std::string& charset, bool korean, std::u16string& out) {
    const std::string set = lowered(charset);
    static const char* const kNames[] = {"iso-8859-2", "iso-8859-3",   "iso-8859-7",   "iso-8859-10",
                                         "iso-8859-15", "windows-1250", "windows-1252", "windows-1253"};
    const size_t single = std::find(std::begin(kNames), std::end(kNames), set) - std::begin(kNames);
    if (set == "utf-16be") {
        for (size_t i = 0; i + 1 < data.size(); i += 2) out += (char16_t)((u8)data[i] << 8 | (u8)data[i + 1]);
    } else if (set == "utf-32be") {
        for (size_t i = 0; i + 3 < data.size(); i += 4) {
            u32 c = get32((const u8*)data.data() + i);
            if (c >= 0x10000 && c <= 0x10FFFF) { out += (char16_t)(0xD800 + ((c - 0x10000) >> 10)); c = 0xDC00 + (c & 0x3FF); }
            out += (char16_t)(c <= 0xFFFF ? c : u'?');
        }
    } else if (set == "utf-8" || set == "us-ascii" || set.empty()) {
        out += to_utf16(data);
    } else if (set == "iso-8859-1") {
        for (char c : data) out += (char16_t)(u8)c;
    } else if (single < std::size(kNames)) {
        for (char c : data) {
            const u8 b = (u8)c;
            out += b < 0x80 ? (char16_t)b : kSingleByte[single][b - 0x80] ? kSingleByte[single][b - 0x80] : u'?';
        }
    } else if (set == "shift_jis") {
        from_shift_jis(data, out);
    } else if (set == "iso-2022-jp") {
        from_iso_2022_jp(data, out);
    } else if (set == "euc-kr" && korean) {
        from_euc_kr(data, out);
    } else {
        return false;
    }
    return true;
}

// A header's text, with the words MIME wraps up (=?utf-8?B?...?=) unwrapped.
bool words(const std::string& s, bool korean, std::u16string& out) {
    size_t at = 0;
    bool wrapped = false;                             // was the last thing such a word? Space between two is none.
    while (at < s.size()) {
        const size_t open = s.find("=?", at);
        const size_t a = open == std::string::npos ? std::string::npos : s.find('?', open + 2);
        const size_t b = a == std::string::npos ? std::string::npos : s.find('?', a + 1);
        const size_t end = b == std::string::npos ? std::string::npos : s.find("?=", b + 1);
        if (end == std::string::npos) return convert(s.substr(at), "utf-8", korean, out);
        const std::string between = s.substr(at, open - at);
        if (!(wrapped && between.find_first_not_of(" \t") == std::string::npos) && !convert(between, "utf-8", korean, out)) return false;
        const std::string body = s.substr(b + 1, end - b - 1);
        std::string plain;
        if (b == a + 2 && std::tolower((unsigned char)s[a + 1]) == 'b') plain = decode64(body);
        else if (b == a + 2 && std::tolower((unsigned char)s[a + 1]) == 'q') {
            std::string q = body;
            for (char& c : q) if (c == '_') c = ' ';
            plain = decode_quoted(q);
        } else return false;
        if (!convert(plain, s.substr(open + 2, a - open - 2), korean, out)) return false;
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

// Line ends as the menu's library leaves them in a message that came by e-mail.
std::u16string unix_lines(const std::u16string& s) {
    std::u16string out;
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] != u'\r' || i + 1 >= s.size() || s[i + 1] != u'\n') out += s[i];
    return out;
}

bool plain_ascii(const std::string& s) {
    return std::all_of(s.begin(), s.end(), [](char c) { return !((u8)c & 0x80); });
}

std::string encode64(const std::string& s) {
    static const char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < s.size(); i += 3) {
        const u32 v = (u32)(u8)s[i] << 16 | (i + 1 < s.size() ? (u32)(u8)s[i + 1] << 8 : 0) | (i + 2 < s.size() ? (u8)s[i + 2] : 0);
        out += kLetters[v >> 18];
        out += kLetters[v >> 12 & 63];
        out += i + 1 < s.size() ? kLetters[v >> 6 & 63] : '=';
        out += i + 2 < s.size() ? kLetters[v & 63] : '=';
    }
    return out;
}

std::string encode_quoted(const std::string& s) {
    std::string out;
    size_t line = 0;
    for (size_t i = 0; i < s.size(); i++) {
        const u8 c = (u8)s[i];
        if (c == '\r' && i + 1 < s.size() && s[i + 1] == '\n') { out += "\r\n"; line = 0; i++; continue; }
        const std::string one = c >= ' ' && c < 127 && c != '=' ? std::string(1, (char)c) : fmt("=%02X", c);
        if (line + one.size() > 75) { out += "=\r\n"; line = 0; }
        out += one;
        line += one.size();
    }
    return out;
}

// A JPEG made into the picture the board keeps. One that cannot be read is replaced, as by the menu, by
// the menu's own picture with a question mark; if even that fails the letter comes without.
bool converted(MenuFiles& files, Bytes& photo) {
    Bytes picture;
    bool done = jpeg_to_odh(View(photo.data(), photo.size()), kPictureMost, picture);
    if (!done && files.has("my_question.jpg")) {
        const Bytes stand_in = files.file("my_question.jpg");
        done = jpeg_to_odh(View(stand_in.data(), stand_in.size()), kPictureMost, picture);
    }
    if (done) photo.swap(picture); else photo.clear();
    return done;
}

// Reads one message of the inbox into what goes on the board. False: it stays where it is.
bool understand(const u8* e, const std::string& message, const std::string& own, const FriendList& friends, u32 now, bool korean, MenuFiles& files, Delivery& d) {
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
        if (name.size() <= 0x50) convert(name, "utf-16be", korean, d.title);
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
        if (!field(message, get32(e + 60), s) || !words(s, korean, subject)) return false;
    }
    if (get32(e + 76)) {
        if (!field(message, get32(e + 64), charset) || !field(message, get32(e + 68), encoding)) return false;
        if (!span(message, get32(e + 72), get32(e + 76), data) || !decode(data, encoding, plain) || !convert(plain, charset, korean, text)) return false;
    }
    text = text.substr(0, std::min<size_t>(text.find(u'\0'), kTextMost));
    subject = subject.substr(0, std::min<size_t>(subject.find(u'\0'), 256));
    if (for_all && !subject.empty()) d.body = subject + u"\n\n";
    d.body += for_all ? unix_lines(text) : text;

    // A Mii sent along.
    if (!(for_all && !(flags & kFromAbove)) && header(head, "x-wiiface", v)) {
        const std::string face = decode64(v);
        if (mii_ok(View((const u8*)face.data(), face.size()))) d.face.assign(face.begin(), face.end());
    }

    // What is attached: at most two, and only one of them may say what kind of record it is.
    const u32 count = std::min<u32>(e[49], 2);
    for (u32 i = 0; i < count; i++) {
        const u32 type = get32(e + 104 + 4 * i);
        u32 as = 0;
        std::string kind = d.kind;
        size_t most = 0;
        if (type == 0x20000 && d.kind == "txt") as = 1, kind = "odh", most = 0x80000;      // a JPEG, to be converted
        else if (type == 0x20001 && d.kind == "txt") as = 1, kind = "odh", most = kPictureMost + 0x1400 - 1;
        else if (type == 0x30001 && !(i && d.attached_as[0] == 2)) as = 2, most = 0x1E000 - 1;
        else if (type == 0x30002 && d.kind == "txt") as = 4, kind = "dat", most = 0x2800 - 1;
        else continue;                                                        // the menu drops these too
        std::string part, bytes;
        if (!span(message, get32(e + 80 + 8 * i), get32(e + 84 + 8 * i), part)) return false;
        bytes = decode64(part);                                               // attachments travel as base64
        if (bytes.size() != get32(e + 96 + 4 * i)) return false;
        if (bytes.size() > most) continue;
        d.attached[i].assign(bytes.begin(), bytes.end());
        if (type == 0x20000 && !converted(files, d.attached[i])) continue;
        d.attached_as[i] = as;
        d.kind = kind;
    }
    return true;
}
}  // namespace

// The message a new e-mail friend gets, put into the outbox as the menu's library puts it there, for
// the console to send. The words are the console's own (385 and 386).
// What a message going out says of itself; the rest is the same for all.
struct Outgoing {
    std::string to;                                    // an address
    std::string subject;                               // none: no such line
    const char* charset = "us-ascii";
    const char* encoding = "7bit";
    std::string body;                                  // encoded
    u32 plain = 0;                                     // bytes before encoding
    u32 flags = 0x00200312;                            // in the outbox, to go out as e-mail
    u32 command = 0;                                   // for a Wii: what its light is to do
    Bytes face;                                        // a Mii that goes with it
    Bytes picture;                                     // a photo for another Wii (ODH)
};

// This console's number and address: "w" and the number before the ending the configuration holds,
// "@wii.com" or another service's.
bool own_address(Shared& s, std::uint64_t& number, std::string& mine) {
    Bytes config;
    if (!s.nand.read(kConfig, config, 0, 0x118) || config.size() != 0x118 || std::memcmp(config.data(), "WcCf", 4)) return false;
    const std::string ending((const char*)&config[0x18], strnlen((const char*)&config[0x18], 0x100));
    const size_t at_sign = ending.find('@');
    if (at_sign == std::string::npos) return false;
    number = 0;
    for (int i = 8; i < 16; i++) number = number << 8 | config[i];
    mine = fmt("w%016llu", (unsigned long long)number) + ending.substr(at_sign);
    return true;
}

// Puts the message in WiiConnect24's outbox, from where the console sends it; false: nothing queued.
bool queue(Shared& s, const Outgoing& o) {
    if (!s.patch_file || !Sysconf(s.nand).number("IPL.EULA", 0)) return false;
    std::uint64_t number = 0;
    std::string mine;
    if (!own_address(s, number, mine)) return false;

    if (s.hold_mail && !s.hold_mail(true)) return false;
    struct Release { Shared& s; ~Release() { if (s.hold_mail) s.hold_mail(false); } } release{s};
    Bytes index;
    if (!s.nand.read(kOutIndex, index) || index.size() < kEntry || std::memcmp(index.data(), "WcTf", 4) || get32(&index[4]) != 4 ||
        get32(&index[20]) != index.size()) return false;
    const u32 count = get32(&index[8]), most = get32(&index[12]), id = get32(&index[24]), place = get32(&index[28]);
    if (count >= most || !place || place % kEntry || place + kEntry > index.size() || get32(&index[place])) return false;
    Vff box;
    if (!box.open(s.nand, kOutBox)) return false;

    const Clock& c = s.clock;
    static const char* const kMonth[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    // Mail is dated in universal time; failing the console's, the clock's own will have to do.
    std::uint64_t unix = s.universal_time ? s.universal_time() : 0;
    if (!unix) unix = (std::uint64_t)seconds_since_2000(c) + 946684800;
    const std::time_t stamp = (std::time_t)unix;
    std::tm utc{};
    gmtime_r(&stamp, &utc);
    const u32 minutes = (u32)(unix / 60) + 36816480;                           // since 1900

    // The index points into the text: the length in the top twelve bits, where in the rest.
    std::string m = "MAIL FROM: " + mine + "\r\nRCPT TO: " + o.to + "\r\nDATA\r\n";
    auto line = [&](const char* name, const std::string& value) {
        m += name;
        m += ": ";
        const u32 packed = (u32)value.size() << 20 | (u32)m.size();
        m += value + "\r\n";
        return packed;
    };
    line("Date", fmt("%d %s %d %02d:%02d:%02d -0000", utc.tm_mday, kMonth[utc.tm_mon], utc.tm_year + 1900, utc.tm_hour, utc.tm_min, utc.tm_sec));
    const u32 from_at = line("From", mine);
    const u32 to_at = line("To", o.to);
    line("Message-Id", fmt("<%05u%016llu%08X@", (unsigned)id, (unsigned long long)number, (unsigned)minutes) + mine.substr(mine.find('@') + 1) + ">");
    if (o.command) {
        line("X-Wii-AppId", "2-48414541-0001");        // the menu, HAEA
        line("X-Wii-Cmd", fmt("%08X", (unsigned)o.command));
    }
    if (!o.face.empty()) {                              // the Mii on the letter, folded where the console folds it
        const std::string face = encode64(std::string(o.face.begin(), o.face.end()));
        line("X-WiiFace", face.substr(0, 56) + "\r\n " + (face.size() > 56 ? face.substr(56) : std::string()));
    }
    const u32 subject_at = o.subject.empty() ? 0 : line("Subject", o.subject);
    line("MIME-Version", "1.0");
    // With a photo the text and the picture are two parts, parted by a line naming the time and the message.
    const std::string boundary = fmt("Boundary-NWC24-%08X%05u", (unsigned)minutes, (unsigned)id);
    u32 parts_at = 0;
    if (!o.picture.empty()) {
        m += "Content-Type: multipart/mixed;\r\n boundary=\"" + boundary + "\"\r\n";
        parts_at = (u32)m.size();
        m += "\r\n--" + boundary + "\r\n";
    }
    m += "Content-Type: text/plain; charset=";
    const u32 charset_at = (u32)(std::strlen(o.charset) + 1) << 20 | (u32)m.size();      // the line's end counted in
    m += o.charset;
    m += "\r\n";
    m += "Content-Transfer-Encoding: ";
    const u32 encoding_at = (u32)(std::strlen(o.encoding) + 1) << 20 | (u32)m.size();
    m += o.encoding;
    m += "\r\n\r\n";
    const u32 text_at = (u32)m.size();
    m += o.body;
    u32 picture_at = 0, picture_size = 0;
    if (!o.picture.empty()) {
        const std::string name = fmt("a%07u.wii", (unsigned)id);
        m += "\r\n--" + boundary + "\r\nContent-Type: image/x-wii-picture;\r\n name=" + name +
             "\r\nContent-Transfer-Encoding: base64\r\nContent-Disposition: attachment;\r\n filename=" + name + "\r\n\r\n";
        picture_at = (u32)m.size();
        const std::string packed = encode64(std::string(o.picture.begin(), o.picture.end()));
        for (size_t i = 0; i < packed.size(); i += 76) m += packed.substr(i, 76) + "\r\n";
        m += "\r\n";
        picture_size = (u32)m.size() - picture_at;
        m += "\r\n--" + boundary + "--\r\n";
    }
    if (m.size() >= 0x80000) return false;

    Bytes file(m.begin(), m.end());
    file.resize((file.size() + 31) / 32 * 32, 0);      // the library reads 32 bytes at a time
    const u16 date = (u16)((c.year - 1980) << 9 | c.month << 5 | c.day), time = (u16)(c.hour << 11 | c.minute << 5 | c.second / 2);
    if (!box.create(fmt("/mb/s%07u.msg", (unsigned)id), file, date, time, s.patch_file)) return false;

    Bytes entry(kEntry, 0);
    put32(&entry[0], id);
    put32(&entry[4], o.flags | (o.picture.empty() ? 0 : 0x10000));
    put32(&entry[8], (u32)m.size());
    std::memcpy(&entry[12], "HAEA", 4);
    put32(&entry[16], parts_at ? parts_at : text_at);
    put32(&entry[24], o.command);
    put32(&entry[32], (u32)(number >> 32));
    put32(&entry[36], (u32)number);
    put32(&entry[40], minutes);
    put32(&entry[48], 0x01000001);                     // one address, and the menu's group
    put32(&entry[52], from_at);
    put32(&entry[56], to_at);
    put32(&entry[60], subject_at);
    put32(&entry[64], charset_at);
    put32(&entry[68], encoding_at);
    put32(&entry[72], text_at);
    put32(&entry[76], (u32)o.body.size());
    put32(&entry[104], 0x10000);                       // nothing attached: text, both
    put32(&entry[108], 0x10000);
    if (!o.picture.empty()) {
        entry[49] = 1;                                 // one thing attached: where it is, its size, its kind
        put32(&entry[80], picture_at);
        put32(&entry[84], picture_size);
        put32(&entry[96], (u32)o.picture.size());
        put32(&entry[104], 0x20001);
    }
    put32(&entry[112], o.plain);
    put32(&entry[120], 0x80000000);
    Bytes totals(index.begin(), index.begin() + kEntry);
    put32(&totals[8], count + 1);
    put32(&totals[16], get32(&totals[16]) + (u32)m.size());
    put32(&totals[24], id + 1);
    put32(&totals[28], get32(&index[place + 12]));     // the next free place
    if (!count) put32(&totals[32], id);                // the oldest
    put32(&totals[36], std::max<u32>(box.free_bytes(), 512) - 512);
    return s.patch_file(kOutIndex, place, entry) && s.patch_file(kOutIndex, 0, totals);
}

// Text for e-mail: as it is while plain, else UTF-8 and quoted.
void set_mail_text(Outgoing& o, std::string body) {
    for (size_t at = 0; (at = body.find('\n', at)) != std::string::npos; at += 2) body.replace(at, 1, "\r\n");
    o.plain = (u32)body.size();
    if (!plain_ascii(body)) {
        o.charset = "utf-8";
        o.encoding = "quoted-printable";
        body = encode_quoted(body);
    }
    o.body = std::move(body);
}

std::string encode_header(const std::string& s) { return plain_ascii(s) ? s : "=?utf-8?B?" + encode64(s) + "?="; }

bool send_registration(Shared& s, const std::string& to) {
    std::uint64_t number = 0;
    std::string mine;
    if (!own_address(s, number, mine)) return false;
    const std::string own = mine.substr(0, mine.find('@'));
    std::string body = s.files.text(386);
    const std::string example = "w1234567890123456";
    for (size_t at = 0; (at = body.find(example, at)) != std::string::npos; at += own.size()) body.replace(at, example.size(), own);
    Outgoing o;
    o.to = to;
    o.subject = encode_header(s.files.text(385));
    set_mail_text(o, body);
    return queue(s, o);
}

bool send_letter(Shared& s, const Friend& to, const std::string& text, const Bytes& face, const Bytes& picture) {
    std::uint64_t number = 0;
    std::string mine;
    if (!to.there || !to.confirmed || !own_address(s, number, mine)) return false;
    if (!picture.empty() && !to.wii) return false;     // photos go only to other Wiis
    Outgoing o;
    o.picture = picture;
    if (!to.wii) {
        o.to = to.address;
        o.face = face;
        o.subject = encode_header(s.files.text(387));  // "Wii Message"
        set_mail_text(o, text);
        return queue(s, o);
    }
    o.to = "w";
    for (char c : to.address) if (c != ' ') o.to += c;
    o.to += mine.substr(mine.find('@'));
    o.flags = 0x00200319;
    o.command = 0x00044001;
    o.face = face;
    o.charset = "utf-16be";
    o.encoding = "base64";
    std::string wide;                                  // a letter with nothing in it goes as a space
    for (char16_t c : to_utf16(text.empty() ? std::string(" ") : text)) { wide += (char)(c >> 8); wide += (char)c; }
    o.plain = (u32)wide.size();
    const std::string packed = encode64(wide);
    for (size_t i = 0; i < packed.size(); i += 76) o.body += packed.substr(i, 76) + "\r\n";
    o.body += "\r\n";
    return queue(s, o);
}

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
        if (!understand(e, std::string(bytes.begin(), bytes.end()), own, friends, now, s.set.region == 4, s.files, d)) continue;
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
