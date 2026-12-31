#include "disc.h"

#include <malloc.h>
#include <strings.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <new>

#include "backups.h"
#include "di.h"
#include "dumps.h"
#include "report.h"
#include "volumes.h"

namespace mnw {

namespace {
di::Drive drive;                                      // the drive writes into these itself
alignas(32) u8 head[0x2000];
alignas(32) u8 tmd_bytes[di::kTmdBytes];

struct Aligned {
    u8* p;
    explicit Aligned(u32 n) : p((u8*)memalign(32, n)) {
        if (!p) throw std::bad_alloc();
        std::memset(p, 0, n);
    }
    ~Aligned() { std::free(p); }
};
}  // namespace

DiscDrive::DiscDrive(int region, bool raw) : region_(region), raw_(raw) {
    LWP_MutexInit(&lock_, false);
    LWP_CreateThread(&thread_, [](void* p) -> void* { ((DiscDrive*)p)->watch(); return nullptr; }, this, nullptr, 32 * 1024, 40);
}

DiscDrive::~DiscDrive() {
    quit_ = true;
    if (thread_ != LWP_THREAD_NULL) LWP_JoinThread(thread_, nullptr);
    LWP_MutexDestroy(lock_);
}

bool DiscDrive::poll(DiscInfo& out) {
    LWP_MutexLock(lock_);
    const bool changed = version_ != seen_;
    if (changed) out = info_;
    seen_ = version_;
    LWP_MutexUnlock(lock_);
    return changed;
}

void DiscDrive::hold(bool on) {
    hold_ = on;
    while (on && !held_ && !quit_ && thread_ != LWP_THREAD_NULL) usleep(10000);
}

bool DiscDrive::restart() {
    alignas(32) static u8 id[32];
    return drive.reset() && drive.read_id(id);
}

void DiscDrive::publish(const DiscInfo& d) {
    LWP_MutexLock(lock_);
    info_ = d;
    version_++;
    LWP_MutexUnlock(lock_);
}

void DiscDrive::watch() {
    DiscInfo d;
    if (!drive.open()) { held_ = true; return; }      // the Disc Channel then stays empty
    for (bool inside = false; !quit_;) {
        held_ = hold_;
        if (held_) { usleep(50000); continue; }
        const bool now = drive.disc_inside();
        if (now != inside) {
            inside = now;
            d = DiscInfo();
            if (now) {
                d.state = DiscInfo::kReading;
                publish(d);
                try { d = read_disc(); }
                catch (const std::bad_alloc&) { d.state = DiscInfo::kUnreadable; }
                if (!drive.disc_inside()) continue;   // taken out meanwhile: the next look says so
                if (d.state == DiscInfo::kUnreadable) drive.stop_motor();
            }
            publish(d);
        }
        for (int i = 0; i < 5 && !quit_; i++) usleep(50000);
    }
    if (stop_) drive.stop_motor();                    // or the disc spins on while the console is off
    drive.close();
}

DiscInfo DiscDrive::read_disc() {
    DiscInfo d;
    d.state = DiscInfo::kUnreadable;
    bool got = false;
    for (int tries = 0; tries < 3 && !got && !quit_; tries++) {
        if (tries) usleep(300000);
        got = drive.reset() && drive.read_id(head);
    }
    if (!got) return d;
    d.id.assign((const char*)head, 6);
    d.number = head[6];
    d.version = head[7];
    if (di::word(head + 0x1C) == di::kGameCubeMagic) {
        drive.no_audio_streaming();
        if (!drive.read_plain(head, 0x2000, 0x440)) return d;
        const int region = (int)di::word(head + 0x18);             // 0 Japan, 1 America, 2 Europe
        if (region != (region_ == 4 ? 0 : region_)) return d;
        d.region = region;
        d.state = DiscInfo::kGameCube;
        return d;
    }
    if (di::word(head + 0x18) != di::kWiiMagic) return d;
    // As the Wii Menu does: the region block first, and nothing more of another region's disc.
    if (!drive.read_plain(head, 0x2000, 0x4E000) || di::word(head + 0x1FFC) != di::kDiscMark) return d;
    d.region = (int)di::word(head);
    if (d.region != region_) return d;
    std::memcpy(d.ratings.data(), head + 0x10, d.ratings.size());
    const u64 partition = drive.game_partition(head);
    if (!partition) return d;
    // IOS opening the partition takes hardware access away: only where the banner cannot be had without.
    d.banner = read_banner_raw();
    if (!d.banner) {
        if (!drive.open_partition(partition, tmd_bytes)) return d;
        d.banner = read_banner();
        drive.close_partition();
    }
    if (d.banner) d.state = DiscInfo::kWii;
    return d;
}

std::shared_ptr<const Bytes> DiscDrive::read_banner_raw() {
    u8 key[16];
    if (!raw_ || *(volatile u32*)0xCD800064 != 0xFFFFFFFF || !wii_common_key(key)) return nullptr;
    std::unique_ptr<RawDisc> disc;
    std::shared_ptr<const Bytes> banner;
    std::string wrong;
    // First with the drive as IOS has just left it, which is not heard; failing that, reset, as a copy is.
    for (bool as_it_is : {true, false}) {
        disc = RawDisc::make(3, 10, as_it_is);
        try { banner = std::make_shared<const Bytes>(drive_banner(*disc, key)); }
        catch (const std::exception& e) { wrong = e.what(); }
        if (banner || disc->used()) break;            // read, or already tried with a reset
    }
    if (!banner) {
        report("disc: the banner would not read past IOS (%s %s); IOS reads it instead", wrong.c_str(), disc->trouble().c_str());
        raw_ = false;                                 // not tried again: the drive is left to IOS
    }
    if (disc->used()) {
        report("disc: the drive had to be reset for the banner");
        if (!restart()) report("disc: IOS did not take the drive up again");
    }
    return banner;
}

// The file opening.bnr in the partition's root. Places and sizes on a Wii disc are in words.
std::shared_ptr<const Bytes> DiscDrive::read_banner() {
    if (!drive.read(head, 32, 0x420)) return nullptr;              // where the file table is, and its size
    const u64 table_at = (u64)di::word(head + 4) << 2, table_len = (u64)di::word(head + 8) << 2;
    if (table_len < 12 || table_len > 4 << 20) return nullptr;
    Aligned table(di::round32((u32)table_len) + 32);
    if (!drive.read(table.p, di::round32((u32)table_len), table_at)) return nullptr;
    const u32 count = di::word(table.p + 8), names = count * 12;   // the root says how many entries there are
    if (!count || count > table_len / 12) return nullptr;
    for (u32 i = 1; i < count;) {
        const u8* e = table.p + 12 * i;
        const u32 name = di::word(e) & 0xFFFFFF, from = di::word(e + 4), len = di::word(e + 8);
        if (e[0]) {                                                // a folder: len is where it ends
            if (len <= i) break;
            i = len;
            continue;
        }
        i++;
        if (names + name >= table_len || strcasecmp((const char*)table.p + names + name, "opening.bnr")) continue;
        if (!len || len > 12 << 20) break;
        Aligned data(di::round32(len));
        if (!drive.read(data.p, di::round32(len), (u64)from << 2)) break;
        return std::make_shared<Bytes>(data.p, data.p + len);
    }
    return nullptr;
}

}  // namespace mnw
