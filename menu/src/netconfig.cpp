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

}  // namespace mnw
