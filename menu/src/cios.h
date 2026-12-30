// The custom IOS that lets a disc backup be played (d2x). MeNeWii installs none; it looks for one.
#pragma once
#include <string>

#include "platform.h"

namespace mnw {

// The slot to start backups with: a d2x cIOS where its own description says there is one, else
// whatever is installed in the two slots it usually goes in (no console comes with anything there).
// 0: there is none. `about`, if wanted, says what was found.
int find_cios(Nand& n, std::string* about = nullptr);

}  // namespace mnw
