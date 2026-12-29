#include "browser.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace mnw {
namespace web {

struct Browser::Window {
    struct Timer { int id; float left; std::string code; js::Obj* fn; };
    std::string name, path, go;                       // go: a page its scripts asked for
    float y = 0, h = kHeight;                         // of the screen
    Window* parent = nullptr;
    std::unique_ptr<js::Interpreter> js;
    std::unique_ptr<Document> doc;
    std::vector<std::unique_ptr<Window>> frames;
    std::vector<Timer> timers;
    js::Obj* document = nullptr;                      // the scripts' own view of it
    js::Obj* self = nullptr;                          // "window"
    Image image;
    std::vector<Hit> hits;
    std::vector<Cmd> painted;                         // what image shows

    Window& top() { return parent ? parent->top() : *this; }
};

namespace {

// An object answering through functions, for document, location and the like.
struct Ask : js::Obj {
    std::function<bool(const std::string&, js::Value&)> ask;
    std::function<bool(const std::string&, const js::Value&)> tell;
    js::Value get(const std::string& name) override {
        js::Value v;
        return ask && ask(name, v) ? v : Obj::get(name);
    }
    void set(const std::string& name, const js::Value& v) override {
        if (!tell || !tell(name, v)) Obj::set(name, v);
    }
};

}  // namespace

Browser::Browser(Load load, Fonts fonts, Host& host) : load_(load), fonts_(fonts), host_(host), pictures_(load) {
    page_.w = kWidth; page_.h = kHeight;
    page_.rgba.assign((size_t)kWidth * kHeight * 4, 0);
}
Browser::~Browser() {}

const std::string& Browser::path() const {
    static const std::string none;
    return top_ ? top_->path : none;
}

void Browser::globals(Window& w) {
    js::Interpreter& js = *w.js;
    js::Obj* g = js.globals();
    Window* win = &w;
    // Old pages name their elements as if they were variables.
    js.lookup = [win](const std::string& n, js::Value& v) {
        Element* e = win->doc ? win->doc->by_id(n) : nullptr;
        if (e) v = js::Value(static_cast<js::Obj*>(e));
        return e != nullptr;
    };

    Ask* console = js.make<Ask>();
    console->ask = [this, &js](const std::string& n, js::Value& v) {
        if (n == "WriteBack") v = js::Value(js.function([this](js::Args&) { host_.write_back(); return js::Value(); }));
        else v = host_.get(n);
        return true;
    };
    console->tell = [this](const std::string& n, const js::Value& v) { host_.set(n, v); return true; };
    g->props["wiiSetting"] = js.function([console](js::Args&) { return js::Value(console); });

    js::Obj* tra = js.make();
    tra->props["LeftScroll"] = js.function([this](js::Args&) { host_.scroll(-1); return js::Value(); });
    tra->props["RightScroll"] = js.function([this](js::Args&) { host_.scroll(1); return js::Value(); });
    g->props["wiiTrasition"] = js.function([tra](js::Args&) { return js::Value(tra); });

    Ask* location = js.make<Ask>();
    location->ask = [win](const std::string& n, js::Value& v) { if (n != "href") return false; v = js::Value(win->path); return true; };
    location->tell = [win](const std::string& n, const js::Value& v) { if (n != "href") return false; win->go = resolve(win->path, v.string()); return true; };
    g->props["location"] = location;

    // document.all is a list by name, and also a function that looks one up.
    Ask* all = js.make<Ask>();
    all->ask = [win](const std::string& n, js::Value& v) { if (Element* e = win->doc->by_id(n)) v = js::Value(e); return true; };
    all->native = [win](js::Args& a) { return a.empty() ? js::Value() : js::Value(static_cast<js::Obj*>(win->doc->by_id(a[0].string()))); };
    Ask* document = js.make<Ask>();
    document->ask = [win, all, location, &js](const std::string& n, js::Value& v) {
        if (n == "all") v = js::Value(all);
        else if (n == "location") v = js::Value(location);
        else if (n == "getElementById") v = js::Value(js.function([win](js::Args& a) { return a.empty() ? js::Value() : js::Value(static_cast<js::Obj*>(win->doc->by_id(a[0].string()))); }));
        else if (n == "forms" || n == "images") {
            const std::string tag = n == "forms" ? "form" : "img";
            js::Obj* list = js.array();
            win->doc->find(win->doc->root, [&](Element* e) { if (e->tag == tag) list->items.push_back(js::Value(static_cast<js::Obj*>(e))); return false; });
            v = js::Value(list);
        } else {
            auto own = win->document->props.find(n);
            if (own != win->document->props.end()) v = own->second;
            else win->doc->find(win->doc->root, [&](Element* e) { if ((e->tag == "img" || e->tag == "form") && e->value("name") == n) { v = js::Value(static_cast<js::Obj*>(e)); return true; } return false; });
        }
        return true;
    };
    w.document = document;
    g->props["document"] = document;

    // window, parent and top: the other frames, seen from here.
    Ask* self = js.make<Ask>();
    self->ask = [win, &js](const std::string& n, js::Value& v) {
        if (n == "frames") {
            js::Obj* list = js.array();
            for (auto& f : win->frames) { list->items.push_back(js::Value(f->self)); list->props[f->name] = js::Value(f->self); }
            v = js::Value(list);
        } else v = win->js->globals()->get(n);
        return true;
    };
    self->tell = [win](const std::string& n, const js::Value& val) {
        if (n == "location") win->go = resolve(win->path, val.string());
        else win->js->globals()->set(n, val);
        return true;
    };
    w.self = self;
    g->props["window"] = self;

    g->props["setTimeout"] = js.function([this, win](js::Args& a) {
        if (a.empty()) return js::Value();
        const bool fn = a[0].type == js::Value::kObject;
        const float ms = a.size() > 1 ? (float)a[1].number() : 0;
        win->timers.push_back({next_timer_, ms > 0 ? ms : 0, fn ? std::string() : a[0].string(), fn ? a[0].obj : nullptr});
        return js::Value(next_timer_++);
    });
    g->props["clearTimeout"] = js.function([win](js::Args& a) {
        const int id = a.empty() ? 0 : (int)a[0].number();
        win->timers.erase(std::remove_if(win->timers.begin(), win->timers.end(), [id](const Window::Timer& t) { return t.id == id; }), win->timers.end());
        return js::Value();
    });
    g->props["Array"] = js.function([&js](js::Args& a) {
        if (a.size() == 1 && a[0].type == js::Value::kNumber) return js::Value(js.array(js::Args((size_t)std::max(0.0, std::min(10000.0, a[0].number())))));
        return js::Value(js.array(a));
    });
    g->props["Image"] = js.function([&js](js::Args&) { return js::Value(js.make()); });
    g->props["Number"] = js.function([](js::Args& a) { return js::Value(a.empty() ? 0 : a[0].number()); });
    js::Obj* math = js.make();
    auto one = [&](const char* n, double (*f)(double)) { math->props[n] = js.function([f](js::Args& a) { return js::Value(a.empty() ? NAN : f(a[0].number())); }); };
    one("abs", std::fabs); one("floor", std::floor); one("ceil", std::ceil);
    one("round", [](double v) { return std::floor(v + 0.5); });
    math->props["max"] = js.function([](js::Args& a) { double m = -INFINITY; for (auto& v : a) m = std::max(m, v.number()); return js::Value(m); });
    math->props["min"] = js.function([](js::Args& a) { double m = INFINITY; for (auto& v : a) m = std::min(m, v.number()); return js::Value(m); });
    g->props["Math"] = math;
}

void Browser::run(Window& w, const std::string& code) {
    try { w.js->run(code); }
    catch (const Error& e) { host_.log(w.path + ": " + e.what()); }
}

void Browser::call(Window& w, js::Obj* f) {
    try { w.js->call(f); }
    catch (const Error& e) { host_.log(w.path + ": " + e.what()); }
}

// A window's new page: its document, its scripts, its frames, and then its onload.
void Browser::load(Window& w, const std::string& path) {
    if (over_in_ == &w || !w.parent) { over_ = nullptr; over_in_ = nullptr; }
    for (auto& f : w.frames) if (over_in_ == f.get()) { over_ = nullptr; over_in_ = nullptr; }
    field_ = nullptr;
    w.timers.clear();
    w.frames.clear();
    w.painted.clear();
    w.doc.reset();
    w.js.reset(new js::Interpreter());
    w.path = lower(path);
    w.go.clear();
    loads_++;
    dirty_ = true;
    globals(w);
    Window* parent = w.parent ? w.parent : &w;
    Window* top = &w.top();
    try { w.doc.reset(new Document(*w.js, load_, w.path)); }
    catch (const Error& e) { host_.log(e.what()); return; }
    w.js->globals()->props["parent"] = w.parent ? js::Value(parent->self) : js::Value(w.self);
    w.js->globals()->props["top"] = js::Value(top->self);

    if (w.doc->body->tag == "frameset") {
        // Frames one below the other, as tall as the set says; "*" takes what is left.
        std::vector<float> rows;
        float given = 0;
        const std::string list = w.doc->body->value("rows") + ",";
        for (size_t a = 0, b; (b = list.find(',', a)) != std::string::npos; a = b + 1) {
            const std::string r = list.substr(a, b - a);
            rows.push_back(r.find('*') != std::string::npos ? -1 : (float)std::atof(r.c_str()));
            given += std::max(0.f, rows.back());
        }
        float y = w.y;
        size_t i = 0;
        std::vector<Element*> frames;
        w.doc->find(w.doc->body, [&](Element* e) { if (e->tag == "frame") frames.push_back(e); return false; });
        for (Element* e : frames) {
            w.frames.emplace_back(new Window());
            Window& f = *w.frames.back();
            f.parent = &w;
            f.name = e->value("name").empty() ? e->id() : e->value("name");
            f.y = y;
            const float r = i < rows.size() ? rows[i] : -1;
            f.h = std::max(0.f, std::min(r >= 0 ? r : w.h - given, w.y + w.h - y));
            y += f.h;
            i++;
        }
        // Each needs the others' names, so they are all there before the first one runs.
        i = 0;
        for (Element* e : frames) load(*w.frames[i++], resolve(w.path, e->value("src")));
    }
    for (const Document::Script& s : w.doc->scripts) run(w, s.source);
    if (w.doc->body->has("onload")) run(w, w.doc->body->value("onload"));
}

void Browser::open(const std::string& path) {
    top_.reset(new Window());
    field_ = nullptr;
    over_ = nullptr;
    over_in_ = nullptr;
    load(*top_, path);
    pending();
}

// Pages the scripts asked for, once they have finished. A new page may ask for another at once.
void Browser::pending() {
    for (int round = 0; round < 4 && top_; round++) {
        Window* w = nullptr;
        if (!top_->go.empty()) w = top_.get();
        else for (auto& f : top_->frames) if (!f->go.empty()) { w = f.get(); break; }
        if (!w) return;
        const std::string to = w->go;
        if (host_.refuses(to)) w->go.clear();
        else load(*w, to);
    }
}

void Browser::step(float ms) {
    if (!top_) return;
    std::vector<Window*> windows{top_.get()};
    for (auto& f : top_->frames) windows.push_back(f.get());
    for (Window* w : windows) {
        // Timers set by these run from the next step on.
        std::vector<Window::Timer> due;
        for (auto& t : w->timers) t.left -= ms;
        for (size_t i = 0; i < w->timers.size();) {
            if (w->timers[i].left <= 0.5f) {          // nine frames are 150 ms, rounding errors and all
                due.push_back(w->timers[i]); w->timers.erase(w->timers.begin() + (std::ptrdiff_t)i); }
            else i++;
        }
        for (const auto& t : due) { if (t.fn) call(*w, t.fn); else run(*w, t.code); }
    }
    pending();
}

namespace {
// Whether pointing at e or pressing it comes to anything.
bool answers(Element* e) {
    if (e->field()) return true;
    for (; e; e = e->parent)
        if ((e->tag == "a" && e->has("href")) || e->has("onclick") || e->has("onmousedown") || e->has("onmouseover")) return true;
    return false;
}
}  // namespace

Element* Browser::under(float x, float y, Window*& in) {
    in = nullptr;
    if (!top_ || x < 0 || x >= kWidth || y < 0 || y >= kHeight) return nullptr;
    in = top_.get();
    for (auto& f : top_->frames) if (y >= f->y && y < f->y + f->h) in = f.get();
    // The topmost thing that does something. The console's pages lay empty table cells over their
    // arrows and still count on the arrows being pressed.
    Element* top = nullptr;
    for (size_t i = in->hits.size(); i-- > 0;) {
        const Hit& h = in->hits[i];
        if (x < h.x || x >= h.x + h.w || y - in->y < h.y || y - in->y >= h.y + h.h) continue;
        if (answers(h.e)) return h.e;
        if (!top) top = h.e;
    }
    return top;
}

// The handlers of an element and of everything around it.
void Browser::dispatch(Window& w, Element* target, const char* handler) {
    std::vector<std::string> code;
    for (Element* e = target; e; e = e->parent) if (e->has(handler)) code.push_back(e->value(handler));
    for (const std::string& c : code) run(w, c);
}

void Browser::pointer(bool on, float x, float y) {
    update();
    Window* in = nullptr;
    Element* e = on ? under(x, y, in) : nullptr;
    if (e == over_ && (!e || in == over_in_)) return;
    Element* was = over_;
    Window* was_in = over_in_;
    over_ = e;
    over_in_ = e ? in : nullptr;
    if (was) dispatch(*was_in, was, "onmouseout");
    if (over_) dispatch(*over_in_, over_, "onmouseover");
    pending();
}

void Browser::click() {
    if (!over_ || !over_in_) return;
    Window& w = *over_in_;
    Element* link = over_;
    while (link && !(link->tag == "a" && link->has("href"))) link = link->parent;
    const std::string href = link ? link->value("href") : "", target = link ? link->value("target") : "";
    field_ = over_->field() && !over_->has("readonly") ? over_ : nullptr;
    // The console sends mouse-up at once with the press and again when A is let go: the pages'
    // held arrows count on it to repeat.
    dispatch(w, over_, "onmousedown");
    dispatch(w, over_, "onmouseup");
    dispatch(w, over_, "onclick");
    if (lower(href).compare(0, 11, "javascript:") == 0) {      // a link may run a script instead
        const std::string code = href.substr(11);
        if (code.compare(0, 4, "void") != 0) run(w, code);
    } else if (!href.empty() && href[0] != '#') {
        Window& to = target == "_top" || target == "_parent" ? w.top() : w;
        to.go = resolve(w.path, href);
    }
    pending();
}

void Browser::release() {
    if (!over_ || !over_in_) return;
    dispatch(*over_in_, over_, "onmouseup");
    pending();
}

bool Browser::field(std::string& value, int& most) const {
    if (!field_) return false;
    value = field_->typed();
    most = std::atoi(field_->value("maxlength").c_str());
    return true;
}

void Browser::set_field(const std::string& value) {
    if (field_) field_->set("value", js::Value(value));
}

void Browser::key(int code) {
    if (!top_) return;
    std::vector<Window*> windows{top_.get()};
    for (auto& f : top_->frames) windows.push_back(f.get());
    for (Window* w : windows) {
        if (!w->doc) continue;
        js::Obj* event = w->js->make();
        event->props["keyCode"] = js::Value(code);
        w->js->globals()->props["event"] = js::Value(event);
        const auto f = w->document->props.find("onkeydown");
        if (f != w->document->props.end() && f->second.type == js::Value::kObject) call(*w, f->second.obj);
        else if (w->doc->body->has("onkeydown")) run(*w, w->doc->body->value("onkeydown"));
    }
    pending();
}

void Browser::update() {
    if (!top_ || !top_->doc) return;
    std::vector<Window*> windows;
    if (top_->frames.empty()) windows.push_back(top_.get());
    else for (auto& f : top_->frames) windows.push_back(f.get());
    for (Window* w : windows) {
        if (!w->doc || (!w->doc->changed && !dirty_)) continue;
        w->doc->changed = false;
        Area a = render(*w->doc, fonts_, pictures_, w->image, w->painted, w->hits, (int)w->h);
        const int down = (int)w->y;                   // a frame's picture goes this far down the page
        a.y1 = std::min(a.y1, kHeight - down);
        if (a.empty()) continue;
        for (int y = a.y0; y < a.y1; y++)
            std::memcpy(&page_.rgba[((size_t)(y + down) * kWidth + a.x0) * 4], &w->image.rgba[((size_t)y * kWidth + a.x0) * 4], (size_t)(a.x1 - a.x0) * 4);
        a.y0 += down; a.y1 += down;
        changed_.add(a);
        drawn_++;
    }
    dirty_ = false;
}

}  // namespace web
}  // namespace mnw
