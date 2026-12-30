// The addresses are those of two builds of the menu, 4.3U and 4.3E, which are recognised by the
// whole program's checksum: any other is left alone, and there are no words. What the functions are
// and how the menu calls them is known from the wii-ipl decompilation (see README, Credits).
#include "menu_words.h"

#include <gccore.h>
#include <malloc.h>
#include <ogc/machine/processor.h>
#include <zlib.h>

#include <cstring>
#include <strings.h>

#include "../layout.h"
#include "../titles.h"

// What r2 and r13 hold while the menu's code runs: its own small data.
extern "C" u32 mnw_menu_r2, mnw_menu_r13;
u32 mnw_menu_r2, mnw_menu_r13;
extern "C" u32 mnw_menu_call(u32 fn, u32 a, u32 b, u32 c, u32 d);
asm(".text\n.align 2\n.globl mnw_menu_call\nmnw_menu_call:\n"
    "stwu 1,-32(1)\nmflr 0\nstw 0,36(1)\nstw 30,24(1)\nstw 31,28(1)\n"
    "mr 30,2\nmr 31,13\nmtctr 3\nmr 3,4\nmr 4,5\nmr 5,6\nmr 6,7\n"
    "lis 12,mnw_menu_r2@ha\nlwz 2,mnw_menu_r2@l(12)\nlis 12,mnw_menu_r13@ha\nlwz 13,mnw_menu_r13@l(12)\nbctrl\n"
    "mr 2,30\nmr 13,31\nlwz 30,24(1)\nlwz 31,28(1)\nlwz 0,36(1)\nmtlr 0\naddi 1,1,32\nblr\n");

namespace mnw {
namespace {

// Where the menu's program goes (it is one block), with a little room before it.
constexpr u32 kFloor = 0x8132FF00, kCeiling = 0x816E0000;
bool reserved = false;

struct Build {
    u32 crc;                                          // of the whole program
    u32 init, order, order_data, attach, detach, candidates, copy, reader, r2, r13;
};
const Build kBuilds[] = {
    {0x64dd466c, 0x8147C7C4, 0x8145F028, 0x8165F638, 0x8145F054, 0x8145F058, 0x8145F04C, 0x8145F050, 0x81433A50, 0x8169c400, 0x8169e040},   // 4.3U
    {0xd9b7e6e0, 0x8147C8C0, 0x8145F124, 0x8165F8F8, 0x8145F150, 0x8145F154, 0x8145F148, 0x8145F14C, 0x81433B4C, 0x8169e2a0, 0x8169fee0}};  // 4.3E

struct Entry { u8 language; const u8* table; };
struct Param {                                        // eZiText's question and answer
    u8 language, getMode, subLanguage, context, getOptions;
    u16* elements; u8 elementCount;
    u16* currentWord; u8 wordCharCount;
    u16* candidates; u8 maxCandidates; u16 firstCandidate; u8 wordCandidates;
    u8 count, letters; u8* scratch;
};

struct Language { u8 code; const char* name; };
const Language kLanguages[] = {{kZiEnglishUS, "ENAM"}, {kZiEnglishUK, "ENUK"}, {kZiFrench, "FREU"}, {kZiGerman, "DE"}, {kZiItalian, "IT"},
                               {kZiSpanish, "ESEU"}, {kZiSpanishUS, "ESSA"}, {kZiFrenchUS, "FRCA"}, {kZiDutch, "NL"}, {1, "ZH"}, {0, ""}};
constexpr int kCount = sizeof(kLanguages) / sizeof(*kLanguages);
constexpr int kMost = 40;                             // words asked for at once, as the menu does
constexpr size_t kWork = 0x4000;                      // the engine asks for under 7 KB

class WiiWords : public Words {
public:
    explicit WiiWords(Nand& n) : nand_(n) {}

    bool possible() override {
        if (!reserved || failed_) return false;
        Bytes head;
        if (!nand_.read("/title/00000001/00000002/content/title.tmd", head, 0x1DC, 2) || head.size() != 2) return false;
        const u32 version = View(head).r16(0);
        europe_ = version == 514;
        return version == 513 || version == 514;
    }

    bool ready() override {
        if (build_ || failed_) return build_ != nullptr;
        if (!possible()) return false;
        failed_ = true;                               // unless all of this works
        if (!load_dictionaries() || !load_program()) return false;
        failed_ = false;
        return true;
    }

    std::vector<std::u32string> offer(int language, const std::u32string& typed) override {
        std::vector<std::u32string> out;
        if (!ready() || typed.empty() || typed.size() > 63 || !choose(language = present(language))) return out;
        std::memset(elements_, 0, sizeof(elements_));
        for (size_t i = 0; i < typed.size(); i++) elements_[i] = (u16)typed[i];
        Param p = {};
        p.language = (u8)language;
        p.subLanguage = 7;
        p.context = 1;
        p.getOptions = 0x81;
        p.elements = elements_;
        p.elementCount = (u8)typed.size();
        p.candidates = candidates_;
        p.maxCandidates = kMost;
        u32 n = call(build_->candidates, (u32)&p, (u32)work_) & 0xFF;
        for (u32 i = 0; i < n && i < kMost; i++) {
            u16 word[64] = {};
            call(build_->copy, (u32)word, (u32)&p, i, (u32)work_);
            std::u32string s;
            for (int k = 0; k < 63 && word[k]; k++) s += word[k];
            if (!s.empty()) out.push_back(std::move(s));
        }
        return out;
    }

private:
    // An archive of dictionaries the menu shares with the channels, inside another: the region's own.
    struct Box {
        u8* data = nullptr;                           // kept for good: the engine reads it where it is
        std::unique_ptr<Archive> files;
        const u8* find(const std::string& name, u32& len) const {
            for (const Archive::File& f : files->files)
                if (f.name.size() >= name.size() && !strcasecmp(f.name.c_str() + f.name.size() - name.size(), name.c_str())) { len = f.len; return data + f.off; }
            return nullptr;
        }
    };

    bool open(const std::string& name, Box& box) {
        const Bytes b = load_shared_file(nand_, name + (europe_ ? "EU.arc" : "NA.arc"));
        if (b.empty() || !(box.data = (u8*)memalign(32, b.size()))) return false;
        std::memcpy(box.data, b.data(), b.size());
        try { box.files.reset(new Archive(View(box.data, b.size()))); } catch (const Error&) { return false; }
        return true;
    }

    bool load_dictionaries() {
        if (!open("eZTSystem", system_box_) || !open("eZTNintendo", oem_box_)) return false;
        const u8* any = nullptr;
        for (int i = 0; i < kCount - 1; i++) {
            u32 len = 0;
            system_[i] = system_box_.find(std::string("eZTSystem") + kLanguages[i].name + ".zsd", len);
            if (system_[i] && !any) any = system_[i];
        }
        if (!any) return false;
        for (int i = 0; i < kCount; i++) table_[i] = {kLanguages[i].code, i < kCount - 1 && system_[i] ? system_[i] : any};
        return true;
    }

    bool load_program() {
        const Build* found = nullptr;
        search_menu_programs(nand_, [&](const Bytes& dol) {
            const u32 sum = (u32)crc32(0, dol.data(), dol.size());
            for (const Build& b : kBuilds) {
                if (b.crc != sum) continue;
                const View v(dol);
                for (int i = 0; i < 18; i++) {
                    const u32 off = v.r32(i * 4), addr = v.r32(72 + i * 4), len = v.r32(144 + i * 4);
                    if (!len || addr < 0x81000000) continue;                 // the start-up stub at the bottom is not wanted
                    if (addr < kFloor || addr + len > kCeiling || off + len > dol.size()) return false;
                    std::memcpy((void*)addr, dol.data() + off, len);
                    DCFlushRange((void*)addr, len);
                    ICInvalidateRange((void*)addr, len);
                }
                found = &b;
                return true;
            }
            return false;
        });
        if (!found) return false;
        mnw_menu_r2 = found->r2;
        mnw_menu_r13 = found->r13;
        work_ = (u8*)memalign(32, kWork);
        if (!work_) return false;
        std::memset(work_, 0, kWork);
        build_ = found;
        if (!call(found->init, (u32)table_, (u32)work_)) { build_ = nullptr; return false; }
        call(found->order, found->order_data, 10, (u32)work_);
        return true;
    }

    int slot(int language) const {
        for (int i = 0; i < kCount - 1; i++) if (kLanguages[i].code == language && system_[i]) return i;
        return -1;
    }

    // A console set to another region than its menu gets the same language as the menu has it.
    int present(int language) const {
        const int pairs[][2] = {{kZiEnglishUS, kZiEnglishUK}, {kZiFrenchUS, kZiFrench}, {kZiSpanishUS, kZiSpanish}};
        for (const auto& pair : pairs)
            for (int i = 0; i < 2; i++)
                if (language == pair[i] && slot(language) < 0) return pair[1 - i];
        return language;
    }

    // The console maker's own words ("Mii" and the like) go with the language.
    bool choose(int language) {
        if (language == language_) return true;
        const int at = slot(language);
        if (at < 0) return false;
        if (oem_id_) call(build_->detach, oem_id_, (u32)work_);
        oem_id_ = 0;
        u32 len = 0;
        const u8* list = oem_box_.find(std::string("eZTNintendo") + kLanguages[at].name + ".znd", len);
        if (list && len >= 4)                          // the menu's own reader of such a list; its count of words first
            oem_id_ = call(build_->attach, build_->reader, *(const u32*)list & 0xFFFF, (u32)list, (u32)work_) & 0xFF;
        language_ = language;
        return true;
    }

    // The engine runs with the menu's small-data pointers in place of ours, so nothing of ours may
    // run while it does: interrupts are held off. It takes a few milliseconds at most.
    static u32 call(u32 fn, u32 a = 0, u32 b = 0, u32 c = 0, u32 d = 0) {
        volatile float touch = 1;                     // the floating point unit is taken on now, not in there
        touch = touch * 1;
        u32 level;
        _CPU_ISR_Disable(level);
        const u32 r = mnw_menu_call(fn, a, b, c, d);
        _CPU_ISR_Restore(level);
        return r;
    }

    Nand& nand_;
    const Build* build_ = nullptr;
    bool failed_ = false;
    u8* work_ = nullptr;
    Entry table_[kCount] = {};
    Box system_box_, oem_box_;
    const u8* system_[kCount] = {};
    bool europe_ = false;
    u32 oem_id_ = 0;
    int language_ = -1;
    u16 elements_[64] = {}, candidates_[1024] = {};
};

}  // namespace

void reserve_words_memory() {
    if ((u32)SYS_GetArena1Hi() < kCeiling) return;    // something else is up there already
    SYS_SetArena1Hi((void*)kFloor);
    reserved = true;
}

std::unique_ptr<Words> make_wii_words(Nand& n) { return std::unique_ptr<Words>(new WiiWords(n)); }

}  // namespace mnw
