// The Wii's "ODH" pictures (magic "AJPG"), which is what a photo attached to a message is kept as.
// They are JPEG inside: the same transform, tables and Huffman codes, with the runs of zeros written
// another way. No open description of the format was found, so it was read out of the Wii Menu's
// own decoder (its function names are those of the wii-ipl decompilation).
#pragma once
#include "util.h"

namespace mnw {

struct OdhImage {
    int width = 0, height = 0;
    // 16 bits a pixel (RGB565, big end first) in blocks of 4 x 4, a row of blocks after another: what
    // the menu decodes to and its graphics processor draws from.
    Bytes texels;
};

// False if it is not such a picture, or is damaged, or is wider or taller than `most`.
bool decode_odh(View data, OdhImage& out, int most = 1024);

}  // namespace mnw
