#include "netconfig.h"
#include <algorithm>
#include <cstring>

namespace mnw {

NetConfig::Type NetConfig::type(int slot) const {
    const u8 f = flags(slot);
    return !f ? kNone : f & kCable ? kWired : kWireless;
}

int NetConfig::used() const {
    for (int i = 0; i < kSlots; i++) if (flags(i) & kUsed) return i;
    return -1;
}

int NetConfig::kind(int slot) const {
    if (type(slot) == kWired) return 20 + slot;
    return (type(slot) == kWireless && file_[kHeader + slot * kEach + kMethod] == 1 ? 40 : 30) + slot;
}

int network_error_code(int failure, int kind) {
    if (failure <= -30000) return kind - failure;
    const bool wired = kind >= 20 && kind < 30;
    int base = 50100;
    switch (failure) {
        case -45: base = 50200; break;
        case -28: base = 50300; break;
        case -62: base = 50400; break;
        case -100: case -101: case -102: base = 52000; break;
        case -111: base = 52700; break;
        case -121: base = wired ? 51400 : 51000; break;
        case -39: case -48: case -76: case -112: base = wired ? 51400 : 51300; break;
    }
    return base + kind;
}

int network_error_message(int code, bool europe) {
    static const int kBelow[] = {33000, 50200, 50300, 50400, 50500, 51040, 51050, 51100, 51400, 51500, 52100, 52200, 52300, 52500,
                                 52600, 52700, 52800, 55000};
    static const int kMessage[] = {404, 405, 406, 407, 408, 409, 420, 409, 410, 411, 412, 413, 414, 415, 416, 417, 418, 419};
    const int own = europe ? 20 : 0;
    if (code >= 32001 && code <= 32003) return code - 32001 + 401 + own;
    for (int i = 0; i < 18; i++) if (code < kBelow[i]) return kMessage[i] + own;
    return 453;
}

Connection NetConfig::get(int slot) const {
    Connection c;
    if (type(slot) == kNone) return c;
    const u8* p = file_.data() + kHeader + slot * kEach;
    auto text = [p](size_t at, size_t most) { return std::string((const char*)p + at, strnlen((const char*)p + at, most)); };
    c.wired = p[0] & kCable;
    c.auto_ip = p[0] & kAutoIp;
    c.auto_dns = p[0] & kAutoDns;
    c.proxy = p[0] & kProxy;
    std::memcpy(c.ip, p + kIp, 4);
    std::memcpy(c.mask, p + kMask, 4);
    std::memcpy(c.gateway, p + kGateway, 4);
    std::memcpy(c.dns1, p + kDns1, 4);
    std::memcpy(c.dns2, p + kDns2, 4);
    c.mtu = p[kMtu] << 8 | p[kMtu + 1];
    c.ssid = std::string((const char*)p + kSsid, std::min<size_t>(p[kSsidLength], kNameSize));
    c.security = p[kSecurity];
    c.key = std::string((const char*)p + kKey, std::min<size_t>(p[kKeyLength], 64));     // bytes, not a string
    c.proxy_auth = p[kProxy1 + 1] != 0;
    c.server = text(kProxy1 + kServer, kServerSize);
    c.port = p[kProxy1 + kPort] << 8 | p[kProxy1 + kPort + 1];
    c.user = text(kProxy1 + kUser, kNameSize);
    c.password = text(kProxy1 + kPassword, kNameSize);
    return c;
}

void NetConfig::put(int slot, const Connection& c) {
    if (!ok() || slot < 0 || slot >= kSlots) return;
    u8* p = file_.data() + kHeader + slot * kEach;
    auto text = [p](size_t at, size_t size, const std::string& s) {
        std::memset(p + at, 0, size);
        std::memcpy(p + at, s.data(), std::min(s.size(), size));
    };
    auto two = [p](size_t at, int n) { p[at] = (u8)(n >> 8); p[at + 1] = (u8)n; };
    p[0] = (u8)((p[0] & kUsed) | (c.wired ? kCable : 0) | (c.auto_ip ? kAutoIp : 0) | (c.auto_dns ? kAutoDns : 0) | (c.proxy ? kProxy : 0));
    std::memcpy(p + kIp, c.ip, 4);
    std::memcpy(p + kMask, c.mask, 4);
    std::memcpy(p + kGateway, c.gateway, 4);
    std::memcpy(p + kDns1, c.dns1, 4);
    std::memcpy(p + kDns2, c.dns2, 4);
    two(kMtu, c.mtu);
    text(kSsid, kNameSize, c.ssid);
    p[kSsidLength] = (u8)std::min<size_t>(c.ssid.size(), kNameSize);
    p[kSecurity] = c.security;
    text(kKey, 64, c.key);
    p[kKeyLength] = (u8)std::min<size_t>(c.key.size(), 64);
    for (const size_t at : {kProxy1, kProxy2}) {
        p[at] = c.proxy;
        p[at + 1] = c.proxy_auth;
        text(at + kServer, kServerSize, c.server);
        two(at + kPort, c.port);
        text(at + kUser, kNameSize, c.user);
        text(at + kPassword, kNameSize, c.password);
    }
    if (p[0] & kUsed) file_[4] = c.wired ? 2 : 1;
}

void NetConfig::use(int slot) {
    if (type(slot) == kNone) return;
    for (int i = 0; i < kSlots; i++) flags_of(i) &= (u8)~kUsed;
    flags_of(slot) |= kUsed;
    file_[4] = type(slot) == kWired ? 2 : 1;          // the header says what kind that one is
}

void NetConfig::clear(int slot) {
    if (!ok() || slot < 0 || slot >= kSlots) return;
    const bool was_used = used() == slot;
    std::fill_n(file_.begin() + kHeader + slot * kEach, kEach, 0);
    if (was_used) file_[4] = 0;
}

void NetConfig::wire(int slot) {
    if (!ok() || slot < 0 || slot >= kSlots) return;
    clear(slot);
    flags_of(slot) = kCable | kAutoDns | kAutoIp;
}

void NetConfig::passed(int slot) {
    if (type(slot) == kNone) return;
    flags_of(slot) |= kTested;
    use(slot);
}

namespace {

// Which kind of key a network asks for, from its capabilities and information elements.
u8 security_of(u16 capabilities, const u8* ie, size_t size) {
    bool rsn = false, rsn_aes = false, wpa = false, wpa_aes = false;
    for (size_t o = 0; o + 2 <= size && o + 2 + ie[o + 1] <= size; o += 2 + ie[o + 1]) {
        const u8 id = ie[o], len = ie[o + 1];
        const u8* d = ie + o + 2;
        const bool wpa_element = id == 0xDD && len >= 4 && d[0] == 0x00 && d[1] == 0x50 && d[2] == 0xF2 && d[3] == 0x01;
        if (id != 0x30 && !wpa_element) continue;
        (id == 0x30 ? rsn : wpa) = true;
        // Version, the group's cipher, then how many ciphers for one station and which: type 4 is AES.
        size_t at = (wpa_element ? 4 : 0) + 6;
        if (at + 2 > len) continue;
        size_t n = d[at] | d[at + 1] << 8;
        for (at += 2; n && at + 4 <= len; n--, at += 4)
            if (d[at + 3] == 4) (id == 0x30 ? rsn_aes : wpa_aes) = true;
    }
    if (rsn_aes) return 5;
    if (wpa_aes) return 6;
    if (rsn || wpa) return 4;
    return capabilities & 0x10 ? 1 : 0;              // privacy without either: WEP
}

}  // namespace

std::vector<Network> parse_scan(const u8* data, size_t size) {
    constexpr size_t kRecord = 62;                    // before the information elements
    std::vector<Network> found;
    if (size < 2) return found;
    auto be = [data](size_t o) { return (u16)(data[o] << 8 | data[o + 1]); };
    size_t at = 2;
    for (int i = 0, n = be(0); i < n && at + kRecord <= size; i++) {
        const size_t said = be(at), elements = be(at + 60), needed = kRecord + elements;
        const size_t name = std::min<size_t>(be(at + 10), 32);
        Network w;
        w.ssid.assign((const char*)data + at + 12, name);
        w.security = security_of(be(at + 44), data + at + kRecord, std::min(elements, size - at - kRecord));
        const u16 strength = be(at + 2);
        w.level = strength > 195 ? 3 : strength > 180 ? 2 : strength > 170 ? 1 : 0;
        // The record says how long it is, in bytes or in pairs of them; either way it holds its elements.
        const size_t step = said >= needed ? said : said * 2;
        at += std::max(step, needed);
        if (w.ssid.empty() || !w.ssid[0]) continue;
        const auto same = std::find_if(found.begin(), found.end(), [&](const Network& o) { return o.ssid == w.ssid && o.security == w.security; });
        if (same == found.end()) found.push_back(w);
        else same->level = std::max(same->level, w.level);
    }
    return found;
}

}  // namespace mnw
