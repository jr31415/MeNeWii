#include "aes.h"

namespace mnw {

namespace {
u8 twice(u8 a) { return (u8)(a << 1 ^ (a & 0x80 ? 0x1B : 0)); }

// The substitution and its inverse, and each byte times 9, 11, 13 and 14, worked out once.
struct Tables {
    u8 sub[256], back[256], by[4][256];
    Tables() {
        // p runs through the powers of 3 and q through those of its inverse.
        u8 p = 1, q = 1;
        do {
            p = (u8)(p ^ twice(p));
            q ^= (u8)(q << 1);
            q ^= (u8)(q << 2);
            q ^= (u8)(q << 4);
            if (q & 0x80) q ^= 0x09;
            auto turn = [q](int n) { return (u8)(q << n | q >> (8 - n)); };
            sub[p] = (u8)(q ^ turn(1) ^ turn(2) ^ turn(3) ^ turn(4) ^ 0x63);
        } while (p != 1);
        sub[0] = 0x63;
        for (int i = 0; i < 256; i++) back[sub[i]] = (u8)i;
        for (int i = 0; i < 256; i++) {
            const u8 a = (u8)i, a2 = twice(a), a4 = twice(a2), a8 = twice(a4);
            by[0][i] = (u8)(a8 ^ a);
            by[1][i] = (u8)(a8 ^ a2 ^ a);
            by[2][i] = (u8)(a8 ^ a4 ^ a);
            by[3][i] = (u8)(a8 ^ a4 ^ a2);
        }
    }
};
const Tables& tables() { static const Tables t; return t; }
}  // namespace

AesDecrypt::AesDecrypt(const u8 key[16]) {
    const Tables& t = tables();
    std::memcpy(rounds_[0], key, 16);
    u8 round_constant = 1;
    for (int r = 1; r <= 10; r++) {
        const u8* last = rounds_[r - 1];
        u8* next = rounds_[r];
        for (int i = 0; i < 4; i++) next[i] = (u8)(last[i] ^ t.sub[last[12 + (i + 1) % 4]]);
        next[0] ^= round_constant;
        round_constant = twice(round_constant);
        for (int i = 4; i < 16; i++) next[i] = (u8)(last[i] ^ next[i - 4]);
    }
}

void AesDecrypt::block(u8 s[16]) const {
    const Tables& t = tables();
    for (int i = 0; i < 16; i++) s[i] ^= rounds_[10][i];
    for (int r = 9; r >= 0; r--) {
        u8 m[16];                                     // the rows turned back, and each byte looked up
        for (int i = 0; i < 16; i++) m[i] = t.back[s[(i + 16 - 4 * (i % 4)) % 16]];
        for (int i = 0; i < 16; i++) m[i] ^= rounds_[r][i];
        if (!r) { std::memcpy(s, m, 16); return; }
        for (int c = 0; c < 16; c += 4) {             // the columns mixed back
            const u8 a = m[c], b = m[c + 1], d = m[c + 2], e = m[c + 3];
            s[c] = (u8)(t.by[3][a] ^ t.by[1][b] ^ t.by[2][d] ^ t.by[0][e]);
            s[c + 1] = (u8)(t.by[0][a] ^ t.by[3][b] ^ t.by[1][d] ^ t.by[2][e]);
            s[c + 2] = (u8)(t.by[2][a] ^ t.by[0][b] ^ t.by[3][d] ^ t.by[1][e]);
            s[c + 3] = (u8)(t.by[1][a] ^ t.by[2][b] ^ t.by[0][d] ^ t.by[3][e]);
        }
    }
}

void AesDecrypt::cbc(const u8 iv[16], u8* data, size_t len) const {
    u8 before[16], this_one[16];
    std::memcpy(before, iv, 16);
    for (size_t at = 0; at + 16 <= len; at += 16) {
        std::memcpy(this_one, data + at, 16);
        block(data + at);
        for (int i = 0; i < 16; i++) data[at + i] ^= before[i];
        std::memcpy(before, this_one, 16);
    }
}

}  // namespace mnw
