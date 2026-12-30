// AES-128 in CBC mode, decryption only (FIPS 197): what disc images and WAD files are read with.
#pragma once
#include "util.h"

namespace mnw {

class AesDecrypt {
public:
    explicit AesDecrypt(const u8 key[16]);
    // `len` bytes, a multiple of 16, in place. `iv` is the block before the first one.
    void cbc(const u8 iv[16], u8* data, size_t len) const;

private:
    void block(u8 s[16]) const;
    u8 rounds_[11][16];
};

}  // namespace mnw
