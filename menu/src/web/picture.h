// The pictures of the console's settings pages: GIF (their first frame) and PNG.
#pragma once
#include "image.h"

namespace mnw {

Image decode_picture(View file);                      // throws Error on anything else

}  // namespace mnw
