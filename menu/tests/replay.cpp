// Gives MeNeWii the inputs of a recording of the real Wii Menu (made with capture.py) and
// compares the two pictures frame by frame.
//   replay <Wii folder> <recording> <first> <last> [every] [out folder]
// The recording's folder also holds track.txt (frame, x, y of the pointer) and inputs.txt
// (frame, button) with the frames in which the real menu reacted. A line "frame loaded" there says
// when the console had read a channel it was opening; without one it takes no time. Lines
// "frame disc wii <opening.bnr>", "frame disc gc", "frame disc bad" and "frame disc none" say what the
// drive holds from then on. "frame second" names a frame in which an even second of the clock
// began (the clock's colon blinks by it). "frame skip n" says the recording is missing n frames that
// passed there (none are kept while the console loads something big). Lists the sounds that start,
// with their frames; the out folder also gets the sound, sound.raw (16 bits, stereo, 32000 Hz),
// from the first frame of the main screen on.
#include <cmath>
#include <fstream>
#include <sstream>

#include "gfx_soft.h"
#include "host/files.h"
#include "host/png.h"
#include "menu.h"

using namespace mnw;

int main(int argc, char** argv) {
    if (argc < 5) { std::puts("replay <Wii folder> <recording> <first> <last> [every] [out folder]"); return 2; }
    std::string rec = argv[2], out = argc > 6 ? argv[6] : "";
    int first = std::atoi(argv[3]), last = std::atoi(argv[4]), every = argc > 5 ? std::atoi(argv[5]) : 1;
    std::map<int, std::pair<float, float>> track;
    std::map<int, u32> press;
    std::set<int> loaded;                             // frames in which the console had finished reading
    std::map<int, DiscInfo> discs;
    std::map<int, int> skip;
    int start = 404, second = 0;
    { std::ifstream f(rec + "/track.txt"); int n; float x, y, e; while (f >> n >> x >> y >> e) track[n] = {x, y}; }
    { std::ifstream f(rec + "/inputs.txt"); std::string l; while (std::getline(f, l)) {
        std::istringstream s(l); int n; std::string b; s >> n >> b;
        if (b == "start") start = n;
        else if (b == "second") second = n;
        else if (b == "loaded") loaded.insert(n);
        else if (b == "skip") s >> skip[n];
        else if (b == "disc") {
            std::string what, file; s >> what >> file;
            DiscInfo d;
            d.state = what == "wii" ? DiscInfo::kWii : what == "gc" ? DiscInfo::kGameCube : what == "bad" ? DiscInfo::kUnreadable : DiscInfo::kEmpty;
            if (!file.empty()) { std::ifstream b2(file, std::ios::binary); d.banner = std::make_shared<const Bytes>(std::istreambuf_iterator<char>(b2), std::istreambuf_iterator<char>()); d.id = "TEST01"; }
            discs[n] = d;
        }
        else press[n] |= b == "a" ? kA : b == "b" ? kB : b == "+" ? kNext : b == "-" ? kPrev : b == "home" ? kHome : 0;
    } }

    DirNand nand(argv[1]);
    Settings set;
    MenuFiles files(nand, set.language);
    Shared sh{nand, files, set, Projection(), {}, Clock{2025, 12, 28, 0, 7, 1, 0}, [](int, float) {}};
    sh.proj.wide = std::getenv("WIDE") != nullptr;    // the recording is of a console set to 16:9
    std::function<void()> reading;                    // what the menu has asked to be read beside it
    if (!loaded.empty()) sh.background = [&](std::function<void()> f) { reading = f; };
    Menu menu(sh, false);
    menu.load();
    std::vector<Slot>& slots = menu.slots;
    // Animations of icons and empty places start at random points; phases.txt has those of the recording.
    { std::ifstream f(rec + "/phases.txt"); int slot, part; float v; while (f >> slot >> part >> v) { if (part < 0) slots.at(slot).noise = v; else if (slots.at(slot).icon && part < (int)slots[slot].icon->clips.size()) slots[slot].icon->clips[part].at = v; } }
    double sum = 0, updates = 0;
    int shown = 0, n = start - 3;                     // the music begins a moment before the picture
    std::vector<s16> sound;
    menu.sounds->on_play = [&](const char* name) { std::printf("%d  plays %s\n", n, name); };
    for (; n <= last; n++) {
        Pointer& p = sh.ptr[0];
        auto t = track.find(n);
        p.on = t != track.end() && t->second.first > -900;
        if (p.on) { p.x = t->second.first + 24; p.y = t->second.second + 18; }
        p.down = press.count(n) ? press[n] : 0;
        if (discs.count(n)) sh.disc = discs[n];
        if (second) sh.clock.second = ((int)std::floor((n - second + 0.5) * 1001 / 60000.0) % 60 + 60) % 60;
        if (reading && loaded.count(n)) { reading(); reading = nullptr; }
        menu.step();
        for (int k = skip.count(n) ? skip[n] : 0; k > 0; k--) { p.down = 0; menu.step(); }
        for (updates += 1001 / 60.0 / 3; updates >= 1; updates--) { sound.resize(sound.size() + kMixFrame * 2); menu.sounds->render(&sound[sound.size() - kMixFrame * 2]); }
        if (n < first || (n - first) % every) continue;
        gfx::frame_begin();
        menu.draw();
        gfx::frame_end();
        Image a = gfx::soft_image(), b;
        if (!read_png(rec + fmt("/dump/Frames/framedump_%d.png", n), b) || a.w != b.w || a.h != b.h) { std::printf("%d: no recorded frame\n", n); continue; }
        double d = 0; int bad = 0, cnt = 0;
        for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) {
            if (p.on && x > p.x - 28 && x < p.x + 38 && y > p.y - 21 && y < p.y + 51) { for (int q = 0; q < 3; q++) a.rgba[(y * a.w + x) * 4 + q] = b.rgba[(y * a.w + x) * 4 + q]; continue; }
            int m = 0;
            for (int q = 0; q < 3; q++) { int e = std::abs(a.rgba[(y * a.w + x) * 4 + q] - b.rgba[(y * a.w + x) * 4 + q]); d += e; m = std::max(m, e); }
            if (m > 12) bad++;
            cnt++;
        }
        d /= cnt * 3.0;
        std::printf("%d  mean %.3f  off %d (%.2f%%)\n", n, d, bad, 100.0 * bad / cnt);
        sum += d; shown++;
        if (!out.empty()) {                           // MeNeWii | real | difference x 4
            Image c; c.w = a.w * 3; c.h = a.h; c.rgba.assign((size_t)c.w * c.h * 4, 255);
            for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) for (int q = 0; q < 3; q++) {
                int u = a.rgba[(y * a.w + x) * 4 + q], v = b.rgba[(y * a.w + x) * 4 + q];
                c.rgba[(y * c.w + x) * 4 + q] = (u8)u; c.rgba[(y * c.w + x + a.w) * 4 + q] = (u8)v; c.rgba[(y * c.w + x + a.w * 2) * 4 + q] = (u8)std::min(255, std::abs(u - v) * 4);
            }
            write_png(out + fmt("/%s_%d.png", rec.substr(rec.rfind('/') + 1).c_str(), n), c);
        }
    }
    if (!out.empty()) std::ofstream(out + "/sound.raw", std::ios::binary).write((const char*)sound.data(), (std::streamsize)(sound.size() * 2));
    if (shown) std::printf("average %.3f over %d frames\n", sum / shown, shown);
}
