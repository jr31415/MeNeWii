// JPEG photos that come by e-mail, made into the Wii's own pictures as the Wii Menu makes them
// (its functions are those of the wii-ipl decompilation: iplJpegDecoder, iplNwc24Manager). The menu
// reads them with the console's own decoder, which takes the ordinary ("baseline") kind only.
#pragma once
#include "util.h"

namespace mnw {

struct Rgb {
    int width = 0, height = 0;
    std::vector<u8> pixels;                           // red, green, blue; a row after another
};

struct JpegHead {
    int width = 0, height = 0;
    int orientation = 1;                              // as the camera noted it (EXIF): 1 upright
};

// False if it is not a JPEG of the kind the console reads.
bool jpeg_head(View data, JpegHead& out);
// The picture at 1/scale of its size (1, 2, 4 or 8). False if it cannot be read.
bool decode_jpeg(View data, int scale, Rgb& out);
// The whole conversion: turned as the camera says, made to fit 512 x 456 (never enlarged) and written
// as a picture of less than `limit` bytes. False if the JPEG cannot be read or is beyond 6400 x 4800.
bool jpeg_to_odh(View data, size_t limit, Bytes& out);

}  // namespace mnw
