#include "cios.h"

#include <algorithm>

namespace mnw {

namespace {
// d2x describes itself at the start of its first content: 0x1EE7C105, 1, its version, the IOS it was
// made from, then its name and version as text.
bool describes_d2x(Nand& n, int slot, std::string* about) {
    Bytes tmd, head;
    if (!n.read(fmt("/title/00000001/%08x/content/title.tmd", slot), tmd) || tmd.size() < 0x208) return false;
    if (!n.read(fmt("/title/00000001/%08x/content/%08x.app", slot, (unsigned)View(tmd).r32(0x1E4)), head, 0, 0x30) || head.size() != 0x30) return false;
    const View h(head);
    if (h.r32(0) != 0x1EE7C105 || h.r32(4) != 1 || lower(h.str(0x10, 16)).compare(0, 3, "d2x")) return false;
    if (about) *about = fmt("d2x v%u %s, base IOS%u, slot %d", (unsigned)h.r32(8), h.str(0x20, 16).c_str(), (unsigned)h.r32(12), slot);
    return true;
}
}  // namespace

int find_cios(Nand& n, std::string* about) {
    std::vector<int> slots{249, 250, 251};
    for (int s = 200; s <= 248; s++) slots.push_back(s);
    std::vector<int> there;
    const std::vector<u64> titles = n.titles();
    for (const int s : slots)
        if (titles.empty() || std::find(titles.begin(), titles.end(), 0x0000000100000000ull | (u64)s) != titles.end()) there.push_back(s);
    for (const int s : there)
        if (describes_d2x(n, s, about)) return s;
    // Where the description cannot be read, the usual slots are taken at their word.
    for (const int s : there)
        if ((s == 249 || s == 250) && !titles.empty()) {
            if (about) *about = fmt("something in slot %d", s);
            return s;
        }
    return 0;
}

}  // namespace mnw
