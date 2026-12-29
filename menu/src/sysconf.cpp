#include "sysconf.h"

namespace mnw {

// "SCv0", the number of settings, where each begins, then each: its kind and the length of its name
// in one byte, the name, and the value, preceded by its length for the two kinds of array.
Sysconf::Sysconf(Nand& n) {
    if (!n.read("/shared2/sys/SYSCONF", file_)) return;
    const View d(file_);
    try {
        if (!d.tag(0, "SCv0")) return;
        const u32 count = d.r16(4);
        for (u32 i = 0; i < count; i++) {
            size_t p = d.r16(6 + i * 2);
            const u8 head = d.r8(p);
            const u32 kind = head >> 5, name_len = (head & 31) + 1;
            d.need(p + 1, name_len);
            const std::string name((const char*)d.p + p + 1, name_len);
            p += 1 + name_len;
            size_t len = 0;
            if (kind == 1) { len = (size_t)d.r16(p) + 1; p += 2; }
            else if (kind == 2) { len = (size_t)d.r8(p) + 1; p += 1; }
            else if (kind == 3 || kind == 7) len = 1;
            else if (kind == 4) len = 2;
            else if (kind == 5) len = 4;
            else if (kind == 6) len = 8;
            d.need(p, len);
            at_[name] = {p, len};
        }
    } catch (const Error&) { at_.clear(); }
}

View Sysconf::bytes(const std::string& name) const {
    auto f = at_.find(name);
    return f == at_.end() ? View() : View(file_.data() + f->second.first, f->second.second);
}

u32 Sysconf::number(const std::string& name, u32 otherwise) const {
    const View v = bytes(name);
    if (!v.n || v.n > 4) return otherwise;
    u32 x = 0;
    for (size_t i = 0; i < v.n; i++) x = x << 8 | v.p[i];
    return x;
}

std::string Sysconf::nickname() const {
    // Ten UTF-16 letters, then how many of them are used.
    const View v = bytes("IPL.NIK");
    std::string s;
    if (v.n < 22) return s;
    for (size_t i = 0; i < 10; i++) {
        const u32 c = (u32)v.p[i * 2] << 8 | v.p[i * 2 + 1];
        if (!c) break;
        put_utf8(s, c);
    }
    return s;
}

}  // namespace mnw
