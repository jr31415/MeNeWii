#include "menu.h"

namespace mnw {

namespace {
std::vector<Slot> load_slots(Shared& s) {
    std::vector<Slot> v(kSlots);
    const std::vector<Channel> all = find_channels(s.nand, s.set.language);
    const std::vector<int> at = arrange(s.nand, all, kSlots);
    for (int k = 0; k < kSlots; k++) {
        if (at[k] == kDiscDrive) {
            v[k].kind = Slot::kDisc;
            v[k].icon = std::make_shared<Picture>(s.files.layout("diskThum"), "my_DiskCh_b", s.set.language, s.files.fonts);
            v[k].icon->seek(5);                       // it has been turning since the screen was set up
        }
        if (at[k] < 0) continue;
        const Channel& c = all[at[k]];
        v[k].kind = Slot::kChannel;
        v[k].ch = std::make_shared<Channel>(c);
        try { v[k].icon = std::make_shared<Picture>(std::make_shared<Archive>(load_part(s.nand, c, c.icon)), "icon", s.set.language, s.files.fonts); }
        catch (const Error&) {}                       // the channel stays usable without its picture
        if (Picture* p = v[k].icon.get()) if (p->scripted && p->clips.size() > 1) {     // what these programs do without data from the internet
            bool intro = ends_with(p->layout.anim_files().back(), "_start");
            p->clips = {intro ? p->clips.back() : p->clips.front()};
            p->clips[0].at = intro ? 1 : -22;         // they get going once the screen has appeared
            if (c.code.compare(0, 3, "HAB") == 0) {
                p->clips[0].len = 630;
                static const char kTitle[] = "JEGFSIN";                                         // the name is there once per language
                int l = s.set.language >= 0 && s.set.language < 7 ? s.set.language : 1;
                for (Pane& q : p->layout.panes) if (q.name.compare(0, 8, "P_title_") == 0) q.show(q.name.size() > 8 && q.name[8] == kTitle[l]);
            }
        }
    }
    return v;
}
}  // namespace

Menu::Menu(Shared& s, bool health) : s_(s) { if (health) health_.reset(new HealthScreen(s)); }

void Menu::load() {
    sounds.reset(new Sounds(s_.files.file("sound/iplsound.brsar")));                          // first: the notice already needs one
    sounds->mono = s_.set.mono;
    s_.sounds = sounds.get();
    cursors_.reset(new Cursors(s_));
    slots = load_slots(s_);
    main.reset(new MainScreen(s_, slots));
    channel.reset(new ChannelScreen(s_, *main, music_));
    loaded_ = true;
}

void Menu::step() {
    if (s_.down() & kHome) leave = Leave::kHomebrew;
    if (health_) {
        if (black_ || health_->step()) black_++;
        if (black_ < 56 || !loaded_) return;          // the console takes this long to put up the first screen
        health_.reset();
    }
    if (!loaded_) return;
    if (before_ < 3) {                                // the music begins a moment before the picture
        if (!before_++) { s_.play("WIPL_SE_WII_START"); music_ = s_.play("WIPL_BGM_MENU"); }
        return;
    }
    if (!fade_.len) { fade_.in(20); return; }
    const bool clear = !fade_.busy();
    fade_.step();
    const bool away = channel->active(), shown = channel->shown();
    const MainScreen::Choice choice = main->step(clear && !away, shown, shown && channel->changing());
    if (away) {
        if (channel->step() == ChannelScreen::kStart) { leave = Leave::kTitle; title = channel->title(); }
        if (choice == MainScreen::kEarlier || choice == MainScreen::kLater) {
            const int at = main->neighbour(main->chosen, choice == MainScreen::kEarlier ? -1 : 1);
            main->choose(at);
            channel->change(slots[at], at);
        }
    } else if (choice == MainScreen::kOpen) {
        const Slot& s = slots[main->chosen];
        channel->open(s, main->chosen);
    }
}

void Menu::draw() {
    gfx::scene_begin(0xFF);
    if (health_) { if (!black_) health_->draw(); return; }
    if (!loaded_ || !fade_.len) return;
    if (channel->active()) channel->draw();
    else { main->draw(); main->draw_balloons(); }
    fade_.draw();
}

}  // namespace mnw
