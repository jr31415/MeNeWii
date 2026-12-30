// The disc's side of patching, run by the booter: its file table rebuilt for an order, and the places
// in its programs where they read it. Nothing here needs a Wii, so it is tried on the PC too.
#pragma once
#include <functional>
#include <vector>

#include "patch.h"

namespace patch {

struct Built {
    std::vector<u8> table;                            // the new file table
    std::vector<Segment> segments;                    // in order; the table's own is the last (kMem, a unset)
    std::vector<Run> runs;
    u32 table_at = 0;                                 // its place in the virtual space, in bytes
    int done = 0, missed = 0;                         // file records used, and those naming no file
};

// table: the disc's own. False: it, or the order, is not what it should be.
bool build(const u8* table, u32 size, const u8* order, u32 order_size, Built& out);

// Reads `len` bytes from a place on the disc given in words (virtual ones too).
using Reader = std::function<bool(u32 word, u8* out, u32 len)>;
// Adds the sites of the program (.dol) at `dol_word`. False if it could not be read. A program that
// reads no disc adds nothing.
bool find_sites(const Reader& read, u32 dol_word, std::vector<Site>& sites);

}  // namespace patch
