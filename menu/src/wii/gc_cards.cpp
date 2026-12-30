#include "gc_cards.h"

#include <gccore.h>
#include <malloc.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>

namespace mnw {

namespace {

constexpr u32 kSector = 0x2000;
u8 work[CARD_WORKAREA_SIZE] ATTRIBUTE_ALIGN(32);
static_assert(sizeof(card_direntry) == 64, "a card's directory entry");

// A file as the library wants one named to open or delete it.
card_dir named(int slot, const GcCards::Entry& file) {
    card_dir d;
    std::memset(&d, 0, sizeof d);
    d.chn = slot;
    std::memcpy(d.gamecode, file.data(), 4);
    std::memcpy(d.company, file.data() + 4, 2);
    std::memcpy(d.filename, file.data() + 8, CARD_FILENAMELEN);
    return d;
}

// A buffer as the card's hardware needs it.
struct Aligned {
    u8* p;
    explicit Aligned(size_t n) : p((u8*)memalign(32, n)) {}
    ~Aligned() { std::free(p); }
    Aligned(const Aligned&) = delete;
};

// The library only creates files for the game it has been told of; otherwise any game's.
void as_game(const char* code, const char* company) {
    CARD_SetGamecode(code);
    CARD_SetCompany(company);
}

}  // namespace

WiiGcCards::WiiGcCards() {
    LWP_MutexInit(&lock_, false);
    CARD_Init(nullptr, nullptr);
    as_game(nullptr, nullptr);
}

GcCards::State WiiGcCards::open(int slot) {
    close();
    LWP_MutexLock(lock_);
    held_ = true;
    slot_ = slot;
    s32 size = 0, sector = 0, r = CARD_ERROR_BUSY;
    for (int i = 0; i < 100 && r == CARD_ERROR_BUSY; i++) {     // a card just put in takes a moment
        r = CARD_ProbeEx(slot, &size, &sector);
        if (r == CARD_ERROR_BUSY) usleep(10000);
    }
    if (r == CARD_ERROR_NOCARD) return kNone;
    if (r != CARD_ERROR_READY || sector != (s32)kSector) return kUnusable;
    r = CARD_Mount(slot, work, nullptr);
    mounted_ = r == CARD_ERROR_READY || r == CARD_ERROR_BROKEN || r == CARD_ERROR_ENCODING;
    if (r == CARD_ERROR_READY) return kOk;
    if (r == CARD_ERROR_NOCARD) return kNone;
    return r == CARD_ERROR_BROKEN || r == CARD_ERROR_ENCODING ? kUnformatted : kUnusable;
}

void WiiGcCards::close() {
    if (mounted_) CARD_Unmount(slot_);
    mounted_ = false;
    slot_ = -1;
    if (held_) {
        held_ = false;
        LWP_MutexUnlock(lock_);
    }
}

bool WiiGcCards::files(std::vector<Entry>& out, u32& free_blocks) {
    out.clear();
    if (!mounted_) return false;
    card_dir dir;
    std::memset(&dir, 0, sizeof dir);
    for (s32 r = CARD_FindFirst(slot_, &dir, true); r != CARD_ERROR_NOFILE; r = CARD_FindNext(&dir)) {
        card_direntry entry;
        if (r != CARD_ERROR_READY || CARD_GetStatusEx(slot_, dir.fileno, &entry) != CARD_ERROR_READY) return false;
        Entry e;
        std::memcpy(e.data(), &entry, e.size());
        out.push_back(e);
    }
    u16 free = 0;
    if (CARD_GetFreeBlocks(slot_, &free) != CARD_ERROR_READY) return false;
    free_blocks = free;
    return true;
}

bool WiiGcCards::read(const Entry& file, u32 off, u32 len, Bytes& out) {
    if (!mounted_ || !len) return false;
    card_dir d = named(slot_, file);
    card_file f;
    if (CARD_OpenEntry(slot_, &d, &f) != CARD_ERROR_READY) return false;
    // Whole blocks only: the library sends the card to the start of the block, wherever in it the
    // read is to begin.
    const u32 from = off / kSector * kSector, to = (off + len + kSector - 1) / kSector * kSector;
    Aligned buffer(to - from);
    bool ok = buffer.p;
    for (u32 at = from; ok && at < to; at += kSector) ok = CARD_Read(&f, buffer.p + (at - from), kSector, at) == CARD_ERROR_READY;
    CARD_Close(&f);
    if (ok) out.assign(buffer.p + (off - from), buffer.p + (off - from) + len);
    return ok;
}

bool WiiGcCards::create(const Entry& file, const Bytes& data) {
    if (!mounted_ || data.empty() || data.size() % kSector) return false;
    char code[5] = {}, company[3] = {}, name[CARD_FILENAMELEN + 1] = {};
    std::memcpy(code, file.data(), 4);
    std::memcpy(company, file.data() + 4, 2);
    std::memcpy(name, file.data() + 8, CARD_FILENAMELEN);
    Aligned buffer(data.size());
    if (!buffer.p) return false;
    std::memcpy(buffer.p, data.data(), data.size());

    as_game(code, company);
    card_file f;
    bool ok = CARD_Create(slot_, name, data.size(), &f) == CARD_ERROR_READY;
    if (ok) {
        const s32 number = f.filenum;
        // A block at a time: one longer write reached only the first block (tried in Dolphin).
        for (u32 at = 0; ok && at < data.size(); at += kSector) ok = CARD_Write(&f, buffer.p + at, kSector, at) == CARD_ERROR_READY;
        CARD_Close(&f);
        // The entry as it is to be: the library keeps the blocks it gave the file.
        card_direntry entry;
        std::memcpy(&entry, file.data(), sizeof entry);
        ok = ok && CARD_SetStatusEx(slot_, number, &entry) == CARD_ERROR_READY;
        if (!ok) CARD_Delete(slot_, name);
    }
    as_game(nullptr, nullptr);
    return ok;
}

bool WiiGcCards::remove(const Entry& file) {
    if (!mounted_) return false;
    card_dir d = named(slot_, file);
    return CARD_DeleteEntry(slot_, &d) == CARD_ERROR_READY;
}

void WiiGcCards::poll(bool present[2]) {
    if (wait_-- > 0 || LWP_MutexTryLock(lock_)) return;
    wait_ = 30;
    for (int i = 0; i < 2; i++) present[i] = CARD_Probe(i) != 0;
    LWP_MutexUnlock(lock_);
}

}  // namespace mnw
