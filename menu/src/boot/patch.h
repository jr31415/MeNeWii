// MeNeWii's own patcher for Riivolution mods: what passes between the menu, which reads the mods, the
// booter, which prepares the disc, and the part that stays in memory with the game (resident.cpp).
//
// A game reads its disc only through one routine of the system library, DVDLowRead, and finds its
// files through the disc's file table. So the table is rebuilt with every changed file moved to places
// past the end of any disc, and that routine is hooked to answer for those places from the SD card.
// It works the same for a real disc and for one d2x serves from a card or drive, being above both.
#pragma once
#include <cstdint>

namespace patch {

using u8 = std::uint8_t;
using u32 = std::uint32_t;

// ---- The order, from the menu to the booter. Numbers are big-endian, as on the Wii.
//   'MNWP', its whole length, how many file records, how many memory records, then the records:
//   file:   length, flags, offset, bytes, offset in the card's file, that file's size, runs, path length,
//           the runs (first sector, sectors) of the card's file, the disc path
//   memory: length, flags, address, alignment, value length, original length, value, original
constexpr u32 kOrderMagic = 0x4D4E5750;
constexpr u32 kOrderOffset = 0x40000;                 // left this far past backup::kAt, after its Order
constexpr u32 kOrderMost = 0x600000;
constexpr u32 kResize = 1, kCreate = 2;               // of a file record
constexpr u32 kSearch = 1;                            // of a memory record

inline u32 get32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
inline void set32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

// ---- The disc as the game is given it.
constexpr u32 kVirtualWord = 0xA0000000;              // places on the disc, in words, from here on are ours
constexpr u32 kNowhere = 0xFFFFFFFF;                  // a run's sector: kept nowhere, noughts
struct Run { u32 sector, count; };                    // 512-byte sectors of the SD card
enum Kind : u32 { kZero, kMem, kDisc, kSd };
// A stretch of the virtual space. at, len: bytes from its start. kMem: a is the address. kDisc: from
// the disc's word a, b bytes further. kSd: the card's file whose first run is a, from its byte b.
struct Segment { u32 at, len, kind, a, b; };

// A program's call of DVDLowRead's request, to be turned to the hook when those bytes are loaded.
// at: its place on the disc, in words. word: the instruction there. The rest: that program's own
// IOS_IoctlAsync, IOS_OpenAsync, IOS_CloseAsync and IOS_IoctlvAsync.
struct Site { u32 at, word, io, open, close, ioctlv, addr; };

constexpr u32 kBootWord = 0x109;                      // bytes 0x424 on: the file table's place, length and room
}  // namespace patch
