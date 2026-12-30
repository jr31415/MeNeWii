#include "sd_view.h"

#include <cmath>

namespace mnw {

namespace {
const char* const kName = "mn_SdcardMenuBanner_a";
const char* const kButtons = "mn_SdcardMenuBanner_bc";
constexpr int kZoom = 28, kZoomFrom = 7, kSelectAt = 10;     // as for a channel on the first screen
constexpr float kNear = 1 - 1 / 4.75f;
constexpr float kWideTile = 170.0f * 608 / 832 / 128;
constexpr int kComes = 21;                            // frames after choosing an arrow until the next one fades in
constexpr int kMsgStart = 2, kMsgTitle = 160, kIconW = 128, kIconH = 96;

float smooth(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }
}  // namespace

SdView::SdView(Shared& s, int& music) : s_(s), music_(music) {}

void SdView::load() {
    if (lyt_) return;
    const Arc arc = s_.files.layout("sdChanTtl");
    std::unique_ptr<Layout> lyt(new Layout(arc, kName, s_.files.fonts)), buttons(new Layout(arc, kButtons, s_.files.fonts));
    appear_ = lyt->anim(std::string(kName) + "_Ch_Fin");
    auto button = [&](const char* hit, const char* group, const char* selected) {
        const std::string n = kButtons;
        return Button{hit, buttons->anim(n + "_FocusBtn_on", group), buttons->anim(n + "_FocusBtnA_off", group), buttons->anim(n + "_SelectBtn_Ac", selected), Play(), Play(), false};
    };
    btn_[0] = button("B_BtnA", "G_FocusBtnA", "G_SelectBtnA");
    btn_[1] = button("B_BtnB", "G_FocusBtnB", "G_SelectBtnB");
    grey_ = buttons->anim(std::string(kButtons) + "_OffBtn", "G_OnOffBtnB");
    if (!appear_ || !grey_) throw Error("the SD card's channel screen is not all there");
    buttons->set_text("T_BtnA", s_.files.text(kMsgTitle));
    buttons->set_text("T_BtnB", s_.files.text(kMsgStart));
    if (Pane* q = buttons->pane("Change")) q->show(false);          // the noise between channels
    if (Pane* q = buttons->pane("N_Fre")) q->show(!s_.proj.wide);   // the rounded edges, one kind for each shape of TV
    for (int i = 0; i < 7; i++) if (Pane* q = buttons->pane(fmt("Picture_%02d", i))) q->show(s_.proj.wide);
    if (!picture_) picture_ = gfx::tex_target(gfx::kW, gfx::kH);
    if (!icon_picture_) icon_picture_ = gfx::tex_target(kIconW, kIconH);
    lyt->set_texture("Ch_Picture", 1, icon_picture_);       // the first texture of each is its shape
    lyt->set_texture("Chm_Picture", 1, icon_picture_);
    lyt_ = std::move(lyt);
    buttons_ = std::move(buttons);
}

void SdView::open(const Mtx& tile) {
    tile_ = tile;
    state_ = kOpening;
    t_ = 0; age_ = change_ = -1;
    icon_.reset();
    for (Button& b : btn_) { b.over = false; b.focus = Play(); b.press = Play(); b.select->apply(20); b.off->apply(8); }
    grey_->apply(10);
    s_.play("WIPL_SE_BT_PUSH");
    if (Sounds* a = s_.sounds) a->stop(music_, 5);
}

void SdView::show(std::shared_ptr<Picture> icon, const std::string& name) {
    icon_ = std::move(icon);
    lyt_->set_text("T_title", name);
    given_ = true;
}

void SdView::change() {
    change_ = 0;
    given_ = false;
}

float SdView::zoom(int t) const {
    if (state_ == kOpening) return smooth((float)(t - kZoomFrom) / kZoom);
    if (state_ == kClosing) return smooth((float)(kZoom + 1 - t) / kZoom);
    return 1;
}

Mtx SdView::camera(float e) const {
    const float s = 1 / (1 - kNear * e);
    return Mtx::scale(s, s) * Mtx::translate(-tile_.m[0][3] * e, -tile_.m[1][3] * e);
}

bool SdView::step(bool input) {
    if (state_ == kOff) return false;
    t_++;
    for (Play* p : {&btn_[0].focus, &btn_[0].press, &btn_[1].focus, &btn_[1].press}) p->next();
    if (age_ >= 0) age_++;
    if (change_ >= 0) {
        change_++;
        if (change_ == kCut) { age_ = -1; if (!given_) icon_.reset(); }
        if (change_ >= kComes && given_) { age_ = 0; change_ = -1; }
    }
    if (state_ == kOpening) {
        if (t_ == kSelectAt) s_.play("WIPL_SE_CH_SELECT");
        if (t_ == kZoomFrom + kZoom + 1) { state_ = kShown; age_ = 0; }
    } else if (state_ == kClosing) {
        if (t_ == 1) btn_[0].press.start(btn_[0].select);
        if (t_ == 2) { s_.play("WIPL_SE_BT_PUSH"); s_.play("WIPL_SE_CH_UNSELECT"); }
        if (t_ == kZoom + 2) {
            state_ = kOff;
            if (Sounds* a = s_.sounds) music_ = a->play("WIPL_BGM_MENU");
            return true;
        }
    } else if (input && change_ < 0) {
        for (Button& b : btn_) {
            const bool greyed = &b == &btn_[1];       // does not answer the pointer
            auto on = [&](const Pointer& p) { return buttons_->hit(b.hit, p.x, p.y, s_.proj); };
            const bool over = !greyed && s_.any(on);
            if (over == b.over) continue;
            b.over = over;
            if (over) { b.focus.start(b.on, 0, 5); s_.hover("WIPL_SE_BT_TARGETTING", on); }
            else b.focus.start(b.off, 0, 8);
        }
        auto on = [&](const Button& b) { return [this, &b](const Pointer& p) { return buttons_->hit(b.hit, p.x, p.y, s_.proj); }; };
        if (s_.pressed(kA, on(btn_[0]))) { state_ = kClosing; t_ = 0; }
        else if (s_.pressed(kA, on(btn_[1]))) s_.play("WIPL_SE_GRAY_BUTTON");
    }
    return false;
}

void SdView::screen() {
    appear_->apply((float)std::max(0, std::min(age_, appear_->frames - 1)));
    for (Button& b : btn_) { b.focus.apply(); if (!b.press.done()) b.press.apply(); }
    lyt_->draw(s_.proj);
    buttons_->draw(s_.proj);
}

void SdView::draw(const std::function<void(const Mtx&, const Mtx&)>& behind) {
    const Projection& p = s_.proj;
    const bool still = state_ == kShown || (state_ == kClosing && !t_);
    const float e = still ? 1 : zoom(t_);
    if (e > 0) {                                      // the icon is drawn small first, to be shown with its mirror image
        gfx::target_begin(kIconW, kIconH, 0xFF);
        Projection small;
        small.cx = kIconW / 2; small.cy = kIconH / 2; small.kx = small.ky = 1;
        if (icon_) icon_->draw(small);
        gfx::target_end(*icon_picture_);
        gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0));
    }
    if (still) { screen(); return; }
    if (e > 0) {
        gfx::target_begin(gfx::kW, gfx::kH, 0xFF);
        screen();
        gfx::target_end(*picture_);
        gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0));
    }
    behind(camera(e), camera(zoom(t_ - 1)));
    gfx::fill(0, 0, gfx::kW, gfx::kH, rgba(0, 0, 0, (int)(255 * e + 0.5f)));
    if (e > 0) {                                      // the screen grows out of the tile, as on the first screen
        const float s = 1 / (1 - kNear * e), u = e * s / 4.75f;
        const float sx = s / 4.75f * (p.wide ? kWideTile + (1 - kWideTile) * u : 1), sy = s / 4.75f;
        const float cx = p.cx + tile_.m[0][3] * (1 - u) * p.kx, cy = p.cy - tile_.m[1][3] * (1 - u) * p.ky;
        const float w = 608 * sx * p.kx, h = 456 * sy * p.ky, x = cx - w / 2, y = cy - h / 2;
        const float uv[4] = {-x / w, -y / h, (gfx::kW - x) / w, (gfx::kH - y) / h};
        gfx::image(*picture_, 0, 0, gfx::kW, gfx::kH, rgba(255, 255, 255, (int)(255 * e + 0.5f)), uv);
    }
}

}  // namespace mnw
