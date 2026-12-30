#include "channel_notice.h"

#include <zlib.h>

#include "compress.h"
#include "parental.h"
#include "vff.h"

namespace mnw {

namespace {
bool news(u64 title) { return title >> 8 == 0x00010002484147ull; }          // HAG?
bool forecast(u64 title) { return title >> 8 == 0x00010002484146ull; }      // HAF?

u32 sum(const Bytes& b, size_t from, size_t to) { return (u32)crc32(0, b.data() + from, (uInt)(to - from)); }

// The channel's 32 bytes of settings, the last four the checksum of the rest.
bool settings(Nand& nand, const std::string& dir, Bytes& out) {
    return nand.read(dir + "noerase/savedata.dat", out) && out.size() == 32 && sum(out, 0, 28) == View(out).r32(28);
}

// A file WiiConnect24 downloaded into the channel's file system, unpacked.
bool download(Vff& box, const std::string& name, Bytes& out, size_t most) {
    Bytes packed;
    if (!box.read(name, packed) || packed.size() < 4 || packed[0] != 0x10) return false;
    try { decompress(View(packed), out); } catch (const std::exception&) { return false; }
    return out.size() <= most;
}

int news_notice(Nand& nand, u64 title, const std::string& dir, int language, u32 minutes) {
    Parental p;
    p.load(Sysconf(nand));
    if (p.on && (p.restrict & 8)) return 3;                                 // Parental Controls
    Bytes save;
    if (!settings(nand, dir, save) || std::memcmp(save.data(), "HAG0", 4)) return 0;     // the channel was never used
    if (!(Sysconf(nand).number("NET.WCFG", 0) & 1)) return 0;               // WiiConnect24 is off
    Bytes tasks;
    bool task = false;                                                      // ... or has nothing to fetch for it
    if (nand.read("/shared2/wc24/nwc24dl.bin", tasks) && tasks.size() >= 0x80 + 120 * 16 && !std::memcmp(tasks.data(), "WcDl", 4))
        for (int i = 0; i < 120; i++) task = task || View(tasks).r32(0x80 + i * 16) == (u32)title;
    if (!task) return 0;

    const View s(save);
    const int wanted = s.r32(4) == (u32)language ? (int)s.r32(8) : language;            // the news' language
    Vff box;
    if (!box.open(nand, dir + "wc24dl.vff")) return 1;
    const int hour = (int)(minutes / 60 % 24);
    for (int h : {hour, (hour + 23) % 24}) {                                // this hour's file, or the last one's
        Bytes b;
        if (!download(box, fmt("2.bin.%02d", h), b, 0x40000) || b.size() < 104) continue;
        const View d(b);
        if (b.size() > d.r32(4) || (d.r32(0) & 0xFFFFFF00) != 0x200 || minutes > d.r32(16) ||
            (std::int64_t)minutes - d.r32(20) > 12 * 60 || d.r8(44) != wanted) continue;
        return d.r32(96) ? -1 : 2;                                          // no headlines in it
    }
    return 1;
}

// Whether one of count records of so many bytes, from an offset, begins with the city.
bool listed(const Bytes& b, u32 city, size_t count_at, size_t stride) {
    const View d(b);
    const u64 count = d.r32(count_at), at = d.r32(count_at + 4);
    if (at + count * stride > b.size()) return false;
    for (u64 i = 0; i < count; i++) if (d.r32((size_t)(at + i * stride)) == city) return true;
    return false;
}

int forecast_notice(Nand& nand, u64 title, const std::string& dir, int language, u32 minutes) {
    Bytes save;
    if (!settings(nand, dir, save)) return 0;
    Vff box;
    if (!box.open(nand, dir + "wc24dl.vff")) return 0;
    Bytes all, now;                                                         // the forecast, and the weather of the moment
    auto whole = [](const Bytes& b, size_t least) { return b.size() >= least && View(b).r32(4) == b.size() && sum(b, 12, b.size()) == View(b).r32(8); };
    if (!download(box, "3.bin", all, 3 * 65536 + 8192) || !whole(all, 88) || !download(box, "4.bin", now, 20480) || !whole(now, 36)) return 0;

    // Out of date, or not in this language. The Japanese channel does not mind the second file's age.
    const bool japan = (title & 0xFF) == 'J';
    const View a(all), n(now);
    if ((a.r32(0) >> 16) || a.r32(16) < minutes || a.r8(24) != language) return 1;
    if ((n.r32(0) >> 16) || (!japan && n.r32(16) < minutes) || n.r8(24) != language || a.r32(28)) return 1;
    const u32 city = View(save).r32(8);
    if (!listed(all, city, 32, 128) || (!japan && !listed(now, city, 28, 24)) || !listed(all, city, 80, 24)) return 2;
    return -1;
}
}  // namespace

int channel_notice(Nand& nand, u64 title, int language, u32 minutes) {
    const std::string dir = fmt("/title/00010002/%08x/data/", (unsigned)title);
    if (news(title)) return news_notice(nand, title, dir, language, minutes);
    if (forecast(title)) return forecast_notice(nand, title, dir, language, minutes);
    return -1;
}

void show_notice(Picture& banner, u64 title, int text) {
    const char* const texts[] = {"textT0", "textT1", "textT2", "textT3"};
    const bool weather = forecast(title);
    for (int i = 0; i < (weather ? 3 : 4); i++) if (Pane* q = banner.layout.pane(texts[i])) q->show(i == text);
    if (weather) {
        if (Pane* q = banner.layout.pane("all")) q->show(true);
        if (Pane* q = banner.layout.pane("weather")) q->show(false);
    }
    banner.run_first_part();
}

}  // namespace mnw
