// Minimal streaming JSON writer.
#pragma once
#include <cmath>
#include "util.h"

namespace mnw {

class Json {
public:
    std::string s;

    Json& obj() { return open('{'); }
    Json& arr(bool inline_ = false) { return open('[', inline_); }
    Json& end() {
        Lvl l = st_.back();
        st_.pop_back();
        if (l.any && !l.inl) nl();
        s += l.c == '{' ? '}' : ']';
        return *this;
    }
    size_t depth() const { return st_.size(); }
    void close_to(size_t n) { while (st_.size() > n) end(); }   // recover after an exception
    Json& key(const char* k) { sep(); quote(k); s += ": "; keyed_ = true; return *this; }
    Json& key(const std::string& k) { return key(k.c_str()); }

    Json& v(const std::string& x) { sep(); quote(x); return *this; }
    Json& v(const char* x) { return v(std::string(x)); }
    Json& v(bool x) { sep(); s += x ? "true" : "false"; return *this; }
    Json& v(int x) { return raw(fmt("%d", x)); }
    Json& v(long x) { return raw(fmt("%ld", x)); }
    Json& v(unsigned x) { return raw(fmt("%u", x)); }
    Json& v(unsigned long x) { return raw(fmt("%lu", x)); }
    Json& v(unsigned long long x) { return raw(fmt("%llu", x)); }
    Json& v(float x) { return num(x, 9); }
    Json& v(double x) { return num(x, 12); }
    Json& null() { return raw("null"); }
    Json& raw(const std::string& t) { sep(); s += t; return *this; }

    template <class T> Json& kv(const char* k, const T& x) { return key(k).v(x); }
    Json& floats(const char* k, View d, size_t off, int n) {
        key(k).arr(true);
        for (int i = 0; i < n; i++) v(d.rf(off + 4 * i));
        return end();
    }
    Json& bytes(const char* k, View d, size_t off, int n) {
        key(k).arr(true);
        for (int i = 0; i < n; i++) v((int)d.r8(off + i));
        return end();
    }

private:
    struct Lvl { char c; bool any; bool inl; };
    std::vector<Lvl> st_;
    bool keyed_ = false;

    Json& open(char c, bool inl = false) {
        sep();
        s += c;
        if (!st_.empty() && st_.back().inl) inl = true;
        st_.push_back({c, false, inl});
        return *this;
    }
    Json& num(double x, int prec) {
        if (!std::isfinite(x)) return null();
        return raw(fmt("%.*g", prec, x));
    }
    void nl() { s += '\n'; s.append(st_.size(), ' '); }
    void sep() {
        if (keyed_) { keyed_ = false; return; }
        if (st_.empty()) return;
        Lvl& l = st_.back();
        if (l.any) s += l.inl ? ", " : ",";
        l.any = true;
        if (!l.inl) nl();
    }
    // Input is UTF-8; stray bytes (e.g. Shift-JIS names) are kept as \u00XX.
    void quote(const std::string& x) {
        s += '"';
        for (size_t i = 0; i < x.size(); i++) {
            unsigned char c = x[i];
            if (c == '"' || c == '\\') { s += '\\'; s += (char)c; }
            else if (c == '\n') s += "\\n";
            else if (c < 0x20) s += fmt("\\u%04x", c);
            else if (c < 0x80) s += (char)c;
            else {
                int n = c >= 0xF0 && c < 0xF5 ? 3 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : -1;
                bool ok = n > 0 && i + n < x.size();
                for (int k = 1; ok && k <= n; k++) ok = ((unsigned char)x[i + k] & 0xC0) == 0x80;
                if (ok) { s.append(x, i, n + 1); i += n; }
                else s += fmt("\\u%04x", c);
            }
        }
        s += '"';
    }
};

}  // namespace mnw
