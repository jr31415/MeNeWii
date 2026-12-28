#pragma once
#include "json.h"
namespace mnw {
std::string brlyt_json(View d);      // layout: panes, materials, text, windows, groups
std::string brlan_json(View d);      // animation: every curve and keyframe
void convert_brfnt(View d, Sink& out, const std::string& path);
std::string bmg_json(View d);        // localised messages
}
