#include "board_screen.h"

#include <algorithm>
#include <cmath>

#include "mail.h"

namespace mnw {

namespace {
const char* const kBtn = "my_IplTop_e";
// The button's own animation and the board's way to the next screen start on the same frame.
constexpr int kOpened = 38;                           // frames until the board answers
constexpr int kArrowsIn = 20;                         // the arrows start in while the bar is still turning
constexpr int kArrowsBack = 26;                       // the channels' arrows return
constexpr int kSheetLater = 6;                        // coming back, the channels start this much after the button
constexpr int kClosed = 40;
// Coming back to the day, the parts do not all move at once; measured in the real one.
constexpr int kBackdropOut = 20, kCardsBackdropOut = 22;  // the striped sheet lifts
constexpr int kCardsLeave = 2, kBarBack = 8;              // after "Back" below the three cards
constexpr int kCardsArrows = 22, kCardsDone = 48;
constexpr int kCalendarLater = 1;
// Opening a note: the sound comes at once, the picture a little after. The bar leaves, then "Back" and the bin come.
constexpr int kNoteMoves = 4, kBackIn = 18, kNoteUp = 33;
// Closing it, "Back" flashes first; then the view goes, the bin and "Back" with it, and the day's bar returns.
constexpr int kViewGoes = 22, kNoteArrows = 21, kDayBar = 36, kNoteDown = 49;
constexpr int kNoteFree = 39;                         // the note is back in its place and answers the pointer again
// The bin: it flashes, then leaves with "Back" and the question comes. After "Quit" the two return.
constexpr int kBinGoes = 21, kAsks = 36, kBinBackUp = 14;
// A letter's photo: it sets off this long after its press, and "Back" flashes first on the way down.
constexpr int kZoomGoes = 3, kZoomComes = 23;
constexpr int kErasedUp = 19;                           // after "OK", once the question has gone
constexpr int kPaste = 1;                             // a new day's first note comes this long after its page sets off
constexpr int kCalendarUp = 40, kChooserUp = 40;      // frames until they answer
// A day picked: when the bar with "Back" turns, when the arrows go and when the calendar does.
constexpr int kPickedBar = 20, kPickedArrows = 28, kPickedGoes = 31;
constexpr int kBarTurns = 26;                          // of the bar's way back, the part in which "Back" leaves
// Writing a memo, measured on the console. After its card is pressed: the cards and their "Back" go,
// the sheet grows, then "Back" and "Post" come.
constexpr int kCardsGo = 1, kSheetComes = 2, kButtonsIn = 23, kWriting = 36;
// The sheet's buttons make way for the keyboard, and are on their way back while it is still going.
constexpr int kButtonsAway = 7, kButtonsReturn = 10;
// "Back": the sheet shrinks into its card, the two buttons go, the cards' "Back" returns.
constexpr int kSheetBack = 11, kCardsReturn = 13, kButtonsOut = 31, kChooserBack = 46, kChooserAgain = 61;
// "Post": the sheet goes, the buttons, the day's bar returns, the striped sheet lifts, the arrows.
constexpr int kSent = 6, kSentButtonsOut = 26, kSentBar = 46, kSentBackdrop = 78, kSentArrows = 78, kSentDone = 98;
constexpr int kMemoMost = 1023;                       // characters: what the console's writer holds
// A letter. After its card: as for a memo, then "Back" returns and the Address Book slides in.
constexpr int kLetterBack = 16, kBookComes = 20;
constexpr int kNamed = 7;                             // after the book has gone, the sheet says who it is for
// "Back" from the book, once it has gone: "Back" leaves, the sheet shrinks, the cards and their "Back" return.
constexpr int kNoneBarGoes = 2, kNoneShrinks = 8, kNoneCards = 10, kNoneBarComes = 18, kNoneDone = 34;
// "Reply", once the line has been tried: the letter pales and the sheet comes down, says who it is for, the
// note's buttons go and "Quit" and "Send" come (the bar at twice its pace). For someone no longer in the
// book it says so instead.
constexpr int kReplyVeil = 2, kReplyNamed = 21, kReplyGo = 22, kReplyAsks = 22, kReplyWords = 31, kReplyUp = 38;
// "Quit": the sheet goes (at once, and quickly), the letter comes back, then the buttons; after that dialog
// the sheet takes its time.
constexpr int kQuitVeil = 13, kQuitBar = 12, kQuitWords = 28, kQuitDone = 41;
// "Add a Mii": the buttons slide away, "Back" returns, and the window grows. Afterwards the one button
// goes and both come back; after "Back" that waits for the button to have shown the press.
constexpr int kMiiBarGoes = 2, kMiiBackComes = 15, kMiiGrows = 24, kMiiPressed = 20, kMiiBothCome = 13, kMiiGone = 26;
// "Send" below a photo: the sheet comes down as for a reply and takes the picture; the two buttons go, the
// book slides in, and its "Back" comes.
constexpr int kPhotoOn = 18, kPhotoBarGoes = 20, kPhotoBook = 23, kPhotoBookBack = 12;
// Back to the large photo from the book, from the sheet ("Quit"), and after "Send".
// (From the book: once it has gone, "Back" leaving and the sheet shrinking as for a letter, then these.)
constexpr int kNoneSheetGoes = 10, kNoneUnveil = 29, kNoneButtons = 19, kNoneBackUp = 37;
constexpr int kPhotoQuitSheet = 1, kPhotoQuitVeil = 13, kPhotoQuitBar = 14, kPhotoQuitButtons = 30, kPhotoQuitDone = 43;
constexpr int kStrangerSheet = 2, kStrangerBar = 3, kStrangerVeil = 28, kStrangerWords = 21, kStrangerDone = 35;
// "Send" on an answer: the buttons change quickly, the letter returns after "Sending message...".
constexpr int kRepliedBar = 10, kRepliedWords = 22, kRepliedVeil = 121, kRepliedDone = 137;
// From a friend's card: the sheet drops in with "Back" and "Send", then says who it is for.
constexpr int kDropNamed = 20, kDropUp = 22;
// "Send": the sheet's own animation is the sheet, the envelope and the window; then the board as for a memo.
constexpr int kMailSent = 1, kMailButtonsOut = 18, kMailBar = 36, kMailBackdrop = 232, kMailArrows = 232, kMailDone = 256;

// Days since 1 March of year 0, and back again.
long day_number(int y, int m, int d) {
    y -= m <= 2;
    const long era = y / 400, yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}
Clock date_of(long n) {
    const long era = n / 146097, doe = n - era * 146097;
    const long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    Clock c;
    c.day = (int)(doy - (153 * mp + 2) / 5 + 1);
    c.month = (int)(mp < 10 ? mp + 3 : mp - 9);
    c.year = (int)(yoe + era * 400) + (c.month <= 2);
    c.weekday = (int)((n + 3) % 7);                   // 0 is Sunday
    return c;
}
long month_start(int month) { return day_number(month / 12, month % 12 + 1, 1); }
}  // namespace

BoardScreen::BoardScreen(Shared& s)
    : s_(s), faces_(s), miis_(s, faces_), notes_(s, faces_), memo_(s, &faces_), letter_(s, &faces_), write_(s, &faces_), post_(s, &faces_), keys_(s),
      book_(s, keys_, ask_, miis_, faces_,
            {[this](float from, float to) { change_p_.start(change_, from, to); },
             [this](bool shown) { arrows(shown); },
             [this](bool back) {
                 mail_p_.once(back ? from_book_ : to_book_);
                 grow_p_[2] = Play();                        // the card's swelling would hold it back
             },
             [this](const std::string& back, const std::string& right) {
                 btn_->set_text("T_Add", back);
                 btn_->set_text("T_CalAdd_R", right);
                 book_right_ = !right.empty();
             }}),
      ask_(s) {}

std::vector<Letter> BoardScreen::letters(long day) {
    const Clock d = date_of(day);
    return store_.day(d.year, d.month, d.day);
}

int BoardScreen::count_today() {
    try {
        if (!store_.open(s_.nand)) return 0;
        return (int)store_.day(s_.clock.year, s_.clock.month, s_.clock.day).size();
    } catch (const Error&) { return 0; }
}

void BoardScreen::load() {
    if (bar_) return;
    const Arc board = s_.files.layout("board"), buttons = s_.files.layout("cmnBtn"), calendar = s_.files.layout("calendar"), choice = s_.files.layout("mladsel");
    auto make = [&](const Arc& a, const char* name) { return std::unique_ptr<Layout>(new Layout(a, name, s_.files.fonts)); };
    std::unique_ptr<Layout> bar = make(board, "my_IplTop_c");
    btn_ = make(buttons, kBtn);
    // The file has the chooser's longer half of the bar 7 units into the other half and 5 units off its line.
    // The Wii Menu draws the two joined and level, as the calendar's pair (a4) is.
    if (Pane* q = btn_->pane("BtnL_a6_1")) { q->srt[Pane::X] = -33; q->srt[Pane::Y] = 0; }
    back_ = make(board, "my_BbsMask_a");
    cal_ = make(calendar, "my_IplTop_g");
    place_ = make(calendar, "my_IplTop_f");
    mail_ = make(choice, "my_Mail_a");
    balloons_.reset(new Balloons(s_));

    scroll_ = bar->anim_only("my_IplTop_c", {"N_TopBack"});
    change_ = btn_->anim(kBtn, "G_SeenChange");
    mail_new_ = btn_->anim(kBtn, "G_BbsSignal");
    back_in_ = back_->anim("my_BbsMask_a_MaskIn");
    back_out_ = back_->anim("my_BbsMask_a_MaskOut");
    loop_ = btn_->anim(kBtn, "G_ArwRoop");
    end_l_ = btn_->anim(kBtn, "G_ArwL_End"); end_r_ = btn_->anim(kBtn, "G_ArwR_End");
    ac_l_ = btn_->anim(kBtn, "G_ArwL_Ac"); ac_r_ = btn_->anim(kBtn, "G_ArwR_Ac");
    cal_b_ = {btn_->anim(kBtn, "G_Cal"), Play(), 1900, 1906, 1930, 1938, 2000, 2020};
    add_b_ = {btn_->anim(kBtn, "G_Add"), Play(), 3900, 3906, 3930, 3938, 4000, 4020};
    wii_b_ = {btn_->anim(kBtn, "G_Ch"), Play(), 5900, 5906, 5930, 5938, 6000, 6020};
    calback_ = {btn_->anim(kBtn, "G_CalExit"), Play(), 2900, 2906, 2930, 2938, 3000, 3020};
    addback_ = {btn_->anim(kBtn, "G_AddExit"), Play(), 4900, 4906, 4930, 4938, 5000, 5020};
    bin_b_ = {btn_->anim(kBtn, "G_Dust"), Play(), 2900, 2909, 2930, 2938, 2800, 2820};
    post_b_ = {btn_->anim(kBtn, "G_Cmn_R"), Play(), 2900, 2906, 2930, 2938, 3000, 3020};
    arw_l_ = {btn_->anim(kBtn, "G_ArwL_Focus"), Play(), 10600, 10612, 10800, 10812, 0, 0};
    arw_r_ = {btn_->anim(kBtn, "G_ArwR_Focus"), Play(), 10600, 10612, 10800, 10812, 0, 0};

    sheet_ = cal_->anim("my_IplTop_g", "G_All");
    week_ = cal_->anim("my_IplTop_g", "G_Yobi");
    ink_ = place_->anim_only("my_IplTop_f", {"T_Cal"});
    paper_ = place_->anim_only("my_IplTop_f", {"W_Cal"});
    mark_ = place_->anim_only("my_IplTop_f", {"Info_a"});
    swell_ = place_->anim_only("my_IplTop_f", {"N_CalDay_r"});
    flash_ = place_->anim_only("my_IplTop_f", {"Cal_Ac"});

    mail_in_ = mail_->anim("my_Mail_a_SelectIn");
    mail_out_ = mail_->anim("my_Mail_a_SelectOut");
    to_book_ = mail_->anim("my_Mail_a_AdressIn", "G_AdressInOut");
    from_book_ = mail_->anim("my_Mail_a_AdressOut", "G_AdressInOut");
    static const char* const kPart[3] = {"Mail", "Letter", "Adress"};
    for (int i = 0; i < 3; i++) {
        grow_[i] = mail_->anim(std::string("my_Mail_a_") + kPart[i] + "FoucusIn", std::string("G_") + kPart[i] + "Foucus");
        shrink_[i] = mail_->anim(std::string("my_Mail_a_") + kPart[i] + "FoucusOut", std::string("G_") + kPart[i] + "Foucus");
    }
    for (int i = 0; i < 2; i++) {
        pick_[i] = mail_->anim(std::string("my_Mail_a_") + kPart[i] + "In");
        unpick_[i] = mail_->anim(std::string("my_Mail_a_") + kPart[i] + "Out");
    }
    if (!scroll_ || !change_ || !sheet_ || !week_ || !ink_ || !paper_ || !swell_ || !mail_in_ || !mail_out_) return;
    if (!pick_[0] || !pick_[1] || !unpick_[0] || !unpick_[1]) return;

    btn_->anim(kBtn)->apply(0);
    change_->apply(1000);
    for (const auto& g : {std::make_pair("G_Set", 6900), std::make_pair("G_Bbs00", 900)}) if (const Anim* a = btn_->anim(kBtn, g.first)) a->apply((float)g.second);
    back_in_->apply(0);
    sheet_->apply(1000);
    mail_in_->apply(0);
    btn_->set_text("T_CalExit", s_.files.text(35));
    btn_->set_text("T_Dust", s_.files.text(40));
    btn_->set_text("T_Add", s_.files.text(35));
    btn_->set_text("T_CalAdd_R", s_.files.text(36));
    mail_->set_text("T_Mail", s_.files.text(133));
    mail_->set_text("T_Adress", s_.files.text(134));
    for (int d = 0; d < 3; d++) if (Pane* q = cal_->pane(std::string("N_CalPos_") + char('a' + d))) q->hook = [this, d](const Mtx& m, float a) { sheet(d, m, a); };
    // The week's names, by where they stand on each sheet.
    static const char* const kNames[3][7] = {
        {"TextBox_00", "TextBox_01", "TextBox_02", "TextBox_03", "TextBox_04", "TextBox_05", "TextBox_06"},
        {"TextBox_08", "TextBox_09", "TextBox_10", "TextBox_11", "TextBox_12", "TextBox_13", "TextBox_07"},
        {"TextBox_16", "TextBox_17", "TextBox_18", "TextBox_19", "TextBox_20", "TextBox_14", "TextBox_15"}};
    for (int d = 0; d < 3; d++) for (int c = 0; c < 7; c++) cal_->set_text(kNames[d][c], s_.files.text(110 + (monday_first() ? c : (c + 6) % 7)));
    week_->apply(monday_first() ? 1.0f : 0.0f);
    notes_.load(board);
    memo_.load(board, "my_Memo_a");
    letter_.load(board, "my_LetterL");
    write_.load(board, "my_Memo_a", true);
    post_.load(s_.files.layout("sofkeybd"), "my_LetterL", true);
    keys_.load();                                     // now, so that the player is not kept waiting later
    miis_.load();
    book_.load(board);
    if (scroll_) { scroll_->apply(20); page_ = std::fabs(bar->at("N_TopBack").srt[Pane::X]); scroll_->apply(0); }
    bar_ = std::move(bar);
}

bool BoardScreen::open(MainScreen& main) {
    try { load(); } catch (const Error&) { bar_.reset(); }
    if (!bar_) return false;
    main_ = &main;
    day_ = 0;
    turning_ = turning_month_ = 0;
    from_card_ = replying_ = photo_send_ = false;
    holder_ = -1;
    pressed_place_ = -1;
    arrows_shown_ = false;
    std::fill_n(over_, (int)kTargets, false);
    balloons_->clear();
    scroll_p_ = back_p_ = acl_p_ = acr_p_ = sheet_p_ = mail_p_ = flash_p_ = Play();
    for (Play& p : grow_p_) p = Play();
    for (Play& p : place_p_) p = Play();
    for (Btn* b : {&cal_b_, &add_b_, &wii_b_, &calback_, &addback_, &post_b_, &arw_l_, &arw_r_}) b->p.start(b->a, b->on0, b->on0);
    loop_p_.start(loop_, 10000, 10055, true);
    endl_p_.start(end_l_, 10110, 10110); endr_p_.start(end_r_, 10160, 10160);
    bar_->at("N_TopBack").srt[Pane::X] = 0;
    set_dates();
    store_.open(s_.nand);                             // read afresh: messages may have come in
    notes_.show(letters(day_number(s_.clock.year, s_.clock.month, s_.clock.day)));
    enter(kOpening);
    change_p_.start(change_, 1000, 1028);
    main_->leave_for_board();
    return true;
}

void BoardScreen::enter(Mode mode) { mode_ = mode; t_ = 0; }

u32 BoardScreen::seconds_now() const {
    const Clock& c = s_.clock;
    const long days = day_number(c.year, c.month, c.day) - day_number(2000, 1, 1);
    return (u32)days * 86400 + c.hour * 3600 + c.minute * 60 + c.second;
}

// Either button let go puts the note down.
void BoardScreen::carry(bool input) {
    const Pointer& p = s_.ptr[holder_];
    if (p.on) notes_.carry((p.x - grab_x_) / s_.proj.kx, (grab_y_ - p.y) / s_.proj.ky);
    if (input && (p.held & ~p.classic & (kA | kB)) == (kA | kB)) return;
    holder_ = -1;
    s_.play("WIPL_SE_BOARD_RELEASE");
    if (const Letter* moved = notes_.drop()) store_.move(*moved, s_.clock, seconds_now(), s_.patch_file);
}

// The open message is struck out of the store, and the view of it goes as it does for "Back".
void BoardScreen::erase() {
    if (store_.remove(notes_.letter(opening_), s_.patch_file)) notes_.remove(opening_);
    else notes_.put_back();                               // it could not be erased: there it still is
    s_.play("WIPL_SE_BOARD_DUMP");
    read_->close();
    back_p_.once(back_out_);
    arrows(true);
    change_p_.start(change_, 3226, 3239);
    enter(kErase);
}

// Somewhere on the board, anywhere in the part of it the console uses for what comes in.
void BoardScreen::post() {
    const Clock d = date_of(day_number(s_.clock.year, s_.clock.month, s_.clock.day) + day_);
    chance_ = chance_ * 1103515245 + seconds_now() * 2654435761u + (u32)t_ * 40503 + 12345;
    const float x = -230.0f + (chance_ >> 16) % 461, y = -80.0f + (chance_ >> 4) % 261;
    posted_.clear();
    if (!store_.post(text_, d.year, d.month, d.day, x, y, s_.clock, seconds_now(), s_.patch_file, &posted_, write_.face())) posted_.clear();
}

void BoardScreen::set_dates() {
    const long today = day_number(s_.clock.year, s_.clock.month, s_.clock.day);
    static const char* const kPanes[3] = {"T_Day_a", "T_Day_b", "T_Day_c"};
    for (int i = 0; i < 3; i++) bar_->set_text(kPanes[i], main_->date_text(date_of(today + day_ + i - 1)));
}

int BoardScreen::first_column(long first) const { return (date_of(first).weekday + (monday_first() ? 6 : 0)) % 7; }

void BoardScreen::set_months() {
    static const char* const kPanes[3] = {"T_CalMonth_a", "T_CalMonth_b", "T_CalMonth_c"};
    for (int d = 0; d < 3; d++) {
        const int m = month_ + d - 1, year = m / 12;
        const std::string name = s_.files.text(118 + m % 12);
        // On a Japanese or Korean console the month's name begins with the word for the year.
        cal_->set_text(kPanes[d], s_.set.region == 0 || s_.set.region == 4 ? fmt("%d%s", year, name.c_str()) : fmt("%s %d", name.c_str(), year));
    }
}

void BoardScreen::arrows(bool shown) {
    if (shown == arrows_shown_) return;
    arrows_shown_ = shown;
    endl_p_.start(end_l_, shown ? 10150 : 10100, shown ? 10160 : 10110);
    endr_p_.start(end_r_, shown ? 10150 : 10100, shown ? 10160 : 10110);
}

BoardScreen::Btn* BoardScreen::button(int t) {
    return t == kCal ? &cal_b_ : t == kAdd ? &add_b_ : t == kWii ? &wii_b_ : t == kCalBack ? &calback_ : t == kAddBack ? &addback_ : t == kBin ? &bin_b_ : t == kSend ? &post_b_ : t == kArwL ? &arw_l_ : t == kArwR ? &arw_r_ : nullptr;
}

bool BoardScreen::under(int t, const Pointer& p) {
    const bool day = mode_ == kDay, cal = mode_ == kCalendar, choice = mode_ == kChooser;
    const char* pane = nullptr;
    switch (t) {
    case kCal: if (day) pane = "B_Cal"; break;
    case kAdd: if (day) pane = "B_Add"; break;
    case kWii: if (day) pane = "B_Ch"; break;
    case kArwL: if (day || cal || ((mode_ == kBook || mode_ == kChoose) && book_.arrows_live())) pane = "B_ArwL"; break;
    case kArwR: if (day || cal || ((mode_ == kBook || mode_ == kChoose) && book_.arrows_live())) pane = "B_ArwR"; break;
    case kCalBack: if (cal || (mode_ == kNote && (zoom_ == kOnSheet || zoom_ == kZoomed)) || (mode_ == kWrite && replying_) || mode_ == kMiiUp || (mode_ == kBook && book_.mii_up())) pane = "B_CalExit"; break;
    case kAddBack: if (choice || (mode_ == kWrite && !replying_) || ((mode_ == kBook || mode_ == kChoose) && book_.back_there())) pane = "B_AddExit"; break;
    case kSend: if (mode_ == kWrite || (mode_ == kBook && book_.right_there()) || (mode_ == kNote && (zoom_ == kZoomed || (zoom_ == kOnSheet && replyable_)))) pane = "B_Add_R"; break;
    case kPaper: return mode_ == kWrite && !under(kAddBack, p) && !under(kCalBack, p) && !under(kSend, p) && !under(kNigaoe, p) && writer_->on_paper(p);
    case kNigaoe: return mode_ == kWrite && !under(kAddBack, p) && !under(kCalBack, p) && !under(kSend, p) && writer_->on_face(p);
    case kBin: if (mode_ == kNote && zoom_ == kOnSheet && kind_ != Letter::kCard) pane = "B_Dust"; break;
    case kMemo: return choice && mail_->hit("B_MailIn", p.x, p.y, s_.proj);
    case kLetter: return choice && mail_->hit("B_LetterIn", p.x, p.y, s_.proj);
    case kAddress: return choice && mail_->hit("B_AdressIn", p.x, p.y, s_.proj);
    default: {
        if (!cal) return false;
        const int i = t - kPlace0;
        const long first = month_start(month_);
        const int at = i - first_column(first);
        if (at < 0 || at >= (int)(month_start(month_ + 1) - first)) return false;      // another month's day
        if (under(kArwL, p) || under(kArwR, p) || under(kCalBack, p)) return false;    // those lie over the sheet
        return place_->hit("B_Cal", p.x, p.y, flat(), sheet_at_ * Mtx::translate(70.0f * (i % 7), -48.0f * (i / 7)));
    }
    }
    return pane && btn_->hit(pane, p.x, p.y, s_.proj);
}

void BoardScreen::focus(int t, bool on) {
    over_[t] = on;
    if (on) s_.hover(t >= kPlace0 ? "WIPL_SE_DATE_FOCUS" : "WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return under(t, p); }, t >= kPlace0);
    if (t >= kPlace0) { place_p_[t - kPlace0].start(swell_, on ? 0 : 10, on ? 6 : 18); return; }
    if (t >= kMemo) { grow_p_[t - kMemo].once(on ? grow_[t - kMemo] : shrink_[t - kMemo]); return; }
    if (t == kPaper || t == kNigaoe) return;          // the sheet only sounds
    Btn& b = *button(t);
    b.p.start(b.a, on ? b.on0 : b.off0, on ? b.on1 : b.off1);
}

void BoardScreen::turn_day(int dir) {
    if (turning_) return;
    turning_ = dir;
    s_.play("WIPL_SE_BT_PUSH");
    if (dir < 0) scroll_p_.start(scroll_, 0, 20); else scroll_p_.start(scroll_, 30, 50);
    notes_.bring(letters(day_number(s_.clock.year, s_.clock.month, s_.clock.day) + day_ + dir), kPaste);
}

void BoardScreen::open_note(int i) {
    balloons_->drop();
    s_.play("WIPL_SE_BOARD_SELECT");
    opening_ = i;
    kind_ = notes_.letter(i).kind;
    bin_b_.p.start(bin_b_.a, bin_b_.off1, bin_b_.off1);
    calback_.p.start(calback_.a, calback_.on0, calback_.on0);
    replyable_ = notes_.letter(i).from != 0 && !notes_.letter(i).no_reply;
    replying_ = photo_send_ = false;
    zoom_ = kOnSheet;
    if (replyable_) btn_->set_text("T_CalAdd_R", s_.files.text(67));      // "Reply"
    enter(kToNote);
}

bool BoardScreen::find_sender(const Letter& l) {
    FriendList friends;
    friends.load(s_.nand);
    for (int i = 0; i < FriendList::kPlaces; i++) {
        const Friend& f = friends.at(i);
        if (!f.there || !f.confirmed) continue;
        if (l.from == 1 ? f.wii && f.address == wii_number(l.number) : !f.wii && f.address == l.sender) { to_ = f; return true; }
    }
    return false;
}

void BoardScreen::mark_days() {
    marked_.clear();
    for (int m = month_ - 2; m <= month_ + 2; m++)
        for (int d : store_.marked(m / 12, m % 12 + 1)) marked_.insert(day_number(m / 12, m % 12 + 1, d));
}

void BoardScreen::turn_month(int dir) {
    if (turning_month_) return;
    turning_month_ = dir;
    s_.play("WIPL_SE_CALENDAR_SCROLL");
    if (dir > 0) sheet_p_.start(sheet_, 2000, 2030); else sheet_p_.start(sheet_, 3000, 3030);
}

void BoardScreen::press(int t) {
    balloons_->drop();
    if (t >= kPlace0) {                               // a day: the board turns to it
        const long first = month_start(month_), today = day_number(s_.clock.year, s_.clock.month, s_.clock.day);
        const int was = day_;
        day_ = (int)(first + t - kPlace0 - first_column(first) - today);
        set_dates();
        if (day_ != was) notes_.show(letters(today + day_));
        pressed_place_ = t - kPlace0;
        s_.play("WIPL_SE_DATE_SELECT");
        flash_p_.start(flash_, 50, 77);
        enter(kFromCalendar);
        return;
    }
    if (t == kMemo) {
        s_.play("WIPL_SE_DECIDE");
        over_[t] = false;
        text_.clear();
        writer_ = &write_;
        from_card_ = replying_ = false;
        btn_->set_text("T_Add", s_.files.text(35));
        btn_->set_text("T_CalAdd_R", s_.files.text(36));
        enter(kToWrite);
        return;
    }
    if (t == kLetter && book_.load(s_.files.layout("board"))) {
        s_.play("WIPL_SE_DECIDE");
        over_[t] = false;
        text_.clear();
        writer_ = &post_;
        from_card_ = replying_ = false;
        // It needs the Internet, as the book's "Register" does.
        if (s_.start_net_test && s_.poll_net_test) { s_.start_net_test(); enter(kTrying); }
        else ask_.open(s_.files.text(400) + "109144\n" + s_.files.text(410), s_.files.text(46), true);
        return;
    }
    if (t == kAddress && book_.load(s_.files.layout("board"))) {
        s_.play("WIPL_SE_DECIDE");
        over_[t] = false;
        book_.open();
        enter(kBook);
        return;
    }
    if (t > kMemo) return;
    if (t == kNigaoe) {                               // "Add a Mii"
        over_[t] = false;
        if (!miis_.read()) { ask_.open(s_.files.text(380), s_.files.text(46)); return; }
        s_.play("WIPL_SE_DECIDE");
        writer_->to_top();
        enter(kMiiComes);
        return;
    }
    if (t == kPaper) {
        over_[t] = false;
        Keyboard::Field f;
        f.text = text_;
        f.max = kMemoMost;
        f.page = true;
        keys_.open(f);
        if (keys_.active()) enter(kKeys);
        return;
    }
    Btn& b = *button(t);
    b.p.start(b.a, b.press0, b.press1);
    over_[t] = false;                                 // leaving it must not undo the press
    if (mode_ == kMiiUp) {                            // "Back" from the window of Miis
        s_.play("WIPL_SE_CANCEL");
        mii_back_ = true;
        miis_.close();
        enter(kMiiGoes);
        return;
    }
    if (mode_ == kBook || mode_ == kChoose) {
        if (t == kAddBack || t == kCalBack) { s_.play("WIPL_SE_CANCEL"); book_.back(); }
        else { s_.play("WIPL_SE_DECIDE"); book_.right(); }
        return;
    }
    if (t == kBin) {
        s_.play("WIPL_SE_BT_PUSH");
        enter(kAsk);
        return;
    }
    if (t == kSend && mode_ == kNote) {              // "Reply", or "Send" on a photo: they need the Internet too
        s_.play("WIPL_SE_DECIDE");
        if (s_.start_net_test && s_.poll_net_test) { s_.start_net_test(); enter(kReplyTry); }
        else ask_.open(s_.files.text(400) + "109144\n" + s_.files.text(410), s_.files.text(46), true);
        return;
    }
    if (t == kSend && writer_ == &post_) {
        s_.play("WIPL_SE_DECIDE");
        const Bytes picture = photo_send_ ? notes_.letter(opening_).photo : Bytes();
        if (!send_letter(s_, to_, text_, post_.face(), picture)) { ask_.open(s_.files.text(453), s_.files.text(46)); return; }
        // ... and it goes into the day's history.
        store_.log_sent(to_utf16(to_.name), [&](u32 n) { return s_.files.text(n); }, seconds_now(), s_.clock, s_.patch_file);
        if (replying_ || photo_send_) {               // the envelope leaves over the letter answered, or its photo
            post_.leave(true, true);
            enter(kReplied);
        } else if (from_card_) {                      // the envelope leaves over the book
            post_.leave(true);
            book_.returned(true);
            enter(kBook);
        } else enter(kSending);
        return;
    }
    if (t == kSend) {
        s_.play("WIPL_SE_DECIDE");
        post();
        if (posted_.empty()) ask_.open(s_.files.text(453), s_.files.text(46));        // it stays on the sheet
        else enter(kPost);
        return;
    }
    if (mode_ == kWrite) {                            // "Back" from the sheet: what was written is let go
        s_.play("WIPL_SE_CANCEL");
        if (photo_send_) {
            enter(kPhotoQuit);
            return;
        }
        if (replying_) {
            stranger_ = false;
            post_.leave(false, true);
            enter(kReplyBack);
            return;
        }
        if (from_card_) {
            post_.leave(false);
            book_.returned(false);
            enter(kBook);
            return;
        }
        enter(kFromWrite);
        return;
    }
    if (mode_ == kNote && zoom_ == kZoomed) {         // ... from its photo, up large
        s_.play("WIPL_SE_PIC_ZOOM_OUT");
        zoom_ = kZoomOut;
        zoom_t_ = 0;
        return;
    }
    if (mode_ == kNote) {                             // "Back" from an opened note
        s_.play("WIPL_SE_BOARD_UNSELECT");
        enter(kFromNote);
        return;
    }
    s_.play(t == kCalBack || t == kAddBack ? "WIPL_SE_CANCEL" : "WIPL_SE_DECIDE");
    if (t == kCal) {
        enter(kToCalendar);
        change_p_.start(change_, 2000, 2039);
        back_p_.once(back_in_);                       // the striped sheet fades in behind
        const long n = day_number(s_.clock.year, s_.clock.month, s_.clock.day) + day_;
        month_ = date_of(n).year * 12 + date_of(n).month - 1;
        mark_days();
        set_months();
    } else if (t == kAdd) {
        enter(kToChooser);
        change_p_.start(change_, 4000, 4039);
        mail_in_->apply(0);                           // the three start a frame behind the bar, above the screen
    } else if (t == kWii) {
        enter(kClosing);
        change_p_.start(change_, 6000, 6028);
        if (day_) {                                   // and the date goes back to today
            bar_->set_text(day_ > 0 ? "T_Day_a" : "T_Day_c", main_->date_text(s_.clock));
            turning_ = -day_;
            notes_.bring(letters(day_number(s_.clock.year, s_.clock.month, s_.clock.day)), kPaste);
            if (day_ > 0) scroll_p_.start(scroll_, 0, 20); else scroll_p_.start(scroll_, 30, 50);
        }
    } else if (t == kCalBack) {
        enter(kFromCalendar);
        picked_ = false;
        change_p_.start(change_, 3000, 3039);
        sheet_p_.start(sheet_, 4000, 4020);
    } else if (t == kAddBack) {
        enter(kFromChooser);
    }
}

bool BoardScreen::step(bool input) {
    for (Play* p : {&scroll_p_, &change_p_, &back_p_, &loop_p_, &endl_p_, &endr_p_, &acl_p_, &acr_p_, &sheet_p_, &mail_p_, &flash_p_,
                    &cal_b_.p, &add_b_.p, &wii_b_.p, &calback_.p, &addback_.p, &bin_b_.p, &post_b_.p, &arw_l_.p, &arw_r_.p}) p->next();
    if (quick_bar_) { change_p_.next(); quick_bar_ = !change_p_.done(); }
    for (Play& p : grow_p_) p.next();
    for (Play& p : place_p_) p.next();
    balloons_->step();
    faces_.step();
    notes_.step();
    read_->step(input && mode_ == kNote);
    write_.step(input && mode_ == kWrite && writer_ == &write_ && !ask_.active());
    post_.step(input && mode_ == kWrite && writer_ == &post_ && !ask_.active());
    const int picked = miis_.step(input && (mode_ == kMiiUp || (mode_ == kBook && book_.mii_up())));
    if (mode_ == kBook && picked >= 0) book_.mii_picked(miis_.mii(picked));
    t_++;

    if (turning_ && scroll_p_.done()) {
        day_ += turning_;
        turning_ = 0;
        notes_.arrive();
        scroll_p_ = Play();
        bar_->at("N_TopBack").srt[Pane::X] = 0;
        set_dates();
    }
    if (turning_month_ && sheet_p_.done()) {
        month_ += turning_month_;
        turning_month_ = 0;
        mark_days();
        sheet_p_.start(sheet_, 1040, 1040);
        set_months();
    }

    switch (mode_) {
    case kOpening:
        if (t_ == kArrowsIn) arrows(true);
        if (t_ == kOpened) enter(kDay);
        break;
    case kClosing:
        if (t_ == 1) arrows(false);
        if (t_ == kSheetLater) {
            main_->come_back_from_board();
        }
        if (t_ == kArrowsBack) main_->come_back();
        if (t_ >= kClosed) return true;
        break;
    case kToCalendar:
        if (t_ == 1) arrows(false);
        if (t_ == kCalendarLater) sheet_p_.start(sheet_, 1000, 1040);
        if (t_ == kCalendarUp) { enter(kCalendar); arrows(true); }
        break;
    case kFromCalendar:
        if (pressed_place_ >= 0) {                    // a day was picked: it flashes, and then things go
            if (t_ == kPickedBar) change_p_.start(change_, 3000, 3000 + kBarTurns);    // "Back" goes
            if (t_ == kPickedArrows) arrows(false);
            if (t_ < kPickedGoes) break;
            sheet_p_.start(sheet_, 4000, 4020);       // the calendar last: from here it is as after "Back"
            pressed_place_ = -1;
            picked_ = true;
            t_ = 0;
        }
        // Its buttons come back only once the calendar is on its way.
        if (picked_ && t_ == kBarTurns) change_p_.start(change_, 3000 + kBarTurns, 3039), picked_ = false;
        if (t_ == 1) arrows(false);
        if (t_ == kBackdropOut) back_p_.once(back_out_);
        if (t_ == kArrowsIn) arrows(true);
        if (t_ == kCalendarUp) enter(kDay);
        break;
    case kToChooser:
        if (t_ == 1) { arrows(false); back_p_.once(back_in_); mail_p_.once(mail_in_); }
        if (t_ == kChooserUp) enter(kChooser);
        break;
    case kFromChooser:
        if (t_ == kCardsLeave) mail_p_.once(mail_out_);
        if (t_ == kBarBack) change_p_.start(change_, 5000, 5041);
        if (t_ == kCardsBackdropOut) back_p_.once(back_out_);
        if (t_ == kCardsArrows) arrows(true);
        if (t_ == kCardsDone) enter(kDay);
        break;
    case kNote: {                                     // the photo, up or back down
        if (zoom_ != kZoomIn && zoom_ != kZoomOut) break;
        const bool in = zoom_ == kZoomIn;
        const int sets_off = in ? kZoomGoes : kZoomComes;
        if (++zoom_t_ == sets_off - 1) {              // the buttons go, a frame ahead of the photo
            const bool two = !in || replyable_;
            change_p_.start(change_, two ? 3660 : 3620, two ? 3673 : 3633);
        } else if (zoom_t_ == sets_off) {
            read_->zoom(in);
        } else if (zoom_t_ > sets_off && !read_->zooming()) {     // and then they return
            zoom_ = in ? kZoomed : kOnSheet;
            if (in) btn_->set_text("T_CalAdd_R", s_.files.text(39));              // "Send"
            else if (replyable_) btn_->set_text("T_CalAdd_R", s_.files.text(67));
            const bool back_two = in || replyable_;
            change_p_.start(change_, back_two ? 3640 : 3600, back_two ? 3653 : 3613);
        }
        break;
    }
    case kToNote:
        if (t_ == kNoteMoves) {
            notes_.take(opening_);
            arrows(false);
            back_p_.once(back_in_);
            change_p_.start(change_, 3100, 3113);
        }
        if (t_ == kNoteMoves + 1) {
            const Letter& l = notes_.letter(opening_);
            read_ = l.kind == Letter::kLetter ? &letter_ : &memo_;
            read_->open(l);
        }
        if (t_ == kBackIn) change_p_.start(change_, replyable_ ? 3640 : 3600, replyable_ ? 3653 : 3613);
        if (t_ == kNoteUp) enter(kNote);
        break;
    case kFromNote:
        if (t_ == kViewGoes) { read_->close(); notes_.put_back(); back_p_.once(back_out_); change_p_.start(change_, replyable_ ? 3660 : 3620, replyable_ ? 3673 : 3633); }
        if (t_ == kNoteArrows) arrows(true);
        if (t_ == kDayBar) change_p_.start(change_, 3226, 3239);
        if (t_ == kNoteDown) enter(kDay);
        break;
    case kAsk: {
        if (t_ == kBinGoes) change_p_.start(change_, replyable_ ? 3660 : 3620, replyable_ ? 3673 : 3633);
        if (t_ == kAsks) ask_.ask(s_.files.text(64), s_.files.text(37), s_.files.text(46));
        const bool answered = ask_.step(input);
        if (answered && ask_.chosen() == 1) erase();
        else if (answered || (t_ >= kAsks && !ask_.active())) {   // "Quit": the two buttons come back at once
            bin_b_.p.start(bin_b_.a, bin_b_.off1, bin_b_.off1);
            change_p_.start(change_, replyable_ ? 3640 : 3600, replyable_ ? 3653 : 3613);
            enter(kFromAsk);
        }
        break;
    }
    case kFromAsk:
        if (t_ == kBinBackUp) enter(kNote);
        break;
    case kErase:
        if (t_ == kErasedUp) enter(kDay);
        break;
    case kToWrite:
        if (t_ == kCardsGo) { change_p_.start(change_, 4200, 4213); mail_p_.once(pick_[0]); grow_p_[0] = Play(); }
        if (t_ == kSheetComes) write_.write();
        if (t_ == kButtonsIn) change_p_.start(change_, 4300, 4313);
        if (t_ == kWriting) enter(kWrite);
        break;
    case kWrite:
        if (ask_.active()) { ask_.step(input); return false; }
        break;
    case kMiiComes:
        // From here the console moves the buttons it has under an opened note, which at rest look and lie
        // as a memo's do. (The left one's words are "Back", or a reply's "Quit".)
        if (t_ == kMiiBarGoes) change_p_.start(change_, 3413, 3426);
        if (t_ == kMiiBackComes) change_p_.start(change_, 3113, 3126);
        if (t_ == kMiiGrows) { miis_.open(); enter(kMiiUp); }
        break;
    case kMiiUp:
        if (picked >= 0) {
            writer_->set_face(miis_.mii(picked));
            s_.play("WIPL_SE_DECIDE");
            miis_.close();
            change_p_.start(change_, 3214, 3226);             // the console's is a frame on already
            mii_back_ = false;
            enter(kMiiGoes);
        }
        break;
    case kMiiGoes: {
        // The left button goes (after its press, if it was what closed the window), and both come back.
        const int press = mii_back_ ? kMiiPressed : 0;
        if (press && t_ == press) change_p_.start(change_, 3213, 3226);
        if (t_ == press + kMiiBothCome) change_p_.start(change_, 3313, 3326);
        if (t_ == press + kMiiGone) {
            if (!replying_) change_p_.start(change_, 4313, 4313);       // and a memo's own are back
            enter(kWrite);
        }
        break;
    }
    case kKeys:
        if (t_ == kButtonsAway) change_p_.start(change_, 4513, 4528);
        if (!keys_.going()) leaving_ = 0;
        else if (++leaving_ == kButtonsReturn) change_p_.start(change_, 4300, 4313);
        if (keys_.step(input)) {                      // "Back" or "OK": either keeps what was typed
            text_ = keys_.text();
            writer_->composing(0, {}, false);
            writer_->written(text_, 0, true);
            enter(kWrite);
        } else {
            const Keyboard::Composing word = keys_.composing();
            writer_->composing(word.red, word.rest, word.live, word.past);
            writer_->written(keys_.typed(), keys_.risen(), keys_.going());
        }
        return false;
    case kFromWrite:
        if (t_ == kSheetBack) writer_->leave(false);
        if (t_ == kCardsReturn) {
            const int card = writer_ == &post_ ? 1 : 0;
            mail_p_.once(unpick_[card]);
            grow_p_[card] = Play();                   // its card comes back the size of the others
        }
        if (t_ == kButtonsOut) change_p_.start(change_, 4513, 4528);
        if (t_ == kChooserBack) {
            btn_->set_text("T_Add", s_.files.text(35));
            btn_->set_text("T_CalAdd_R", s_.files.text(36));
            change_p_.start(change_, 4700, 4715);
        }
        if (t_ == kChooserAgain) enter(kChooser);
        break;
    case kPost:
        if (t_ == kSent) write_.leave(true);
        if (t_ == kSentButtonsOut) change_p_.start(change_, 4513, 4528);
        if (t_ == kSentBar) change_p_.start(change_, 5028, 5041);
        if (t_ == kSentBackdrop) back_p_.once(back_out_);
        if (t_ == kSentArrows) {                      // and the new note is pasted on
            arrows(true);
            for (Letter& l : letters(day_number(s_.clock.year, s_.clock.month, s_.clock.day) + day_))
                if (l.path == posted_) { notes_.add(std::move(l), kPaste); break; }
        }
        if (t_ == kSentDone) enter(kDay);
        break;
    case kBook:
        if (const Friend* f = book_.writes()) {       // "Send Message" on a card
            to_ = *f;
            text_.clear();
            writer_ = &post_;
            from_card_ = true;
            post_.write(true);
            post_.address("");
            enter(kDropping);
            break;
        }
        if (book_.step(input)) {                      // shut: the three cards are back
            btn_->set_text("T_CalAdd_R", s_.files.text(36));       // "Post" again
            enter(kChooser);
        }
        break;
    case kReplyTry: {
        const int result = s_.poll_net_test();
        if (!result) break;
        if (result > 0 && zoom_ == kZoomed && book_.load(s_.files.layout("board"))) {
            photo_send_ = true;                       // who it goes to is picked first
            replying_ = from_card_ = false;
            writer_ = &post_;
            text_.clear();
            enter(kPhotoSheet);
        } else if (result > 0 && zoom_ == kZoomed) enter(kNote);
        else if (result > 0) {
            stranger_ = !find_sender(notes_.letter(opening_));
            replying_ = true;
            from_card_ = false;
            writer_ = &post_;
            text_.clear();
            enter(kReply);
        } else {
            ask_.open(s_.files.text(400) + "109144\n" + s_.files.text(410), s_.files.text(46), true);
            enter(kNote);
        }
        break;
    }
    case kReply:
        if (t_ == kReplyVeil) { read_->veil(true); post_.write(true); post_.address(""); }
        if (t_ == kReplyNamed && !stranger_) post_.address(to_.name);
        if (t_ == kReplyGo) { change_p_.start(change_, 3660, 3673); quick_bar_ = true; }
        if (t_ == kReplyAsks && stranger_) ask_.open(s_.files.text(456), s_.files.text(46));
        if (t_ == kReplyWords) {
            btn_->set_text("T_CalExit", s_.files.text(37));
            btn_->set_text("T_CalAdd_R", s_.files.text(39));
            change_p_.start(change_, 3313, 3326);
            quick_bar_ = true;
        }
        if (ask_.active()) ask_.step(input);
        else if (t_ >= kReplyUp) enter(stranger_ ? kReplyBack : kWrite);
        break;
    case kReplyBack:
        if (stranger_ && t_ == kStrangerSheet) post_.leave(false);
        if (t_ == (stranger_ ? kStrangerVeil : kQuitVeil)) read_->veil(false);
        if (t_ == (stranger_ ? kStrangerBar : kQuitBar)) change_p_.start(change_, 3413, 3426);
        if (t_ == (stranger_ ? kStrangerWords : kQuitWords)) {
            btn_->set_text("T_CalExit", s_.files.text(35));
            btn_->set_text("T_CalAdd_R", s_.files.text(67));
            change_p_.start(change_, 3640, 3653);
        }
        if (t_ == (stranger_ ? kStrangerDone : kQuitDone)) { replying_ = false; enter(kNote); }
        break;
    case kReplied:
        if (t_ == kRepliedBar) { change_p_.start(change_, photo_send_ ? 4513 : 3413, photo_send_ ? 4528 : 3426); quick_bar_ = true; }
        if (t_ == kRepliedWords) {
            btn_->set_text("T_CalExit", s_.files.text(35));
            btn_->set_text("T_CalAdd_R", s_.files.text(photo_send_ ? 39 : 67));
            change_p_.start(change_, 3640, 3653);
            quick_bar_ = true;
        }
        if (t_ == kRepliedVeil) read_->veil(false);
        if (t_ == kRepliedDone) { replying_ = photo_send_ = false; enter(kNote); }
        break;
    case kPhotoSheet:
        if (t_ == kReplyVeil) { read_->veil(true); post_.write(true); post_.address(""); book_right_ = false; }
        if (t_ == kPhotoOn) post_.attach(notes_.letter(opening_).photo);
        if (t_ == kPhotoBarGoes) change_p_.start(change_, 3660, 3673);
        if (t_ == kPhotoBook) { book_.choose(true); enter(kChoose); }
        break;
    case kPhotoFromBook:                              // "Back" from the book: the sheet goes, the photo is clear
        if (t_ == kNoneBarGoes) change_p_.start(change_, 4513, 4528);
        if (t_ == kNoneSheetGoes) post_.leave(false);
        if (t_ == kNoneUnveil) read_->veil(false);
        if (t_ == kNoneButtons) {
            btn_->set_text("T_CalExit", s_.files.text(35));
            btn_->set_text("T_CalAdd_R", s_.files.text(39));
            change_p_.start(change_, 3640, 3653);
        }
        if (t_ == kNoneBackUp) { photo_send_ = false; enter(kNote); }
        break;
    case kPhotoQuit:                                  // "Quit" from the sheet, the same way
        if (t_ == kPhotoQuitSheet) post_.leave(false, true);
        if (t_ == kPhotoQuitVeil) read_->veil(false);
        if (t_ == kPhotoQuitBar) change_p_.start(change_, 3413, 3426);
        if (t_ == kPhotoQuitButtons) {
            btn_->set_text("T_CalExit", s_.files.text(35));
            btn_->set_text("T_CalAdd_R", s_.files.text(39));
            change_p_.start(change_, 3640, 3653);
        }
        if (t_ == kPhotoQuitDone) { photo_send_ = false; enter(kNote); }
        break;
    case kDropping:
        if (t_ == kDropNamed) post_.address(to_.name);
        if (t_ == kDropUp) enter(kWrite);
        break;
    case kTrying: {
        const int result = s_.poll_net_test();
        if (!result) break;
        if (result > 0) enter(kToLetter);
        else {
            ask_.open(s_.files.text(400) + "109144\n" + s_.files.text(410), s_.files.text(46), true);
            enter(kChooser);
        }
        break;
    }
    case kToLetter:
        if (t_ == kCardsGo) { change_p_.start(change_, 4200, 4213); mail_p_.once(pick_[1]); grow_p_[1] = Play(); }
        if (t_ == kSheetComes) { post_.write(); post_.address(""); book_right_ = false; }
        if (t_ == kLetterBack) {
            btn_->set_text("T_Add", s_.files.text(35));
            btn_->set_text("T_CalAdd_R", "");
            change_p_.start(change_, 4700, 4715);
        }
        if (t_ == kBookComes) { book_.choose(); enter(kChoose); }
        break;
    case kChoose:
        if (photo_send_ && t_ == kPhotoBookBack) {
            btn_->set_text("T_Add", s_.files.text(35));
            btn_->set_text("T_CalAdd_R", "");
            change_p_.start(change_, 4700, 4715);
        }
        if (book_.step(input)) {
            if (const Friend* f = book_.chosen()) { to_ = *f; enter(kToFriend); }
            else enter(photo_send_ ? kPhotoFromBook : kFromChoose);
        }
        break;
    case kToFriend:
        if (t_ == kNamed) { post_.address(to_.name); enter(kWrite); }
        break;
    case kFromChoose:
        if (t_ == kNoneBarGoes) change_p_.start(change_, 4200, 4213);
        if (t_ == kNoneShrinks) post_.leave(false);
        if (t_ == kNoneCards) { mail_p_.once(unpick_[1]); grow_p_[1] = Play(); }
        if (t_ == kNoneBarComes) {
            btn_->set_text("T_CalAdd_R", s_.files.text(36));
            change_p_.start(change_, 4700, 4715);
        }
        if (t_ == kNoneDone) enter(kChooser);
        break;
    case kSending:
        if (t_ == kMailSent) post_.leave(true);
        if (t_ == kMailButtonsOut) change_p_.start(change_, 4513, 4528);
        if (t_ == kMailBar) {
            btn_->set_text("T_Add", s_.files.text(35));
            btn_->set_text("T_CalAdd_R", s_.files.text(36));
            change_p_.start(change_, 5028, 5041);
        }
        if (t_ == kMailBackdrop) back_p_.once(back_out_);
        if (t_ == kMailArrows) arrows(true);
        if (t_ == kMailDone) enter(kDay);
        break;
    default: break;
    }

    // With a note in one hand nothing else answers.
    if (holder_ >= 0) { carry(input); return false; }

    bool now[kTargets] = {};
    if (input) for (const Pointer& p : s_.ptr) if (p.on) for (int t = 0; t < kTargets; t++) if (under(t, p)) { now[t] = true; break; }
    const bool pulling = (mode_ == kNote && read_->pulling()) || (mode_ == kWrite && writer_->pulling());
    if (pulling) std::fill_n(now, (int)kTargets, false);     // no hand to point with
    // While a page turns only the arrows answer the pointer; what else it was on stays as it was.
    if (turning_ || turning_month_) for (int t = 0; t < kTargets; t++) if (t != kArwL && t != kArwR) now[t] = over_[t];
    for (int t = 0; t < kTargets; t++) if (now[t] != over_[t]) focus(t, now[t]);
    if (now[kCal]) balloons_->point(s_.files.text(17), {-232, -105});
    else if (now[kAdd]) balloons_->point(s_.files.text(18), {-159, -105});
    else if (now[kWii]) balloons_->point(s_.files.text(16), {233, -106});
    else if (float x, y; now[kNigaoe] && writer_->face_place(x, y)) balloons_->point(MiiSelect::name(writer_->face()), {x, y + 50});
    else balloons_->drop();

    // The notes of the day, where no button lies.
    if ((mode_ == kDay && !turning_) || (mode_ == kFromNote && t_ >= kNoteFree)) {
        int on = -1;
        for (const Pointer& p : s_.ptr) {
            if (!input || !p.on || on >= 0) continue;
            bool button = false;
            for (int t : {kCal, kAdd, kWii, kArwL, kArwR}) button = button || under(t, p);
            if (!button) on = notes_.under(p.x, p.y);
            if (mode_ != kDay || on < 0 || !(p.down & kA)) continue;
            if ((p.held & ~p.classic & kB) && !(p.classic & kA)) {      // B held and then A: the note is picked up
                holder_ = (int)(&p - s_.ptr);
                grab_x_ = p.x;
                grab_y_ = p.y;
                notes_.hold(on);
                s_.play("WIPL_SE_BOARD_HOLD");
            } else {
                open_note(notes_.point(on));
            }
            return false;
        }
        notes_.point(on);
    }

    if (!input || turning_ || turning_month_ || pulling) return false;
    if (mode_ == kNote && zoom_ == kOnSheet && s_.pressed(kA, [&](const Pointer& p) { return read_->on_photo(p); })) {
        s_.play("WIPL_SE_PIC_ZOOM_IN");
        zoom_ = kZoomIn;
        zoom_t_ = 0;
        return false;
    }
    const bool day = mode_ == kDay, cal = mode_ == kCalendar;
    const bool book = mode_ == kBook && book_.turnable();
    if (day || cal || book) {
        const bool left = s_.pressed(kA, [&](const Pointer& p) { return under(kArwL, p); });
        const bool right = s_.pressed(kA, [&](const Pointer& p) { return under(kArwR, p); });
        const int d = left ? -1 : right ? 1 : (s_.down() & kPrev) ? -1 : (s_.down() & kNext) ? 1 : 0;
        if (d) {
            if (left) acl_p_.start(ac_l_, 10700, 10726);
            if (right) acr_p_.start(ac_r_, 10700, 10726);
            if (day) turn_day(d); else if (cal) turn_month(d); else book_.turn(d);
            return false;
        }
    }
    for (int t = 0; t < kTargets; t++)
        if (t != kArwL && t != kArwR && s_.pressed(kA, [&](const Pointer& p) { return under(t, p); })) { press(t); break; }
    return false;
}

// The days' own layout goes where the calendar's sheet is, which on a 16:9 TV has already been
// narrowed: they must not be narrowed again.
Projection BoardScreen::flat() const {
    Projection p = s_.proj;
    p.wide = false;
    return p;
}

void BoardScreen::sheet(int which, const Mtx& m, float alpha) {
    const int month = month_ + which - 1;
    const long first = month_start(month), today = day_number(s_.clock.year, s_.clock.month, s_.clock.day);
    const int col = first_column(first);
    if (which == 1) sheet_at_ = m;
    int up = -1;                                      // the place pointed at goes on top
    // Five weeks, or the sixth a long month runs into.
    const int places = 7 * std::max(5, (col + (int)(month_start(month + 1) - first) + 6) / 7);
    for (int k = 0; k <= places; k++) {
        const int i = k < places ? k : up;
        if (i < 0) break;
        const bool pointed = which == 1 && (over_[kPlace0 + i] || pressed_place_ == i);
        if (pointed && k < places) { up = i; continue; }
        const long n = first + i - col;
        const Clock d = date_of(n);
        const bool mine = d.month == month % 12 + 1;
        ink_->apply(!mine ? 3.0f : d.weekday == 6 ? 1.0f : d.weekday == 0 ? 2.0f : 0.0f);
        paper_->apply(!mine ? 3.0f : n == today ? 1.0f : 0.0f);
        if (mark_) mark_->apply(marked_.count(n) ? 1.0f : 0.0f);
        if (which == 1 && place_p_[i].a) place_p_[i].apply(); else swell_->apply(0);
        if (flash_) { if (which == 1 && pressed_place_ == i) flash_p_.apply(); else flash_->apply(50); }
        place_->set_text("T_Cal", fmt("%d", d.day));
        place_->draw(flat(), m * Mtx::translate(70.0f * (i % 7), -48.0f * (i / 7)), alpha);
        if (k == places) break;
    }
}

void BoardScreen::draw() {
    const Projection& p = s_.proj;
    scroll_p_.apply();
    bar_->draw(p);
    const float dx = bar_->at("N_TopBack").srt[Pane::X];
    notes_.draw(dx, dx + (turning_ > 0 ? page_ : -page_));
    if (back_p_.a) { back_p_.apply(); back_->draw(p); }

    const bool calendar = mode_ == kCalendar || (mode_ == kToCalendar && t_ >= kCalendarLater) || mode_ == kFromCalendar;
    if (calendar) { sheet_p_.apply(); cal_->draw(p); }
    if (mode_ == kChooser || mode_ == kToChooser || (mode_ == kFromChooser && !mail_p_.done()) || (mode_ == kToWrite && (t_ < kCardsGo || !mail_p_.done())) ||
        (mode_ == kFromWrite && t_ >= kCardsReturn) || mode_ == kTrying || (mode_ == kToLetter && (t_ < kCardsGo || !mail_p_.done())) ||
        (mode_ == kFromChoose && t_ >= kNoneCards) ||
        // The cards leave for the book, but the layout's shaded strip stays behind it.
        mode_ == kBook || (from_card_ && (mode_ == kDropping || mode_ == kWrite || mode_ == kKeys))) {
        mail_p_.apply();
        for (const Play& g : grow_p_) g.apply();
        mail_->draw(p);
    }

    // The book slides in over a letter being written, or, when the letter is from a card, lies under it.
    if (from_card_ && (mode_ == kBook || mode_ == kDropping || mode_ == kWrite || mode_ == kKeys)) book_.draw_under();
    read_->draw();                                      // the bar and its buttons lie over it
    write_.draw();
    post_.draw();
    if (!from_card_ && (mode_ == kBook || mode_ == kChoose)) book_.draw_under();
    // The window of Miis lies over a friend's card, and over the card that asks for one.
    const bool over_card = mode_ == kBook && book_.picking_mii();
    if (over_card) book_.draw_over();
    miis_.draw();
    change_p_.apply();
    // A white envelope cannot be thrown away: no bin comes up for one.
    // a day's card cannot be thrown away, nor a letter while its photo is up
    const bool no_bin = mode_ >= kToNote && (kind_ == Letter::kCard || zoom_ >= kZoomed);
    if (Pane* q = btn_->pane("N_Dust")) q->gone = no_bin;
    main_->apply_signal(mail_new_);                    // the envelope button, as the main screen has it
    for (Btn* b : {&cal_b_, &add_b_, &wii_b_, &calback_, &addback_, &bin_b_, &post_b_}) b->p.apply();
    // The button on the right, "Post", is only there for writing: it comes in with the sheet's buttons.
    const bool no_post = (mode_ < kToWrite && mode_ != kBook && !(replyable_ && note_mode())) || (mode_ == kBook && !book_right_) || (mode_ == kToWrite && t_ < kButtonsIn) || (mode_ == kFromWrite && t_ >= kChooserBack) ||
                         mode_ == kTrying || mode_ == kToLetter || mode_ == kFromChoose || (mode_ == kChoose && !book_right_);
    for (const char* n : {"N_BtnL_a7", "N_BtnL_a8"}) if (Pane* q = btn_->pane(n)) q->gone = no_post;
    for (const char* n : {"N_ArwL", "N_ArwR"}) btn_->at(n).show(false);
    for (const char* n : {"N_BtnL_a0", "N_BtnL_a1", "N_BtnR_a0", "N_BtnR_a1"}) btn_->at(n).show(true);
    btn_->draw(p);

    // The channels, while they slide away or back, and their arrows leaving or coming.
    if (mode_ == kOpening || (mode_ == kClosing && t_ >= kSheetLater)) { main_->draw_sheet(); main_->draw_arrows(); }

    for (Play* q : {&loop_p_, &endl_p_, &endr_p_, &arw_l_.p, &arw_r_.p, &acl_p_, &acr_p_}) q->apply();
    for (const char* n : {"N_ArwL", "N_ArwR"}) btn_->at(n).show(arrows_shown_ || !endl_p_.done());
    for (const char* n : {"N_BtnL_a0", "N_BtnL_a1", "N_BtnR_a0", "N_BtnR_a1"}) btn_->at(n).show(false);
    std::vector<std::pair<Pane*, float>> rest;        // the rest of the bar is not drawn twice
    for (int i = 3; i <= 8; i++) if (Pane* q = btn_->pane(fmt("N_BtnL_a%d", i))) { rest.push_back({q, q->vis}); q->vis = 0; }
    if (Pane* q = btn_->pane("N_Dust")) { rest.push_back({q, q->vis}); q->vis = 0; }
    btn_->draw(p);
    for (auto& r : rest) r.first->vis = r.second;
    balloons_->draw();
    if (mode_ == kOpening) main_->draw_balloons();     // the Message Board button's name, fading
    if ((mode_ == kBook || mode_ == kChoose) && !over_card) book_.draw_over();
    ask_.draw();
    if (keys_.active()) keys_.draw();
}

}  // namespace mnw
