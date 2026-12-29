#include "netconfig.h"
#include <algorithm>

namespace mnw {

NetConfig::Type NetConfig::type(int slot) const {
    const u8 f = flags(slot);
    return !f ? kNone : f & kCable ? kWired : kWireless;
}

int NetConfig::used() const {
    for (int i = 0; i < kSlots; i++) if (flags(i) & kUsed) return i;
    return -1;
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
