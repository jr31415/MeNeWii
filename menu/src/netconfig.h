// The console's network settings, /shared2/sys/net/02/config.dat: three connections of 0x91C bytes after
// a header of 8. What each action changes in it was read from what the Wii Menu writes.
#pragma once
#include "platform.h"

namespace mnw {

// One connection, as it is edited. Security is the file's own number: 0 none, 1 and 2 WEP (64 and 128
// bits), 4 WPA-PSK with TKIP, 5 WPA2-PSK with AES, 6 WPA-PSK with AES.
struct Connection {
    bool wired = false, auto_ip = true, auto_dns = true, proxy = false, proxy_auth = false;
    u8 ip[4] = {}, mask[4] = {}, gateway[4] = {}, dns1[4] = {}, dns2[4] = {};
    int mtu = 0;
    std::string ssid;
    u8 security = 0;
    std::string key;                                  // the bytes themselves: a WEP key given in hex is decoded
    std::string server;                               // the proxy
    int port = 0;
    std::string user, password;
};

// A wireless network a search has found.
struct Network {
    std::string ssid;
    u8 security = 0;                                  // as a Connection's
    int level = 0;                                    // of the signal, 0 to 3
};

// What the wireless driver's scan hands back: a 16-bit count, then for each a record with its beacon's
// information elements after it. A name is listed once, with its strongest signal; hidden ones are not.
std::vector<Network> parse_scan(const u8* data, size_t size);

// The number the Wii Menu puts with a connection test that failed, and which of its messages goes
// with it (its NETGetStartupErrorCodeEx and Setting::getErrorNum). failure: the console's network
// error (small and negative), or what was wrong with the server's answer: -52100, its name was not
// found; -52200, anything else. Europe has messages of its own.
int network_error_code(int failure, int kind);
int network_error_message(int code, bool europe);

class NetConfig {
public:
    static constexpr int kSlots = 3;
    enum Type { kNone, kWired, kWireless };          // as the pages number them

    explicit NetConfig(const Bytes& file) : file_(file) {}
    bool ok() const { return file_.size() == kSize; }
    const Bytes& file() const { return file_; }

    Type type(int slot) const;
    int used() const;                                 // the connection the console uses, or -1
    int kind(int slot) const;                         // as error codes number it: 20 wired, 30 or 40 wireless, and the slot
    Connection get(int slot) const;                   // one not set up: a new wireless one, all automatic
    void put(int slot, const Connection& c);          // as edited: it has not passed a test since
    void use(int slot);                               // does nothing for one that is not set up
    void clear(int slot);
    void wire(int slot);                              // set up afresh as a wired one, everything automatic
    void passed(int slot);                            // it got through the connection test: and is used

private:
    static constexpr size_t kHeader = 8, kEach = 0x91C, kSize = kHeader + kSlots * kEach;
    // Of a connection's first byte.
    static constexpr u8 kCable = 0x01, kAutoDns = 0x02, kAutoIp = 0x04, kProxy = 0x10, kTested = 0x20, kUsed = 0x80;
    // Where things are within a connection. The proxy is there twice.
    static constexpr size_t kIp = 4, kMask = 8, kGateway = 12, kDns1 = 16, kDns2 = 20, kMtu = 26, kProxy1 = 0x24, kProxy2 = 0x16C,
                            kMethod = 0x7C2, kSsid = 0x7C4, kSsidLength = 0x7E5, kSecurity = 0x7E9, kKeyLength = 0x7ED, kKey = 0x7F0;
    static constexpr size_t kServer = 4, kServerSize = 255, kPort = 260, kUser = 262, kPassword = 295, kNameSize = 32;
    u8 flags(int slot) const { return ok() && slot >= 0 && slot < kSlots ? file_[kHeader + slot * kEach] : 0; }
    u8& flags_of(int slot) { return file_[kHeader + slot * kEach]; }

    Bytes file_;
};

}  // namespace mnw
