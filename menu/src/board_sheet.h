// A message opened from the Message Board: it grows out of its note, and scrolls if it is long.
// Memos and e-mail are read on one sheet, letters from a Wii on another with the same parts.
#pragma once
#include "mii.h"
#include "board_store.h"
#include "screen.h"

namespace mnw {

class BoardSheet {
public:
    explicit BoardSheet(Shared& s, MiiFaces* faces = nullptr) : s_(s), faces_(faces) {}
    void load(const Arc& board, const std::string& layout, bool to_write = false);
    void open(const Letter& letter);                  // starts growing out of its place on the board
    void close();                                     // ... and goes back into it
    bool shown() const { return shown_; }
    // B held: the pointer takes hold of the page, and pulls it on faster the further it goes.
    bool pulling() const { return puller_ >= 0; }
    int puller() const { return puller_; }
    void pull_at(float& x, float& y, float& dy, bool& moving) const { x = pull_x_; y = pull_y_; dy = pull_dy_; moving = pull_speed() != 0; }
    // Writing a memo, on a sheet loaded to be written on.
    void write(bool dropped = false);                 // the blank sheet grows out of the middle of the three cards,
                                                      // or comes down from above, over a friend's card
    // A letter's sheet says at the top who it is going to; empty: not said yet.
    void address(const std::string& name);
    // What stands on it. up: how far up the keyboard is, 0 to 1; going: on its way down.
    void written(const std::string& body, float up, bool going);
    // The word under way while the keyboard offers words: the last `red` letters written are red,
    // and `rest`, the end of an offered word, stands after them, green while `live` and else grey.
    void composing(size_t red, const std::string& rest, bool live, bool past = false) { red_ = red; rest_ = rest; live_ = live; past_ = past; }
    // Back into its card, or away: a memo onto the board, a letter in its envelope. Quick: at twice the
    // pace, as a reply goes.
    void leave(bool posted, bool quick = false);
    // An opened letter pales while its answer is written over it, and comes back.
    void veil(bool on);
    bool on_paper(const Pointer& p);                  // where pressing brings up the keyboard
    // The photo on an opened letter: pressed, it comes up large, and goes back.
    bool on_photo(const Pointer& p);
    void zoom(bool in);
    void attach(const Bytes& odh);                    // a letter being written, to go with this photo
    bool zooming() const { return !zoom_p_.done(); }
    // The Mii put on a message being written: its button, whose it is, and where its name goes.
    bool on_face(const Pointer& p);
    void set_face(const Bytes& mii) { face_ = mii; }
    const Bytes& face() const { return face_; }
    bool face_place(float& x, float& y);              // false with none on the sheet
    void to_top();                                    // scrolls back up to it
    // One frame. Pointing: the arrows answer the pointers and the direction keys.
    void step(bool input);
    void draw();

private:
    void scroll(int dir);
    bool pull(bool input);                            // true while a pointer has hold of the page
    float pull_speed() const;                         // layout units a frame, onwards
    float most() const;                               // how far the message can be scrolled
    bool on_arrow(int which, const Pointer& p);       // 0 up, 1 down
    bool arrow_there(int which) const;
    void reset();                                     // at the top, nothing pointed at
    void place_photo(const Bytes& odh);
    void draw_paper();                                // header, ruled lines and footer
    void draw_writing();

    Shared& s_;
    MiiFaces* faces_;                                 // for the Mii on the sheet
    Bytes face_;
    std::unique_ptr<Layout> lyt_;
    const Anim *zoom_in_ = nullptr, *zoom_out_ = nullptr, *photo_on_ = nullptr, *photo_off_ = nullptr, *lost_ = nullptr;
    Play zoom_p_, photo_p_, lost_p_;
    bool photo_ = false, zoomed_ = false, over_photo_ = false;
    float frame_w_ = 0, frame_h_ = 0;                 // the large picture's place, before it takes the photo's shape
    const Anim *in_ = nullptr, *out_ = nullptr, *appear_ = nullptr, *loop_ = nullptr;
    const Anim *on_[2] = {}, *off_[2] = {}, *press_[2] = {};
    Play fly_, appear_p_, loop_p_, focus_[2], press_p_[2];
    bool shown_ = false, closing_ = false, over_[2] = {};
    const Anim *grow_ = nullptr, *shrink_ = nullptr, *sent_ = nullptr, *touched_ = nullptr, *dropped_ = nullptr;
    Play touch_p_;
    bool writing_ = false, touched_up_ = false;
    bool letter_to_ = false;                          // a letter being written: it has its own send-off
    const Anim *veil_ = nullptr, *unveil_ = nullptr, *pic_veil_ = nullptr, *pic_unveil_ = nullptr;
    Play veil_p_;
    bool veiled_ = false, quick_ = false;
    std::vector<std::string> text_;                   // the lines written ...
    std::vector<bool> ended_;                         // ... and which of them were ended by hand
    float up_ = 0, base_ = 0;                         // the keyboard, and how far scrolled it leaves and returns to
    size_t red_ = 0;                                  // see composing()
    std::string rest_;
    bool live_ = false, past_ = false;
    int blink_ = 0, leave_ = 0;                       // frames of the leaving under way, and how long it is
    int lines_ = 1, t_ = 0;
    int piece_ = 1;                                   // ruled lines to one piece of the sheet's body
    float x_ = 0, y_ = 0;                             // where its note lies
    float body_y_ = 0, foot_y_ = 0;
    float at_ = 0, from_ = 0, to_ = 0;                // how far it is scrolled, layout units
    int moving_ = 0;                                  // frames of the scroll under way
    int puller_ = -1;                                 // the pointer pulling at the page
    int leapt_ = 0;                                   // frames the pointer has seemed to be far from where it was
    int roll_ = 0;                                    // the sound of the page going up or down
    float pull_x_ = 0, pull_y_ = 0, pull_dy_ = 0;     // where it took hold and how far down it is, pixels
    float pulled_ = 0;                                // units pulled since the last sound of it
};

}  // namespace mnw
