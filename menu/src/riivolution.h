// Riivolution's mods for a disc: the XML files on the card, those meant for this disc, their options
// put together and chosen as Riivolution does it, the choices kept where Riivolution reads them, and
// the chosen patches made into the order MeNeWii's own patcher takes (boot/patch.h). What the files
// mean was learned from the source of Riivolution's launcher, by AerialX and others
// (github.com/AerialX/rawksd); none of it is used here.
#pragma once
#include <functional>
#include <map>

#include "boot/patch.h"
#include "platform.h"

namespace mnw {
namespace riiv {

// The changes a <patch> asks for. Paths as written: {$...} and the root are applied when it is used.
struct FileChange {
    std::string disc, external;
    bool resize = true, create = false;
    u32 offset = 0, file_offset = 0, length = 0;      // length 0: the rest of the card's file
};
struct FolderChange {
    std::string disc, external;                       // disc "": each file replaces the one of its name
    bool resize = true, create = false, recursive = true;
    u32 length = 0;
};
struct MemoryChange {
    u32 address = 0, align = 0;
    bool search = false, ocarina = false;
    std::string value_file;
    Bytes value, original;
};
struct Patch {
    std::string root;                                 // where its relative paths begin, on the card
    std::vector<FileChange> files;
    std::vector<FolderChange> folders;
    std::vector<MemoryChange> memory;
    bool saves = false;                               // it keeps save data of its own
};
using Params = std::map<std::string, std::string>;
// One patch a choice turns on, with the values its {$...} are to take.
struct Use {
    std::string file, patch;                          // the XML file's name, and the patch's id in it
    Params params;
};

struct Option {
    std::string id, name;
    std::string file;                                 // the XML file that has it; the first, where several do
    std::vector<std::string> choices;                 // by name
    std::vector<std::vector<Use>> uses;               // what each turns on
    int chosen = 0;                                   // 0: disabled; else the choice, counted from 1
};
struct Section {
    std::string id, name;
    std::vector<Option> options;
};
struct Mods {
    std::vector<Section> sections;
    std::map<std::string, std::map<std::string, Patch>> patches;   // by file, then id
    int unread = 0;                                   // XML files that could not be made sense of
};

// The disc a file says it is for.
struct Disc {
    std::string id;                                   // "RMGE01"
    int number = 0, version = 0;
};

// What is on the card for this disc, with the choices kept from last time.
Mods read(Volume& card, const Disc& disc);
// Keeps the choices. False: the card could not be written.
bool save(CardStore& card, const Disc& disc, const Mods& mods);

// The card's sectors that hold a file, in order. False if it cannot be followed.
using Sectors = std::function<bool(const std::string& path, std::vector<patch::Run>& runs)>;
struct Plan {
    Bytes order;                                      // empty: nothing is chosen, or nothing can be done
    int files = 0, memory = 0, missing = 0;           // missing: files a patch names that the card lacks
    bool saves = false, codes = false;                // wants its own save data; wants code injection
    std::string problem;                              // why there is no order, if something was chosen
};
// console: its number, eight hexadecimal digits, for {$__ngid}.
Plan plan(Volume& card, const Sectors& sectors, const Disc& disc, const Mods& mods, const std::string& console);

}  // namespace riiv
}  // namespace mnw
