#include <cmath>
#include "util.h"

#include <cerrno>
#include <sys/stat.h>

namespace mnw {

std::string fmt(const char* f, ...) {
    char buf[1024];
    va_list a;
    va_start(a, f);
    vsnprintf(buf, sizeof buf, f, a);
    va_end(a);
    return buf;
}

std::string View::str(size_t off, size_t max) const {
    need(off, 0);
    std::string s;
    for (size_t i = off; i < n && s.size() < max && p[i]; i++) s += (char)p[i];
    return s;
}

std::string View::hex(size_t off, size_t len) const {
    need(off, len);
    static const char d[] = "0123456789abcdef";
    std::string s;
    s.reserve(len * 2);
    for (size_t i = 0; i < len; i++) {
        s += d[p[off + i] >> 4];
        s += d[p[off + i] & 15];
    }
    return s;
}

void put_utf8(std::string& s, u32 c) {
    if (c < 0x80) s += (char)c;
    else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
    else { s += (char)(0xF0 | c >> 18); s += (char)(0x80 | (c >> 12 & 63)); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
}

std::vector<u32> utf8_chars(const std::string& s) {
    std::vector<u32> out;
    for (size_t i = 0; i < s.size();) {
        const u8 c = (u8)s[i];
        const int n = c < 0x80 ? 1 : c >> 5 == 6 ? 2 : c >> 4 == 14 ? 3 : 4;
        u32 v = n == 1 ? c : c & (0x7F >> n);
        for (int k = 1; k < n && i + k < s.size(); k++) v = v << 6 | ((u8)s[i + k] & 0x3F);
        out.push_back(v);
        i += n;
    }
    return out;
}

std::string utf16be(View v, size_t off, size_t bytes, bool stop) {
    std::string s;
    for (size_t i = 0; i + 1 < bytes; i += 2) {
        u32 c = v.r16(off + i);
        if (!c && stop) break;
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < bytes) {
            u32 lo = v.r16(off + i + 2);
            if (lo >= 0xDC00 && lo < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00); i += 2; }
        }
        if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        put_utf8(s, c);
    }
    return s;
}

// Characters FAT cannot store (and any non-ASCII byte, e.g. Shift-JIS) become %XX, so that
// different names always stay different.
std::string safe_name(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = s[i];
        bool bad = c < 0x20 || c > 0x7E || std::strchr("\\/:*?\"<>|%", c) || (i + 1 == s.size() && (c == '.' || c == ' '));
        if (bad) o += fmt("%%%02X", c); else o += (char)c;
    }
    return o.empty() ? "_" : o;
}

std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}

bool ends_with(const std::string& s, const char* x) {
    size_t l = std::strlen(x);
    return s.size() >= l && s.compare(s.size() - l, l, x) == 0;
}

void md5(const u8* data, size_t len, u8 out[16]) {
    static const u8 kShift[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
    u32 k[64], h[4] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476};
    for (int i = 0; i < 64; i++) k[i] = (u32)std::floor(std::fabs(std::sin((double)(i + 1))) * 4294967296.0);
    // The message, a set bit, noughts, and its length in bits: a whole number of 64-byte blocks.
    std::vector<u8> m(data, data + len);
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 0; i < 8; i++) m.push_back((u8)((std::uint64_t)len * 8 >> (8 * i)));
    for (size_t at = 0; at < m.size(); at += 64) {
        u32 w[16];
        for (int i = 0; i < 16; i++) w[i] = (u32)m[at + i * 4] | (u32)m[at + i * 4 + 1] << 8 | (u32)m[at + i * 4 + 2] << 16 | (u32)m[at + i * 4 + 3] << 24;
        u32 a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 64; i++) {
            const int round = i / 16, s = kShift[round * 4 + i % 4];
            const u32 f = round == 0 ? (b & c) | (~b & d) : round == 1 ? (d & b) | (~d & c) : round == 2 ? b ^ c ^ d : c ^ (b | ~d);
            const int g = round == 0 ? i : round == 1 ? (5 * i + 1) % 16 : round == 2 ? (3 * i + 5) % 16 : (7 * i) % 16;
            const u32 x = a + f + k[i] + w[g];
            a = d; d = c; c = b; b += x << s | x >> (32 - s);
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    }
    for (int i = 0; i < 16; i++) out[i] = (u8)(h[i / 4] >> (8 * (i % 4)));
}

void Sha1::block(const u8* b) {
    auto rol = [](u32 v, int n) { return v << n | v >> (32 - n); };
    u32 w[80];
    for (int i = 0; i < 16; i++) w[i] = (u32)b[i * 4] << 24 | (u32)b[i * 4 + 1] << 16 | (u32)b[i * 4 + 2] << 8 | b[i * 4 + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    u32 a = h_[0], c1 = h_[1], c = h_[2], d = h_[3], e = h_[4];
    for (int i = 0; i < 80; i++) {
        u32 f, k;
        if (i < 20) { f = (c1 & c) | (~c1 & d); k = 0x5A827999; }
        else if (i < 40) { f = c1 ^ c ^ d; k = 0x6ED9EBA1; }
        else if (i < 60) { f = (c1 & c) | (c1 & d) | (c & d); k = 0x8F1BBCDC; }
        else { f = c1 ^ c ^ d; k = 0xCA62C1D6; }
        u32 t = rol(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol(c1, 30); c1 = a; a = t;
    }
    h_[0] += a; h_[1] += c1; h_[2] += c; h_[3] += d; h_[4] += e;
}

void Sha1::add(const u8* data, size_t len) {
    const size_t had = (size_t)(len_ & 63);
    len_ += len;
    if (had) {
        const size_t n = len < 64 - had ? len : 64 - had;
        std::memcpy(part_ + had, data, n);
        data += n; len -= n;
        if (had + n < 64) return;
        block(part_);
    }
    for (; len >= 64; data += 64, len -= 64) block(data);
    if (len) std::memcpy(part_, data, len);
}

void Sha1::finish(u8 out[20]) {
    const u64 bits = len_ * 8;
    const size_t r = (size_t)(len_ & 63);
    u8 tail[128] = {0};
    if (r) std::memcpy(tail, part_, r);
    tail[r] = 0x80;
    const size_t tl = r < 56 ? 64 : 128;
    for (int k = 0; k < 8; k++) tail[tl - 1 - k] = (u8)(bits >> (8 * k));
    for (size_t k = 0; k < tl; k += 64) block(tail + k);
    for (int k = 0; k < 20; k++) out[k] = (u8)(h_[k / 4] >> (24 - 8 * (k % 4)));
}

void sha1(const u8* data, size_t len, u8 out[20]) {
    Sha1 s;
    s.add(data, len);
    s.finish(out);
}

Sink::Sink(std::string root) : root_(std::move(root)) {
    while (root_.size() > 1 && root_.back() == '/') root_.pop_back();
    mkdir(root_.c_str(), 0777);
}

void Sink::mkdirs(const std::string& rel) {
    for (size_t i = rel.find('/'); i != std::string::npos; i = rel.find('/', i + 1)) {
        std::string d = rel.substr(0, i);
        if (!made_.insert(d).second) continue;
        std::string full = root_ + "/" + d;
        if (mkdir(full.c_str(), 0777) != 0 && errno != EEXIST)
            throw Error("cannot create folder " + full);
    }
}

FILE* Sink::open(const std::string& rel) {
    mkdirs(rel);
    std::string full = root_ + "/" + rel;
    FILE* f = std::fopen(full.c_str(), "wb");
    if (!f) throw Error("cannot create " + full);
    files++;
    return f;
}

void Sink::write(const std::string& rel, const void* data, size_t len) {
    FILE* f = open(rel);
    size_t done = len ? std::fwrite(data, 1, len, f) : 0;
    int rc = std::fclose(f);
    if (done != len || rc != 0) throw Error("write failed (card full?): " + rel);
    bytes += len;
}

}  // namespace mnw
