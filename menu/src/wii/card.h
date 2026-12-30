// The SD card on the console, for reading only: its files, and the console's own decryption with its
// SD card key.
#pragma once
#include <ogc/mutex.h>

#include "sd_channels.h"

namespace mnw {

class WiiCard : public Nand {
public:
    WiiCard();
    ~WiiCard() override;
    // Takes up the card in the slot afresh, so that one put in since is seen. False: there is none
    // that can be read.
    bool mount();
    bool read(const std::string& path, Bytes& out, u32 off, u32 len) override;
    std::vector<std::string> list(const std::string& path) override;
    mutex_t lock = LWP_MUTEX_NULL;                    // held while the slot's driver is restarted

private:
    void unmount();
    bool mounted_ = false;
};

bool wii_card_decrypt(const u8 iv[16], Bytes& data);

}  // namespace mnw
