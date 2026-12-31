// The SD card on the console: its files, and the console's own decryption and encryption with its
// SD card key.
#pragma once
#include <ogc/mutex.h>

#include "sd_channels.h"
#include "volumes.h"

namespace mnw {

class WiiCard : public Nand, public CardStore, public Volume {
public:
    WiiCard();
    ~WiiCard() override;
    // Takes up the card in the slot afresh, so that one put in since is seen. False: there is none
    // that can be read.
    bool mount();
    // What the slot was last seen to hold, so that a card taken out and put back is taken up again.
    void seen(bool there) { if (!there) taken_out_ = true; }
    bool read(const std::string& path, Bytes& out, u32 off, u32 len) override;
    std::vector<std::string> list(const std::string& path) override;
    std::uint64_t room() override;
    bool create(const std::string& path) override;
    bool write(u32 at, const u8* data, size_t len) override;
    bool close() override;
    bool remove(const std::string& path) override;
    bool size(const std::string& path, u32& bytes) override;
    // As a place to find backups.
    bool ready();                                     // taken up if it was not yet
    static const char* name();                        // what libfat knows the card as, once it is ready
    std::vector<Entry> entries(const std::string& dir) override;
    bool size(const std::string& path, std::uint64_t& bytes) override;
    bool read(const std::string& path, std::uint64_t off, u32 len, Bytes& out) override;
    // Adds to the end of a text file, taking up the card first if need be; for the log.
    bool append(const std::string& path, const std::string& text);
    mutex_t lock = LWP_MUTEX_NULL;                    // held while the slot's driver is restarted

private:
    void unmount();
    bool mounted_ = false;
    volatile bool taken_out_ = false;                 // since it was mounted
    MountedFiles files_;
    void* file_ = nullptr;                            // the one being written
};

bool wii_card_decrypt(const u8 iv[16], Bytes& data);
// The same the other way, and what else putting a save on a card takes of the console.
bool wii_card_encrypt(const u8 iv[16], Bytes& data);
bool wii_sign(const u8 hash[20], u8 signature[60], u8 certificate[0x180]);
bool wii_device_cert(u8 certificate[0x180]);
bool wii_device_id(u32& id);
bool wii_identify_as_menu();

}  // namespace mnw
