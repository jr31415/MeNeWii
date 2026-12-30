// Desktop stand-in for the console's internal memory: a Dolphin "Wii" folder.
#pragma once
#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>

#include "platform.h"

namespace mnw {

struct DirNand : Nand {
    std::string root;
    explicit DirNand(std::string r) : root(std::move(r)) {}
    bool read(const std::string& p, Bytes& b, u32 off = 0, u32 len = 0xFFFFFFFF) override {
        struct stat st;
        std::string f = root + p;
        b.clear();
        if (stat(f.c_str(), &st) || !S_ISREG(st.st_mode)) return false;
        FILE* h = std::fopen(f.c_str(), "rb");
        if (!h) return false;
        u32 size = (u32)st.st_size, n = off >= size ? 0 : std::min(len, size - off);
        b.resize(n);
        std::fseek(h, off, SEEK_SET);
        bool ok = !n || std::fread(b.data(), 1, n, h) == n;
        std::fclose(h);
        return ok;
    }
    std::vector<std::string> list(const std::string& p) override {
        std::vector<std::string> v;
        if (DIR* d = opendir((root + p).c_str())) {
            while (dirent* e = readdir(d)) if (e->d_name[0] != '.') v.push_back(e->d_name);
            closedir(d);
        }
        std::sort(v.begin(), v.end());                // as Dolphin lists what it did not create itself
        return v;
    }
    bool size(const std::string& p, u32& bytes) override {
        struct stat st;
        if (stat((root + p).c_str(), &st) || !S_ISREG(st.st_mode)) return false;
        bytes = (u32)st.st_size;
        return true;
    }
    bool usage(const std::string& p, u32& blocks, u32& inodes) override {
        struct stat st;
        const std::string f = root + p;
        if (stat(f.c_str(), &st)) return false;
        inodes++;
        if (S_ISDIR(st.st_mode)) {
            for (const std::string& n : list(p)) usage(p + "/" + n, blocks, inodes);
        } else blocks += (u32)(((u64)st.st_size + 16383) / 16384);
        return true;
    }
};

}  // namespace mnw
