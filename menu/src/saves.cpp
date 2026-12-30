#include "saves.h"

#include <algorithm>

#include "titles.h"

namespace mnw {

namespace {

constexpr u32 kHeader = 0xA0, kBanner = 0x6000, kIcon = 0x1200;
constexpr u32 kBlock = 128 * 1024;

// Titles whose code starts with a mark instead of a letter or digit are nothing but data.
bool data_only(u64 id) {
    const u32 c = (u32)(id >> 24) & 255;
    return c >= ' ' && c <= '~' && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9');
}
std::string title_dir(u64 id) { return fmt("/title/%08x/%08x", (unsigned)(id >> 32), (unsigned)id); }

bool parse(View d, Save& s) {
    if (d.n < kHeader + kBanner + kIcon || std::memcmp(d.p, "WIBN", 4)) return false;
    s.flags = d.r32(4);
    s.speed = d.r16(8);
    s.title = utf16be(d, 0x20, 64);
    s.sub = utf16be(d, 0x60, 64);
    s.banner.assign(d.p + kHeader, d.p + kHeader + kBanner);
    const size_t icons = std::min<size_t>((d.n - kHeader - kBanner) / kIcon, 8);
    s.icons.assign(d.p + kHeader + kBanner, d.p + kHeader + kBanner + icons * kIcon);
    return true;
}

}  // namespace

std::vector<u64> list_saves(Nand& n) {
    std::vector<u64> out;
    for (u32 type : {0x00010000u, 0x00010001u, 0x00010004u, 0x00010006u, 0x00010007u}) {
        const std::string dir = fmt("/title/%08x", (unsigned)type);
        for (const std::string& name : n.list(dir)) {
            if (name.size() != 8 || name.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
            const u64 id = (u64)type << 32 | (u32)std::strtoul(name.c_str(), nullptr, 16);
            u32 blocks = 0, inodes = 0;
            // A game or channel has save data once there is something in its data folder.
            if (data_only(id) || (n.usage(dir + "/" + name + "/data", blocks, inodes) && inodes > 1)) out.push_back(id);
        }
    }
    return out;
}

Save load_save(Nand& n, u64 id) {
    Save s;
    s.id = id;
    const std::string dir = title_dir(id);
    Bytes file;
    bool ok = false;
    if (data_only(id)) {                              // its banner is the title's first content, past a small header
        const std::string path = content_path(n, dir, 0);
        ok = !path.empty() && n.read(path, file, 0x40) && parse(View(file), s);
    } else {
        ok = n.read(dir + "/data/banner.bin", file) && parse(View(file), s);
    }
    s.broken = !ok;

    u32 blocks = 0, inodes = 0;
    if (n.usage(data_only(id) ? dir : dir + "/data", blocks, inodes)) {
        u64 bytes = (u64)blocks * 16 * 1024;
        Bytes meta;
        if (data_only(id) && n.read(fmt("/meta/%08x/%08x/title.met", (unsigned)(id >> 32), (unsigned)id), meta)) bytes += (meta.size() + 16383) / 16384 * 16384;
        s.blocks = (u32)((bytes + kBlock - 1) / kBlock);
    }

    // A game marks what must not leave the console with a flag, or with a folder of its own name.
    bool nocopy = false;
    if (!data_only(id))
        for (const std::string& f : n.list(dir + "/data")) if (f == "nocopy") nocopy = true;
    if (s.flags & 1) s.no_copy = s.no_move = true;
    else if (nocopy) {
        // With nothing but the banner beside the folder, nothing may be copied either.
        s.no_move = true;
        s.no_copy = n.list(dir + "/data").size() == 2;
    }
    return s;
}

int free_blocks(Nand& n) {
    static const char* const dirs[] = {"/meta", "/ticket", "/title/00010000", "/title/00010001", "/title/00010003",
                                       "/title/00010004", "/title/00010005", "/title/00010006", "/title/00010007", "/shared2/title"};
    u64 used = 0;
    bool any = false;
    for (const char* d : dirs) {
        u32 blocks = 0, inodes = 0;
        if (n.usage(d, blocks, inodes)) used += blocks, any = true;
    }
    if (!any) return -1;
    constexpr u64 kUser = 272 * 64;                   // 272 MB in blocks of 16 KB
    return used >= kUser ? 0 : (int)((kUser - used) / 8);
}

void IconClock::start(u16 sp, u32 flags) {
    speed = sp;
    tick = total = last = dir = 0;
    to_and_fro = flags & 0x10;
    for (int i = 0; i < 8; i++) {
        const int t = ((speed >> (i * 2)) & 3) * 4;
        if (!t) break;
        total += t;
        last = t;
    }
    if (speed & 3) dir = 1;
}

void IconClock::step() {
    tick += dir;
    if (dir && tick >= total) {
        if (to_and_fro) tick = total - last - 1, dir = -1;
        else tick = 0;
    }
    if (tick < 0) {
        tick = to_and_fro ? (speed & 3) * 4 : 0;
        dir = 1;
    }
}

int IconClock::frame() const {
    int sum = 0, i = 0;
    do {
        sum += ((speed >> (i * 2)) & 3) * 4;
        i++;
    } while (i < 8 && tick > sum);
    return i - 1;
}

}  // namespace mnw
