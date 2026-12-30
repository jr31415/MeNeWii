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

// What a Classic Controller does in the menu, as the menu's own program has it (read from it): its
// buttons stand for the remote's, and while the remote is not aimed at the screen its left stick moves a
// pointer of its own, from the middle, for as long as the controller has been touched in the last three
// seconds.
class StickAim {
public:
    // A stick in steps of the left one from its middle, to -1..1: the menu takes nothing under 60 of its
    // library's 1024 steps and all of 308 and over (16 of those to one of the left stick's).
    static void clamp(float& x, float& y) {
        const float len = std::sqrt(x * x + y * y), lo = 60 / 16.0f, hi = 308 / 16.0f;
        const float k = len <= lo ? 0 : len >= hi ? 1 / len : (len - lo) / (hi - lo) / len;
        x *= k;
        y *= k;
    }

    // p: as the remote left it this frame. x, y: the left stick after clamp(), y up. touched: a button of
    // the controller is held, or its right stick is tilted.
    void feed(Pointer& p, float x, float y, bool touched, bool wide) {
        if (p.on) { reset(); return; }                // the remote's own aim comes first
        const bool tilted = x * x + y * y > 0.0036f;
        if (tilted) {
            x_ = std::max(-1.8f, std::min(x_ + x * 0.05f, 1.8f));
            y_ = std::max(-1.2f, std::min(y_ - y * 0.05f, 1.2f));
        }
        if (tilted || touched) left_ = 180;
        if (--left_ < 0) left_ = 0;
        if (!left_) return;
        const float scale = 273.6f * (wide ? 1.15f : 1), half = wide ? 416 : 304;
        const float lx = std::max(-half - 100, std::min(x_ * scale, half + 100)), ly = std::max(-328.0f, std::min(y_ * scale, 328.0f));
        p.on = true;
        p.x = gfx::kW / 2 + lx * gfx::kW / (2 * half);
        p.y = gfx::kH / 2 + ly;
        p.roll = 15;                                  // the hand leans, as it is shown without a remote's tilt
    }
    void reset() { x_ = y_ = 0.01f; left_ = 0; }

private:
    float x_ = 0.01f, y_ = 0.01f;
    int left_ = 0;                                    // frames the pointer stays
};

}  // namespace mnw
