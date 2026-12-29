#include "board_store.h"

#include <algorithm>

namespace mnw {

namespace {
const char* const kFile = "/title/00000001/00000002/data/cdb.vff";
constexpr u32 kHeader = 0x400, kRecord = 0x148;       // a file's own header, then the message's
constexpr u32 kText = 16 * 1024;                      // no title or body is longer; what is attached follows them
}  // namespace

bool BoardStore::open(Nand& nand) { return open_ = vff_.open(nand, kFile); }

// A message lies in folders by when it came: year/month (from 0)/day/hour/minute/who/kind.
std::vector<std::string> BoardStore::records(int year, int month, int mday) {
    std::vector<std::string> out;
    const std::string day = fmt("%04d/%02d/%02d", year, month - 1, mday);
    for (const Vff::Entry& hour : vff_.list(day))
        for (const Vff::Entry& minute : vff_.list(day + "/" + hour.name)) {
            const std::string at = day + "/" + hour.name + "/" + minute.name;
            for (const Vff::Entry& who : vff_.list(at))
                for (const Vff::Entry& f : vff_.list(at + "/" + who.name + "/txt"))
                    if (!f.folder) out.push_back(at + "/" + who.name + "/txt/" + f.name);
        }
    return out;
}

bool BoardStore::read(const std::string& path, Letter& out) {
    Bytes b;
    if (!vff_.read(path, b, 0, kHeader + kRecord + kText)) return false;
    try {
        const View v(b);
        if (!v.tag(0, "CDBFILE") || !v.tag(kHeader, "RI_5")) return false;
        const View m = v.from(kHeader);
        out.path = path;
        out.x = m.rf(0x04);
        out.y = m.rf(0x08);
        out.kind = m.r32(0x0C);
        out.sent = (u32)(m.r64(0x10) / 60750000);     // in ticks of the console's clock
        out.sender = m.str(0x18, 0x100);
        const u32 title = m.r32(0x11C), body = m.r32(0x120);
        if (title < m.n) out.title = utf16be(m, title, m.n - title);
        if (body < m.n) out.body = utf16be(m, body, m.n - body);
        // A position that is no number, or far off the board, would be drawn nowhere.
        if (!(out.x > -1000 && out.x < 1000)) out.x = 0;
        if (!(out.y > -1000 && out.y < 1000)) out.y = 0;
    } catch (const Error&) { return false; }
    return true;
}

std::vector<Letter> BoardStore::day(int year, int month, int mday) {
    std::vector<Letter> out;
    if (!open_) return out;
    for (const std::string& path : records(year, month, mday)) {
        Letter l;
        if (read(path, l)) out.push_back(std::move(l));
    }
    std::stable_sort(out.begin(), out.end(), [](const Letter& a, const Letter& b) { return a.sent < b.sent; });
    return out;
}

bool BoardStore::any(int year, int month, int mday) { return open_ && !records(year, month, mday).empty(); }

}  // namespace mnw
