// Shared helpers: bounds-checked big-endian reads, string conversion, output sink.
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace mnw {

using u8 = std::uint8_t;
using s8 = std::int8_t;
using u16 = std::uint16_t;
using s16 = std::int16_t;
using u32 = std::uint32_t;
using s32 = std::int32_t;
using u64 = std::uint64_t;
using Bytes = std::vector<u8>;

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::string fmt(const char* f, ...) __attribute__((format(printf, 1, 2)));

// Non-owning view. Every read is bounds-checked and throws Error, so a corrupt
// file can only fail its own conversion, never crash the console.
struct View {
    const u8* p = nullptr;
    size_t n = 0;

    View() = default;
    View(const u8* d, size_t len) : p(d), n(len) {}
    View(const Bytes& b) : p(b.data()), n(b.size()) {}

    void need(size_t off, size_t len) const {
        if (off > n || len > n - off)
            throw Error(fmt("read of 0x%zx bytes at 0x%zx is past the end (0x%zx)", len, off, n));
    }
    u8 r8(size_t o) const { need(o, 1); return p[o]; }
    s8 rs8(size_t o) const { return (s8)r8(o); }
    u16 r16(size_t o) const { need(o, 2); return (u16)(p[o] << 8 | p[o + 1]); }
    s16 rs16(size_t o) const { return (s16)r16(o); }
    u32 r24(size_t o) const { need(o, 3); return (u32)p[o] << 16 | (u32)p[o + 1] << 8 | p[o + 2]; }
    u32 r32(size_t o) const { need(o, 4); return (u32)p[o] << 24 | (u32)p[o + 1] << 16 | (u32)p[o + 2] << 8 | p[o + 3]; }
    s32 rs32(size_t o) const { return (s32)r32(o); }
    u64 r64(size_t o) const { return (u64)r32(o) << 32 | r32(o + 4); }
    float rf(size_t o) const { u32 v = r32(o); float f; std::memcpy(&f, &v, 4); return f; }

    View sub(size_t off, size_t len) const { need(off, len); return View(p + off, len); }
    View from(size_t off) const { need(off, 0); return View(p + off, n - off); }
    bool tag(size_t off, const char* t) const {
        size_t l = std::strlen(t);
        return off <= n && l <= n - off && std::memcmp(p + off, t, l) == 0;
    }
    std::string str(size_t off, size_t max = (size_t)-1) const;   // NUL-terminated or max long
    std::string hex(size_t off, size_t len) const;
};

std::string utf16be(View v, size_t off, size_t bytes, bool stop_at_nul = true);
void put_utf8(std::string& s, u32 cp);
std::vector<u32> utf8_chars(const std::string& s);   // the other way: its characters
std::string safe_name(const std::string& s);       // make one path component FAT-safe
std::string lower(std::string s);
bool ends_with(const std::string& s, const char* suffix);

// SHA-1 of data that comes piece by piece.
class Sha1 {
public:
    void add(const u8* data, size_t len);
    void finish(u8 out[20]);                        // once
private:
    void block(const u8* b);
    u32 h_[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    u8 part_[64];
    u64 len_ = 0;
};
void sha1(const u8* data, size_t len, u8 out[20]);
void md5(const u8* data, size_t len, u8 out[16]);

// Writes files below a root directory, creating folders on demand.
class Sink {
public:
    explicit Sink(std::string root);
    void write(const std::string& rel, const void* data, size_t len);
    void write(const std::string& rel, const Bytes& b) { write(rel, b.data(), b.size()); }
    void write(const std::string& rel, const std::string& s) { write(rel, s.data(), s.size()); }
    FILE* open(const std::string& rel);             // caller fcloses; throws on failure
    const std::string& root() const { return root_; }
    size_t files = 0;
    u64 bytes = 0;
private:
    void mkdirs(const std::string& rel);
    std::string root_;
    std::set<std::string> made_;
};

}  // namespace mnw
