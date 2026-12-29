// The console's network settings, /shared2/sys/net/02/config.dat: three connections of 0x91C bytes after
// a header of 8. What each action changes in it was read from what the Wii Menu writes.
#pragma once
#include "platform.h"

namespace mnw {

class NetConfig {
public:
    static constexpr int kSlots = 3;
    enum Type { kNone, kWired, kWireless };          // as the pages number them

    explicit NetConfig(const Bytes& file) : file_(file) {}
    bool ok() const { return file_.size() == kSize; }
    const Bytes& file() const { return file_; }

    Type type(int slot) const;
    int used() const;                                 // the connection the console uses, or -1
    void use(int slot);                               // does nothing for one that is not set up
    void clear(int slot);
    void wire(int slot);                              // set up afresh as a wired one, everything automatic
    void passed(int slot);                            // it got through the connection test: and is used

private:
    static constexpr size_t kHeader = 8, kEach = 0x91C, kSize = kHeader + kSlots * kEach;
    // Of a connection's first byte.
    static constexpr u8 kCable = 0x01, kAutoDns = 0x02, kAutoIp = 0x04, kTested = 0x20, kUsed = 0x80;
    u8 flags(int slot) const { return ok() && slot >= 0 && slot < kSlots ? file_[kHeader + slot * kEach] : 0; }
    u8& flags_of(int slot) { return file_[kHeader + slot * kEach]; }

    Bytes file_;
};

}  // namespace mnw
