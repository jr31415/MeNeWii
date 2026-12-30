#include "back_screen.h"

#include <algorithm>
#include <cstring>

namespace mnw {

namespace {
const char* const kName = "my_BackToWiiMenu";
// As measured in the Wii Menu: the page fades out once everything is loaded, but not before the wave is
// well on its way, and the menu begins some time later.
constexpr int kLoadedAt = 100, kFadeOut = 20, kAfter = 53;
constexpr size_t kArchiveMost = 0x8000;               // it is under 10 KiB

// The archive inside a program that holds the layout: found by the layout's name in its table of names,
// a little after its start. (The program's code mentions the name too.)
Arc built_in(const Bytes& program) {
    const std::string wanted = std::string(kName) + ".brlyt";
    static const u8 kMagic[] = {0x55, 0xAA, 0x38, 0x2D};
    for (auto name = program.begin(); (name = std::search(name, program.end(), wanted.begin(), wanted.end())) != program.end(); ++name) {
        const size_t at = (size_t)(name - program.begin());
        for (size_t back = 4; back <= 0x200 && back <= at; back++) {
            if (std::memcmp(&program[at - back], kMagic, 4)) continue;
            const size_t start = at - back;
            return std::make_shared<Archive>(Bytes(program.begin() + start, program.begin() + std::min(program.size(), start + kArchiveMost)));
        }
    }
    return nullptr;
}
}  // namespace

BackScreen::BackScreen(Shared& s) : s_(s) {
    Arc arc;
    search_menu_programs(s.nand, [&](const Bytes& program) { return (arc = built_in(program)) != nullptr; });
    if (!arc) throw Error("the loading screen is not in the menu's program");
    lyt_.reset(new Layout(arc, kName, s.files.fonts));
    wave_ = lyt_->anim(kName);
    if (!wave_) throw Error("the loading screen does not move");
}

bool BackScreen::step(bool loaded) {
    t_++;
    if (out_ < 0 && loaded && t_ >= kLoadedAt) out_ = t_;
    return out_ >= 0 && t_ - out_ > kAfter;
}

void BackScreen::draw() {
    gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0));
    wave_->apply((float)(t_ % wave_->frames));        // one wave, and another much later for a long wait
    lyt_->draw(s_.proj);
    if (out_ >= 0) gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0, std::min(255, 255 * (t_ - out_) / kFadeOut)));
}

}  // namespace mnw
