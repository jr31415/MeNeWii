// Putting a save back into internal memory on the console. The files must be the game's own, or it
// cannot read them: the program becomes the game (as far as IOS is concerned) while it writes, as
// the Wii Menu does.
#pragma once
#include <gccore.h>
#include <ogc/mutex.h>

#include "platform.h"

namespace mnw {

class WiiSaveStore : public SaveStore {
public:
    explicit WiiSaveStore(mutex_t& nand) : nand_(nand) {}       // held from begin() to end()
    Result check(u64 title) override;
    Result begin(u64 title) override;
    bool folder(const std::string& name, u8 perm, u8 attr) override;
    bool create(const std::string& name, u8 perm, u8 attr) override;
    bool write(const u8* data, size_t len) override;
    bool commit() override;
    void end() override;

private:
    void close();
    mutex_t& nand_;
    std::string data_;                                  // the title's data folder
    u32 owner_ = 0;
    s32 fd_ = -1;
    bool begun_ = false;
    std::vector<std::string> top_;                      // what to move in
};

// The console's check of a signature made over 20 bytes, with the two certificates kept with it.
bool wii_verify(const u8 hash[20], const u8 signature[60], const Bytes& certificates);

}  // namespace mnw
