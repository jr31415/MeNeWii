#pragma once
#include "json.h"
namespace mnw {
struct Image { int w = 0, h = 0; Bytes rgba; };
struct Palette { View data; int format = -1; int count = 0; };
const char* gx_format_name(int f);
size_t gx_size(int f, int w, int h);
// Colours exactly as the GPU samples them (I4/I8 replicate intensity into alpha).
Image gx_decode(int f, int w, int h, View data, const Palette& pal = Palette());
Bytes png(const Image& im);
void convert_tpl(View d, Sink& out, const std::string& path);
void convert_tex0(View d, Sink& out, const std::string& path);
}
