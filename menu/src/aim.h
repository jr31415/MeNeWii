// The Wii Menu's pointer, from where the remote's camera sees the sensor bar. Measured against the
// console's menu in Dolphin: the hand moves 1.216 pixels of the menu's 608 wide picture (1.395 of the
// 832 wide one on a 16:9 TV) for each pixel of the camera, a fifth of the camera's half width above or
// below the aim as the bar is under or over the TV. It goes most of the way at once and the last few
// pixels ever more slowly, as Nintendo's library moves it: a hand that is not quite still leaves it still.
#pragma once
#include <algorithm>
#include <cmath>

#include "screen.h"

namespace mnw {

class Aim {
public:
    // cx, cy: the point midway between the bar's ends, in the camera's 1024 x 768 with the remote's roll
    // taken out. p keeps what it showed last frame.
    void feed(Pointer& p, bool seen, float cx, float cy, bool bar_on_top, bool wide) {
        if (!seen) { p.on = false; return; }
        if (!p.on) { x_ = cx; y_ = cy; }              // it appears where it is aimed
        else {
            const float dx = cx - x_, dy = cy - y_, f = std::min(std::sqrt(dx * dx + dy * dy) / kSlowed, 1.0f), g = kSpeed * f * f * f * f;
            x_ += g * dx;
            y_ += g * dy;
        }
        p.on = true;
        const float k = wide ? 1.395f : 1.216f;
        p.x = gfx::kW / 2 + (x_ - 512) * k * gfx::kW / (wide ? 832 : 608);
        p.y = gfx::kH / 2 + (y_ - 384 + (bar_on_top ? -102.4f : 102.4f)) * k;
    }

private:
    static constexpr float kSlowed = 10, kSpeed = 0.95f;        // camera pixels; of the way, each frame
    float x_ = 0, y_ = 0;
};

}  // namespace mnw
