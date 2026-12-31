// The settings of a disc's game, a window over its channel's blurred screen: a grid of the settings
// there are; behind "Launch with patches" the options of the Riivolution mods on the SD card, a
// page to each XML file; and behind "Copy disc" the copying of the disc in the drive (disc_copy.h). MeNeWii's own, made of the console's parts: the window, its buttons and its way of coming and
// going from layout/common/dlgwdw.ash, the page arrows from cmnbtn.ash.
#pragma once
#include "disc_copy.h"
#include "riivolution.h"
#include "screen.h"
#include "tr.h"

namespace mnw {

class GameSettings {
public:
    explicit GameSettings(Shared& s);                 // throws Error if the console's files lack something
    // mods: the game is a Wii one, which mods can be for. copy: it is the disc in the drive.
    void open(const riiv::Disc& disc, bool mods, bool copy);
    // A folder's: its name and colour, and removing it. chosen_color() after kColor.
    void open_folder(const std::string& name, int color);
    int chosen_color() const { return color_; }
    bool copying() const { return job_ && !job_->over(); }    // then nothing else should be started
    void drop() { phase_ = kAway; if (job_) job_->cancel(); }    // gone at once
    bool active() const { return phase_ != kAway; }   // then it takes the input and is drawn over the screen
    enum Event { kNone, kClosed, kLaunch, kRename, kDelete, kColor };
    Event step();                                     // one frame
    float shown() const;                              // how far it has come, 0 to 1: the screen behind blurs with it
    void draw();

private:
    enum Page { kList, kPatches, kTarget, kCopy, kDeleting };
    enum Copy { kBusy, kAskReplace, kAskAdd, kTold };     // what the copy's page shows
    enum Phase { kAway, kComing, kUp, kPressed, kGoing };
    // kSwatch + a colour's index in kFolderColors (channel_art.h; at most 16). kOption + its index in the section.
    enum Id { kBack, kPatchesButton, kLaunchButton, kCopyButton, kSdButton, kUsbButton, kCancelButton, kYesButton, kNoButton, kRenameButton, kDeleteButton, kSwatch, kOption = kSwatch + 16 };
    struct Button {
        int id;
        float x, y, width;                            // its middle in layout units; its width before the file's own scale
        std::string label;
        float lettering;                              // of the file's letter size
        float scale = 1;                              // of the whole button: less where many must fit
        bool over = false;
        Play focus, press;
    };
    struct Arrow { bool over = false; Play focus, press; };

    void show(Page page);                             // makes the page's buttons
    void gather();                                    // the pages, from what was read
    void fit();                                       // how the page's options are laid out
    riiv::Option& option(int n);                      // the nth of the page
    std::string label(int n);                         // ... and what it is called there
    void add(int id, float x, float y, float width, const std::string& label, float lettering = 1);
    Mtx place(const Button& b);                       // fits the layout's button to this one, and says where it goes
    Mtx arrow_place(int side);                        // 0 left, 1 right
    bool paged() const { return page_ == kPatches && pages_.size() > 1; }
    void chosen(int id);
    void turn(int by);
    std::string choice(const riiv::Option& o) const;
    void pose();                                      // the window as the file has it this frame, coming or going
    void write(const std::string& text, float x, float y, float size, int column);    // size: of the file's; column: 0 left, 1 middle, 2 right
    void rule(float y) const;                         // a line across the window
    void follow();                                    // the copy's page keeps up with the copy
    void view(Copy what);
    void add_copy();                                  // the copy goes on the menu
    void draw_copy();
    std::string word(Tr what) const;                  // in the console's language
    void fit_text(const std::string& pane, float room);    // makes its letters smaller if a line is wider

    Shared& s_;
    Layout lyt_, arrows_;
    const Anim *in_, *out_, *off_, *on_, *press_;     // the right-hand button's
    const Anim *roll_, *end_[2], *over_[2], *hit_[2]; // the arrows'
    Arrow arrow_[2];
    Play rolling_;
    float words_[2], label_[2];                       // letter sizes, as the files have them
    std::vector<Button> buttons_;
    Page page_ = kList;
    Phase phase_ = kAway;
    Event leaving_ = kClosed;                         // what the window's going means
    int t_ = 0, pressed_ = -1;
    float rise_ = 0, ink_ = 1;                        // how far the window is from its place, and how much it shows
    riiv::Disc disc_;
    riiv::Mods mods_;
    bool read_ = false;                               // the card has been looked through
    struct Sheet {                                    // a page of options
        std::string file, name;                       // the XML file's, and what the page is headed
        std::vector<std::pair<int, int>> options;     // each one's section, and place in it
    };
    std::vector<Sheet> pages_;
    bool crowded_ = false;                            // some page needs columns side by side: "Launch" moves down
    int count_ = 0, columns_ = 1, rows_ = 1;          // of the page on show
    float step_ = 0, small_ = 1;                      // from row to row, and how much its buttons shrink
    int at_ = 0;                                      // the page on show
    std::string trouble_;
    bool mods_offered_ = true, copy_offered_ = false;
    std::string folder_;                              // a folder's name; "": the window is a game's
    int color_ = 0;                                    // the folder's, while its window is open
    bool color_picked_ = false;
    Tex swatch_[16], ring_;
    std::shared_ptr<DiscCopy> job_;
    Copy copy_ = kBusy;
    Tr told_ = Tr::kDiscUnreadable;                   // of kTold
    std::string told_code_;                           // ... and what a disc that would not read gave as why
    int to_ = 0;                                      // the SD card or a USB drive
    u32 copied_for_ = 0;                              // frames since the copying itself began
};

}  // namespace mnw
