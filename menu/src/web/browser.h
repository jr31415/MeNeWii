// The console's browser, as far as its settings pages need one: loads them (with their frames), runs
// their scripts and timers, draws them, and passes on what the pointer and the buttons do.
#pragma once
#include "render.h"

namespace mnw {
namespace web {

// The console as the pages see it: their `wii` and `tra` objects.
struct Host {
    virtual ~Host() {}
    virtual js::Value get(const std::string& name) = 0;                     // wii.name
    virtual void set(const std::string& name, const js::Value& v) = 0;
    virtual void write_back() {}                                            // wii.WriteBack()
    virtual void scroll(int way) { (void)way; }                             // tra: the next page slides in from the right (1) or left (-1)
    virtual void log(const std::string& what) { (void)what; }               // a script went wrong
    // Asked before a link or a script takes a window elsewhere: true keeps it where it is.
    virtual bool refuses(const std::string& path) { (void)path; return false; }
};

class Browser {
public:
    Browser(Load load, Fonts fonts, Host& host);
    ~Browser();
    void open(const std::string& path);                                     // at once
    void step(float ms);                                                    // one frame of time: timers, and pages asked for
    void pointer(bool on, float x, float y);                                // in page coordinates, 608 x 456
    void click();                                                           // A pressed, where the pointer is
    void release();                                                         // ... and let go again
    void key(int code);                                                     // the D-pad: 37 left, 39 right
    // The field that was pressed last, which the console's keyboard fills: what is in it and how many
    // characters it takes (0: it does not say). False: the last press was not on one.
    bool field(std::string& value, int& most) const;
    void set_field(const std::string& value);
    void update();                                                          // redraws what changed
    const Image& page() const { return page_; }
    u32 drawn() const { return drawn_; }                                    // changes whenever page() does
    Area take_changed() { const Area a = changed_; changed_ = {}; return a; }    // the part of page() that has, since last asked
    u32 loads() const { return loads_; }                                    // pages and frames opened so far
    const std::string& path() const;                                        // the top page's

private:
    struct Window;
    void load(Window& w, const std::string& path);
    void globals(Window& w);
    void run(Window& w, const std::string& code);
    void call(Window& w, js::Obj* f);
    void pending();
    void dispatch(Window& w, Element* target, const char* handler);
    Element* under(float x, float y, Window*& w);

    Load load_;
    Fonts fonts_;
    Host& host_;
    Pictures pictures_;
    std::unique_ptr<Window> top_;
    Image page_;
    Element* over_ = nullptr;                                               // what the pointer is on...
    Window* over_in_ = nullptr;                                             // ... and in which window
    Element* field_ = nullptr;                                              // the field last pressed
    u32 loads_ = 0, drawn_ = 0;
    Area changed_;
    int next_timer_ = 1;
    bool dirty_ = true;
};

}  // namespace web
}  // namespace mnw
