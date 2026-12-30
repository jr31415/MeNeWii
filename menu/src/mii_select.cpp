#include "mii_select.h"

#include <cstring>

#include "keyboard.h"

namespace mnw {

namespace {
const char* const kDatabase = "/shared2/menu/FaceLib/RFL_DB.dat";
// The database: "RNOD", a hundred places of 74 bytes, then a bit that keeps its Miis on this console.
constexpr u32 kPlaces = 100, kMii = 74, kIsolation = 0x1CEC, kRead = 0x1CF0;
constexpr int kRight = 11;                            // the arrows, after the ten faces: left, then right
constexpr float kNameAbove = 50;
}  // namespace

std::string MiiSelect::name(const Bytes& m) {
    std::string out;
    for (size_t i = 2; i + 1 < m.size() && i < 22; i += 2) {
        const u32 c = (u32)m[i] << 8 | m[i + 1];
        if (!c) break;
        put_utf8(out, c);
    }
    return out;
}

bool MiiSelect::read() {
    miis_.clear();
    Bytes db;
    if (!s_.nand.read(kDatabase, db, 0, kRead) || db.size() != kRead || std::memcmp(db.data(), "RNOD", 4)) return false;
    for (u32 i = 0; i < kPlaces; i++) {
        const u8* at = db.data() + 4 + kMii * i;
        bool there = false;
        for (int k = 0x18; k < 0x20; k++) there = there || at[k];          // an empty place has no number
        if (!there || !mii_ok(View(at, kMii))) continue;
        Bytes m(at, at + kMii);
        m[1] &= 0xFE;                                 // not anybody's favourite
        if (db[kIsolation] & 0x80) m[0x21] |= 0x04;   // and not to travel on
        miis_.push_back(std::move(m));
    }
    if (miis_.empty()) return false;
    load();
    ask(0);                                           // so they are there when the window grows
    ask(1);                                           // and the next page before it is wanted
    return lyt_ != nullptr;
}

void MiiSelect::load() {
    if (lyt_) return;
    const std::string name = "my_SelectNigaoe_a";
    std::unique_ptr<Layout> l;
    try { l.reset(new Layout(s_.files.layout("faceSel"), name, s_.files.fonts)); } catch (const Error&) { return; }
    static const char* const kWay[3] = {"", "_b", "_a"};
    for (int w = 0; w < 3; w++) {
        way_[w][0] = l->anim(name + "_NigaoeIn" + kWay[w], "G_All");
        way_[w][1] = l->anim(name + "_NigaoeOut" + kWay[w], "G_All");
        if (!way_[w][0] || !way_[w][1]) return;
    }
    left_ = l->anim(name + "_MoveArwR1", "G_NigaoeAll");    // to the page on the left, everything goes right
    right_ = l->anim(name + "_MoveArwL1", "G_NigaoeAll");
    number_ = l->anim(name + "_PageSwitch", "G_Page");
    loop_ = l->anim(name + "_Loop", "G_ArwRoop");
    for (int i = 0; i < kFaces; i++) {
        on_[i] = l->anim(name + "_NigaoeFoucusIn", fmt("G_Foucus%d", i));
        off_[i] = l->anim(name + "_NigaoeFoucusOut", fmt("G_Foucus%d", i));
    }
    for (int k = 0; k < 2; k++) {
        const std::string g = k ? "G_ArwR" : "G_ArwL";
        arrow_[k][0] = l->anim(name + "_FocusOn", g + "_Focus");
        arrow_[k][1] = l->anim(name + "_FocusOff", g + "_Focus");
        arrow_[k][2] = l->anim(name + "_Select", g + "_Ac");
        arrow_[k][3] = l->anim(name + "_Appear", g + "_End");
        arrow_[k][4] = l->anim(name + "_Lost", g + "_End");
    }
    if (!left_ || !right_) return;
    names_.reset(new Balloons(s_));
    lyt_ = std::move(l);
}

bool MiiSelect::more(int dir) const { return dir < 0 ? page_ > 0 : (page_ + 1) * kFaces < (int)miis_.size(); }

void MiiSelect::ask(int page) {
    for (int i = page * kFaces; i < (page + 1) * kFaces && i < (int)miis_.size(); i++) faces_.icon(miis_[i]);
}

bool MiiSelect::made(int page) {
    bool all = true;
    for (int i = page * kFaces; i < (page + 1) * kFaces && i < (int)miis_.size(); i++) all = (faces_.icon(miis_[i]) != nullptr) && all;
    return all;
}

void MiiSelect::open(Way way) {
    if (!lyt_) return;
    in_ = way_[way][0];
    out_ = way_[way][1];
    shown_ = true;
    closing_ = false;
    page_ = turning_ = t_ = 0;
    loading_ = false;
    std::fill_n(over_, kFaces + 2, false);
    arrow_there_[0] = arrow_there_[1] = false;
    names_->clear();
    fly_.once(in_);
    turn_ = Play();
    number_p_ = Play();
    loop_p_.start(loop_);
    right_->apply(0);
    if (number_) number_->apply(0);
    for (int i = 0; i < kFaces; i++) { face_p_[i] = Play(); if (off_[i]) off_[i]->apply((float)(off_[i]->frames - 1)); }
    for (int k = 0; k < 2; k++) {
        arrow_p_[k] = press_p_[k] = there_p_[k] = Play();
        if (arrow_[k][1]) arrow_[k][1]->apply((float)(arrow_[k][1]->frames - 1));
        if (arrow_[k][3]) there_p_[k].start(arrow_[k][3], 0, 0);            // off the sides
    }
    show_page_number();
    ask(0);
}

void MiiSelect::close() {
    if (!shown_ || closing_) return;
    closing_ = true;
    fly_.once(out_);
    names_->drop();
    for (int k = 0; k < 2; k++) if (arrow_there_[k]) { there_p_[k].once(arrow_[k][4]); arrow_there_[k] = false; }
}

void MiiSelect::show_page_number() { lyt_->set_text("T_Page", fmt("%d", page_ + 1)); }

void MiiSelect::turn(int dir) {
    if (turning_ || !more(dir)) return;
    for (int i = 0; i < kFaces; i++) if (over_[i]) { over_[i] = false; face_p_[i].once(off_[i]); }
    names_->drop();
    s_.play("WIPL_SE_CALENDAR_SCROLL");
    turning_ = dir;
    loading_ = true;
    page_ += dir;
    number_p_.once(number_);
    show_page_number();
    ask(page_);
    if (made(page_)) { loading_ = false; turn_.once(dir < 0 ? left_ : right_); }    // at once, if its faces are there
}

bool MiiSelect::over(int t, const Pointer& p) {
    if (t < kFaces) return !turning_ && page_ * kFaces + t < (int)miis_.size() && lyt_->hit(fmt("B_NigaoeSel%d", t), p.x, p.y, s_.proj);
    const int dir = t == kRight ? 1 : -1;
    return more(dir) && lyt_->hit(t == kRight ? "B_ArwR" : "B_ArwL", p.x, p.y, s_.proj);
}

int MiiSelect::step(bool input) {
    if (!shown_) return -1;
    t_++;
    for (Play* p : {&fly_, &turn_, &number_p_, &loop_p_, &arrow_p_[0], &arrow_p_[1], &press_p_[0], &press_p_[1], &there_p_[0], &there_p_[1]}) p->next();
    for (Play& p : face_p_) p.next();
    names_->step();
    if (closing_) {
        if (fly_.done()) shown_ = false;
        return -1;
    }
    if (fly_.at != fly_.to) return -1;                // still growing

    bool turned = false;
    if (loading_) {                                   // the page sets off once its faces are all made
        if (made(page_)) { loading_ = false; turn_.once(turning_ < 0 ? left_ : right_); }
    } else if (turning_ && turn_.at == turn_.to) {
        turned = true;
    }
    const int was = turned ? turning_ : 0;
    if (turned) {
        turning_ = 0;
        turn_ = Play();
        right_->apply(0);                             // back in the middle, now showing the new page
        if (more(was)) ask(page_ + was);              // the one after is made while this one is looked at
    }
    // The arrows are there when there is a page that way.
    for (int k = 0; k < 2; k++) {
        const bool there = more(k ? 1 : -1);
        if (turning_ || there == arrow_there_[k]) continue;
        arrow_there_[k] = there;
        there_p_[k].once(arrow_[k][there ? 3 : 4]);
    }

    bool now[kFaces + 2] = {};
    if (input) for (const Pointer& p : s_.ptr) if (p.on) for (int t = 0; t < kFaces + 2; t++) if (over(t, p)) { now[t] = true; break; }
    int named = -1;
    for (int t = 0; t < kFaces + 2; t++) {
        if (t < kFaces && now[t]) named = t;
        if (now[t] == over_[t]) continue;
        over_[t] = now[t];
        if (now[t]) s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return over(t, p); });
        if (t < kFaces) face_p_[t].once(now[t] ? on_[t] : off_[t]);
        else arrow_p_[t - kFaces].once(arrow_[t - kFaces][now[t] ? 0 : 1]);
    }
    if (named < 0) names_->drop();
    else {
        const Mtx m = lyt_->world(fmt("NigaoeSel%d", named), s_.proj);
        Balloons::Place at;
        at.x = m.m[0][3];
        at.y = m.m[1][3] + kNameAbove;
        names_->point(name(miis_[page_ * kFaces + named]), at);
    }

    if (!input || turning_) return -1;
    int dir = 0;
    for (int k = 0; k < 2; k++)
        if (s_.pressed(kA, [&](const Pointer& p) { return over(kFaces + k, p); })) { dir = k ? 1 : -1; press_p_[k].once(arrow_[k][2]); }
    u32 held = 0;
    for (const Pointer& p : s_.ptr) held |= p.held;
    // - and + turn the pages, and go on turning while held.
    if (!dir) dir = (s_.down() & kPrev) || (was < 0 && (held & kPrev)) ? -1 : (s_.down() & kNext) || (was > 0 && (held & kNext)) ? 1 : 0;
    if (dir) { turn(dir); return -1; }
    for (int i = 0; i < kFaces; i++)
        if (s_.pressed(kA, [&](const Pointer& p) { return over(i, p); })) { names_->clear(); return page_ * kFaces + i; }
    return -1;
}

void MiiSelect::fill(const char* which, int page) {
    for (int i = 0; i < kFaces; i++) {
        const std::string pane = fmt("NigaoeSel%d%s", i, which);
        Pane* q = lyt_->pane(pane);
        if (!q) continue;
        const int at = page * kFaces + i;
        const Tex face = page >= 0 && at < (int)miis_.size() ? faces_.icon(miis_[at]) : nullptr;
        q->gone = !face;                              // the empty place behind it stays
        if (face) lyt_->set_texture(pane, 0, face);
    }
}

void MiiSelect::draw() {
    if (!shown_) return;
    const Projection& p = s_.proj;
    fly_.apply();
    number_p_.apply();
    loop_p_.apply();
    for (const Play& f : face_p_) f.apply();
    turn_.apply();
    for (int k = 0; k < 2; k++) { there_p_[k].apply(); arrow_p_[k].apply(); press_p_[k].apply(); }
    // While a page is on its way the old one is still in the middle, and the new one beside it.
    fill("", page_ - turning_);
    fill("_01", turning_ < 0 ? page_ : -1);
    fill("_02", turning_ > 0 ? page_ : -1);

    lyt_->draw_only("Mask_00", p);
    Pane &mask = lyt_->at("Mask_00"), &arrows = lyt_->at("N_TopBtn"), &cut = lyt_->at("N_Cut_00");
    const Mtx m = lyt_->world("N_Cut_00", p);
    const float middle = p.cx + m.m[0][3] * p.kx, half = cut.srt[Pane::W] / 2 * m.m[0][0] * p.kx;
    const int x0 = (int)(middle - half + 0.5f), x1 = (int)(middle + half);
    mask.show(false);
    arrows.show(false);
    if (x1 > x0) {                                    // pages slide past within the window only
        gfx::scissor(x0, 0, x1 - x0, gfx::kH);
        lyt_->draw(p);
        gfx::scissor_off();
    }
    arrows.show(true);
    mask.show(true);
    lyt_->draw_only("N_TopBtn", p);
    names_->draw();
}

}  // namespace mnw
