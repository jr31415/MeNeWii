// Runs the console's own screen files: BRLYT layouts (trees of panes) and BRLAN animations.
// Everything the menu shows comes from such files, read from the console it runs on.
#pragma once
#include <algorithm>
#include <array>
#include <functional>
#include <map>

#include "gfx.h"
#include "sysfont.h"

namespace mnw {

struct Archive {                                      // U8 archive; names are lower-case paths, "arc/blyt/icon.brlyt"
    struct File { std::string name; u32 off, len; View data; };                            // no data if only the table was read
    Archive() = default;
    explicit Archive(View d);
    explicit Archive(Bytes b);                        // keeps the bytes
    Archive(const Archive& first, const Archive& second);      // two read as one; where both have a file, the first's
    std::vector<File> files;
    const View* find(const std::string& path) const;
private:
    void parse(View d);
    std::shared_ptr<Bytes> own_, also_;
};
using Arc = std::shared_ptr<Archive>;

// A picture of an archive's ("IplTopMask4x3.tpl"), for drawing without a layout; null if there is none.
Tex load_picture(const Archive& a, const std::string& name);

using FontSource = std::function<std::shared_ptr<SysFont>(const std::string& name)>;

struct Mtx {                                          // 3D transform, rows x, y, z
    float m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    Mtx operator*(const Mtx& b) const;
    static Mtx translate(float x, float y);
    static Mtx scale(float x, float y);
};

// Where layout units land on the screen. y points up in layouts and down on the screen.
struct Projection {
    float cx = 320, cy = 228, kx = 640.0f / 608, ky = 1;                                    // screen centre and pixels per unit
    bool wide = false;
    float adjust() const { return wide ? 608.0f / 832.0f : 1; }                             // keeps marked panes in proportion on a 16:9 screen
};

struct Pane {
    enum Kind { kNull, kPicture, kText, kWindow, kBound } kind = kNull;
    enum { X, Y, Z, RX, RY, RZ, SX, SY, W, H };
    std::string name;
    u8 flags = 0, origin = 4;                         // flags: 1 visible, 2 passes its opacity on, 4 keeps proportions
    float srt[10] = {}, vis = 1, vc[17] = {};         // order matches the animation files; vc[16] is the opacity
    int mat = -1, parent = -1;
    std::vector<std::array<float, 8>> uv;             // TL, TR, BL, BR
    std::vector<int> kids;
    std::vector<u16> text;
    int font = -1;
    u8 align = 0, line_align = 0;
    u32 ctop = 0, cbottom = 0;
    bool colours_move = false;                        // an animation recolours this text: vc[] has the colours, not ctop
    float fw = 0, fh = 0, char_space = 0, line_space = 0;
    float infl[4] = {};
    std::vector<std::pair<int, u8>> frames;           // material, flip
    std::function<void(const Mtx&, float alpha)> hook;                                      // drawn in place of the pane, before its children
    bool gone = false;                                // never drawn, nor anything under it: another language's
    void show(bool on) { vis = on; }
    void alpha(float a) { vc[16] = a; }
};

struct Mat {
    std::string name;
    float col[32] = {};                               // material colour, 3 registers, 4 constants: animation order
    std::vector<std::array<float, 5>> srt;
    float pattern[8];                                 // animated texture index, -1 = as stored
    int tex[8];
    struct Gen { int src, srt; };
    std::vector<Gen> gens;
    bool reg_color = false, reg_alpha = false;
    std::vector<gfx::TevStage> stages;
    gfx::Material g;
};

class Anim {
public:
    int frames = 0;
    bool loop = false;
    void apply(float frame) const;                    // values before the first and after the last key are held
private:
    friend class Layout;
    struct Track { float* dst; int curve; std::vector<float> k; bool tex; };                // k: frame, value, slope
    std::vector<Track> tracks_;
    std::vector<int> tex_;
};

class Layout {
public:
    Layout(Arc arc, const std::string& name, const FontSource& fonts);                      // name of the .brlyt without extension
    float width = 608, height = 456;

    Pane* pane(const std::string& name);              // null if there is none
    Pane& at(const std::string& name);                // throws if there is none
    // Binds an animation file ("my_IplTop_e"), optionally only to one group's panes. Null if absent.
    const Anim* anim(const std::string& file, const std::string& group = "");
    const Anim* anim_only(const std::string& file, const std::vector<std::string>& panes);
    // An animation made for some panes, put on others: {name in the file, pane it is to move} (their materials
    // go along). The console has one such file for all the keys of a keyboard.
    const Anim* anim_as(const std::string& file, const std::vector<std::pair<std::string, std::string>>& as);
    std::vector<std::string> anim_files() const;      // those that belong to this layout by name
    const std::vector<std::string>* group(const std::string& name) const;
    const std::vector<std::pair<std::string, std::vector<std::string>>>& groups() const { return groups_; }

    void set_text(const std::string& pane, const std::string& utf8);
    float text_width(const std::string& pane);        // layout units, longest line
    void set_texture(const std::string& pane, int slot, const std::string& tpl);            // by file name in the archive
    void set_texture(const std::string& pane, int slot, Tex t);
    Mat* material(const std::string& pane);

    void draw(const Projection& p, const Mtx& at = Mtx(), float alpha = 1);
    void draw_only(const std::string& pane, const Projection& p, const Mtx& at = Mtx(), float alpha = 1);    // that pane and what is in it
    void raise(const std::string& pane);              // drawn after its neighbours from now on: on top of them
    Mtx world(const std::string& pane, const Projection& p, const Mtx& at = Mtx());         // transform of a pane as last animated
    bool hit(const std::string& pane, float sx, float sy, const Projection& p, const Mtx& at = Mtx());   // screen point inside the pane?
    std::vector<Pane> panes;
private:
    const Anim* bind(const std::string& file, const std::vector<std::string>& only, const std::vector<std::pair<std::string, std::string>>& as);
    int texture(const std::string& name);
    void parse(View d);
    void material(View s, size_t o);
    void pane(View s, const std::string& tag, Pane& q);
    Mtx local(const Pane& q, const Projection& p) const;
    void draw(int i, const Mtx& parent, float inherited, const Projection& p);
    void quad(Mat& m, const Mtx& w, float alpha, const float x[4], const float y[4], const float vc[16], const std::vector<std::array<float, 8>>& uv, const Projection& p);
    void text(Pane& q, const Mtx& w, float alpha, float x0, float y0, const Projection& p);
    void window(Pane& q, const Mtx& w, float alpha, float x0, float y0, const Projection& p);
    std::vector<std::vector<SysFont::Glyph>> shape(const Pane& q, float& widest);
    Arc arc_;
    std::string name_;
    std::vector<int> roots_;
    std::vector<Mat> mats_;
    std::vector<std::string> tex_names_, font_names_;
    std::vector<Tex> tex_;
    std::vector<std::shared_ptr<SysFont>> fonts_;
    std::vector<std::pair<std::string, std::vector<std::string>>> groups_;
    std::map<std::string, std::unique_ptr<Anim>> anims_;
};

// How far past the last step the picture being drawn is, in steps: 0 on a 60 Hz television, where
// each frame takes one step. See Menu::frame().
inline float between_frames = 0;

// Plays part of an animation, forwards or backwards, once or round and round.
struct Play {
    const Anim* a = nullptr;
    float from = 0, to = 0, at = 0;
    bool loop = false, on = false;
    void start(const Anim* anim, float f, float t, bool l = false) { a = anim; from = at = f; to = t; loop = l; on = anim != nullptr; }
    void start(const Anim* anim) { if (anim) start(anim, 0, (float)(anim->frames - (anim->loop ? 0 : 1)), anim->loop); }
    void once(const Anim* anim) { if (anim) start(anim, 0, (float)(anim->frames - 1)); }     // whatever the file says about looping
    void back(const Anim* anim) { if (anim) start(anim, (float)(anim->frames - 1), 0); }
    void stop() { on = false; }
    bool done() const { return !on; }
    void apply() const { if (a) a->apply(shown()); }  // the last frame stays in effect after the end
    // Where it is in the picture being drawn: on the way from its frame to the next one.
    float shown() const {
        if (!on) return at;
        if (loop) { const float v = at + between_frames; return v < to ? v : from + (v - to); }
        return to > from ? std::min(at + between_frames, to) : std::max(at - between_frames, to);
    }
    void next() {
        if (!on) return;
        if (loop) { if (++at >= to) at = from; }      // the end of a loop is its beginning
        else if (at == to) on = false;
        else at += to > from ? 1 : -1;
    }
};

// A channel's icon or banner: starts, loops and picks the right language by itself.
class Picture {
public:
    Picture(Arc arc, const std::string& name, int language, const FontSource& fonts);       // "icon" or "banner"
    void shuffle();                                   // a looping picture goes on from a random point, as icons do
    void advance(float n = 1) { time_ += n; }
    void seek(float t) { time_ = t; }
    // For a scripted picture whose program has something to say: of the parts it controls only the
    // first runs, from the start, and has the last word over the picture's own animation.
    void run_first_part();
    void draw(const Projection& p, const Mtx& at = Mtx(), float alpha = 1);
    Layout layout;
    std::shared_ptr<Layout> under;                    // drawn beneath it (the console's GameCube screen, say),
    const Anim* under_loop = nullptr;                 // moving as this does
    struct Clip { const Anim* a; float at; int len; };                                      // len: frames until it repeats
    std::vector<Clip> clips;
    bool scripted = false;                            // has parts ("Rso") that a program of the channel controls
private:
    const Anim *start_ = nullptr, *loop_ = nullptr;
    std::vector<const Anim*> parts_;                  // the program's, in their order
    std::vector<Tex> frames_;                         // of a pane that shows one picture after another,
    Bytes order_;                                     // ... which at each tick
    float time_ = 0;
};

}  // namespace mnw
