#pragma once
#include "util.h"
namespace mnw {
Bytes ash0(View d);
Bytes yaz0(View d);
Bytes lz(View d, size_t* consumed = nullptr);        // Nintendo LZ, type byte 0x10 / 0x11
Bytes huffman(View d);                               // Nintendo Huffman, type byte 0x24 / 0x28
// Detects a compression wrapper. Returns its name (and fills out), or "" if there is none.
std::string decompress(View d, Bytes& out);
}
