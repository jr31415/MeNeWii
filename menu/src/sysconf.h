// The console's settings file, shared2/sys/SYSCONF, as read. Saving is the platform's (screen.h).
#pragma once
#include "platform.h"

namespace mnw {

class Sysconf {
public:
    explicit Sysconf(Nand& n);                        // empty if it cannot be read
    View bytes(const std::string& name) const;        // of one setting; empty: the file does not have it
    u32 number(const std::string& name, u32 otherwise) const;      // a setting of one to four bytes
    std::string nickname() const;                     // IPL.NIK, UTF-8

private:
    Bytes file_;
    std::map<std::string, std::pair<size_t, size_t>> at_;          // name: where its value is, and how long
};

}  // namespace mnw
