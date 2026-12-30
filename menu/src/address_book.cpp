#include "address_book.h"

#include <algorithm>

#include "mii.h"

namespace mnw {

namespace {
// Opening from its card: the other cards and their "Back" go as the book grows, then its own buttons come.
constexpr int kBookAway = 3, kBookGrows = 4, kBookButtons = 18, kOpen = 36;
// "Back": it shrinks into its card, the other two return, the buttons go, the cards' "Back" comes.
constexpr int kBookShrinks = 3, kCardsReturn = 4, kBookButtonsOut = 27, kCardsBack = 38, kShut = 55;
constexpr int kLeafSets = 4, kLeafFar = 15;           // a leaf sets off this long after the press, and turns for this long
// A name is pressed: it flashes, the buttons leave, the dark comes and the friend's card grows.
constexpr int kNameFlash = 7, kBarGoes = 5, kArrowsGo = 9, kCardBar = 21, kDark = 23, kCardGrows = 25, kCardUp = 44;
// "Back" from the card.
constexpr int kCardShrinks = 3, kLight = 22, kCardBackGoes = 24, kArrowsReturn = 36, kRowsRest = 40, kBookBar = 40, kBookUp = 55;
// "Erase": the button flashes, "Back" goes, the card's buttons shrink away and the question comes.
constexpr int kAskBarGoes = 23, kButtonsShrink = 23, kQuestion = 31;
constexpr int kNoBar = 2, kNoGrow = 23, kNoDone = 35;            // after "No"
constexpr int kYesFade = 9, kYesTold = 26;                       // after "Yes"
// Once the window saying so has gone: the card, the buttons, the dark, the arrows.
constexpr int kGoneShrinks = 8, kGoneBar = 12, kGoneLight = 27, kGoneArrows = 45, kGoneDone = 50;
// "Send Message": the button flashes, then comes what needs the Internet. With it, the card goes and then
// "Back", and the board takes over, the book left in the dark.
constexpr int kSendAsks = 16, kSendCard = 1, kSendBarGoes = 3, kSendButtons = 18, kSendDone = 21;
// Back from that letter: the light, the buttons, the arrows, "Back" and "Register".
constexpr int kBackLight = 18, kBackBar = 20, kBackArrows = 33, kBackBook = 38, kBackUp = 48;
// Sent: the buttons change while the envelope is still up; the light returns after "Sending message...".
constexpr int kSentBarGoes = 19, kSentBook = 36, kSentLight = 212, kSentArrows = 229, kSentUp = 256;
// Choosing who to write to. In: the arrows, then the cover turns. A name pressed: the arrows and "Back"
// leave, the book slides away, "Quit" and "Send" come. "Back": the same without them.
constexpr int kChooseArrows = 5, kChooseTurns = 23;
constexpr int kPickArrows = 3, kPickBarGoes = 3, kPickSlides = 19, kPickButtons = 19, kPickDone = 39;
constexpr int kLeaveArrows = 1, kLeaveSlides = 1, kLeaveDone = 18;
constexpr int kWhyComes = 4;                          // after pressing a grey name
// "Change Nickname": the card darkens, the little window grows, then "Back" and "OK" come.
constexpr int kNameWindow = 23, kNameButtons = 38, kNameUp = 52;
constexpr int kNameShrinks = 3, kNameButtonsOut = 23, kNameCardBar = 37, kNameDone = 55;
// What the dark takes of the light when it is all there, out of 255, and the frames it takes to come.
constexpr int kShade = 96, kShadeFrames = 10;
// The window of Miis, from a new friend's card and from the face on a friend's card: the bar's buttons
// leave, "Back" comes, the window grows. Going: "Back" pressed, the other buttons, at rest.
constexpr int kMiiBackCame = 13, kMiiWindow = 2;       // and there the bar's buttons leave at once
constexpr int kCardBarLeaves = 19, kCardBackCame = 33, kCardWindow = 22;
constexpr int kMiiPressed = 20, kMiiButtons = 14, kMiiDone = 27;

enum Button { kSend, kRename, kErase, kGreyed };
const char* const kButtonPane[4] = {"crd_btn_00", "crd_btn_10", "crd_btn_11", "crd_btn_gry"};
}  // namespace

AddressBook::AddressBook(Shared& s, Keyboard& keys, Dialog& ask, MiiSelect& miis, MiiFaces& faces, Board board)
    : s_(s), keys_(keys), ask_(ask), miis_(miis), faces_(faces), board_(std::move(board)) {}

bool AddressBook::load(const Arc& board) {
    if (book_) return true;
    auto make = [&](const char* name) { return std::unique_ptr<Layout>(new Layout(board, name, s_.files.fonts)); };
    std::unique_ptr<Layout> book;
    try {
        book = make("th_adress_a");
        card_ = make("th_adress_b");
        name_ = make("th_adress_c");
    } catch (const Error&) { return false; }
    grow_ = book->anim("th_adress_a_note_alp_in", "G_note_all");
    shrink_ = book->anim("th_adress_a_note_alp_out", "G_note_all");
    turn_ = book->anim("th_adress_a_note_c_rtt", "note_c_rtt");
    cover_ = book->anim("th_adress_a_note_e_rtt", "G_note_e_rtt");
    static const char* const kRowAnim[6] = {"name_in", "name_out", "name_psh", "gry_name_in", "gry_name_out", "gry_name_psh"};
    for (int r = 0; r < kRows; r++) {
        for (int k = 0; k < 6; k++) row_[r][k] = book->anim(std::string("th_adress_a_") + kRowAnim[k], fmt("name_b_%02d", r));
        grey_[r] = book->anim("th_adress_a_name_c_gry", fmt("G_name_c_%02d", r));
    }
    card_in_ = card_->anim("th_adress_b_card_strt", "card_strt_fnsh");
    card_out_ = card_->anim("th_adress_b_card_fnsh", "card_strt_fnsh");
    msg_in_ = card_->anim("th_adress_b_card_msg_alp_in", "card_msg");
    msg_out_ = card_->anim("th_adress_b_card_msg_alp_out", "card_msg");
    static const char* const kButtonAnim[5] = {"btn_in", "btn_out", "btn_psh", "btn_scl_out", "btn_scl_in"};
    for (int b = 0; b < kButtons; b++) for (int k = 0; k < 5; k++) button_[b][k] = card_->anim(std::string("th_adress_b_") + kButtonAnim[k], kButtonPane[b]);
    name_in_ = name_->anim("th_adress_c_card_strt", "G_card_strt_fnsh");
    name_out_ = name_->anim("th_adress_c_card_fnsh", "G_card_strt_fnsh");
    if (!grow_ || !shrink_ || !turn_ || !cover_ || !card_in_ || !card_out_ || !msg_in_ || !msg_out_ || !name_in_ || !name_out_) return false;
    for (int r = 0; r < kRows; r++) for (const Anim* a : row_[r]) if (!a) return false;
    for (const auto& b : button_) for (const Anim* a : b) if (!a) return false;

    book->set_text("T_adrs_00", s_.files.text(134));
    book->set_text("T_wii_msg", s_.files.text(66));
    card_->set_text("T_crd_btn_00", s_.files.text(42));
    card_->set_text("T_crd_btn_gry", s_.files.text(42));
    card_->set_text("T_crd_btn_10", s_.files.text(43));
    card_->set_text("T_crd_btn_11", s_.files.text(47));
    card_->set_text("T_card_msg_00", s_.files.text(48));
    name_->set_text("T_question_00", s_.files.text(50));
    name_->set_text("T_msg_00", "");
    name_->at("T_name_00").alpha(255);
    if (Pane* p = name_->pane("N_mii_all")) p->show(false);
    if (Pane* p = book->pane("N_note_move")) p->show(false);       // what a name is dragged about by
    if (!load_add(board)) return false;
    slide_in_ = book->anim("th_adress_a_note_trns_in", "G_note_all");
    slide_out_ = book->anim("th_adress_a_note_trns_out", "G_note_all");
    try { header_ = make("my_Dialog_a"); } catch (const Error&) { return false; }
    header_in_ = header_->anim("my_Dialog_a_DialogIn");
    header_out_ = header_->anim("my_Dialog_a_DialogOut");
    if (!slide_in_ || !slide_out_ || !header_in_ || !header_out_) return false;
    header_->set_text("T_Dialog", s_.files.text(78));
    book_ = std::move(book);
    return true;
}

void AddressBook::enter(Mode mode) { mode_ = mode; t_ = 0; }

void AddressBook::open() {
    friends_.load(s_.nand);                           // read afresh: others may have answered since
    if (!s_.nand.read("/shared2/menu/FaceLib/RFL_DB.dat", places_, 4, 100 * 74)) places_.clear();
    for (int i = 0; i < FriendList::kPlaces; i++) {   // their faces are asked for ahead of the pages
        const Bytes mii = mii_by_id(places_, friends_.at(i).mii);
        if (!mii.empty()) faces_.icon(mii);
    }
    book_->set_text("T_wii_name", FriendList::own(s_.nand));
    page_ = leaf_ = 0;
    all_ = false;
    chosen_ = over_row_ = pressed_ = -1;
    dark_[0] = dark_[1] = darkening_[0] = darkening_[1] = 0;
    card_shown_ = name_shown_ = choice_shown_ = false;
    fly_ = turn_p_ = card_p_ = msg_p_ = name_p_ = Play();
    for (Play& p : button_p_) p = Play();
    choosing_ = photo_ = false;
    why_in_ = 0;
    fill();
    rows_rest();
    enter(kOpening);
}

void AddressBook::choose(bool photo) {
    open();
    choosing_ = true;
    photo_ = photo;
    rows_rest();
    picked_ = -1;
    fly_.once(slide_in_);
    header_p_.once(header_in_);
    enter(kChoosing);
}

void AddressBook::fill() {
    for (int r = 0; r < kRows; r++) {
        const Friend& on = friends_.at((std::max(page_, 1) - 1) * kRows + r);
        const Friend& turned = friends_.at((std::max(leaf_, 1) - 1) * kRows + r);
        book_->set_text(fmt("T_name_b_%02d", r), on.there ? on.name : "");
        book_->set_text(fmt("T_name_c_%02d", r), turned.there ? turned.name : "");
    }
    book_->set_text("T_nmbr_b", fmt("%d/%d", std::max(page_, 1), (int)kPages));
    book_->set_text("T_nmbr_c", fmt("%d/%d", std::max(leaf_, 1), (int)kPages));
}

void AddressBook::rows_rest() {
    over_row_ = -1;
    for (int r = 0; r < kRows; r++) {
        row_p_[r] = Play();
        const Friend& on = friends_.at((std::max(page_, 1) - 1) * kRows + r);
        const Anim* a = row_[r][on.there && greyed(on) ? 4 : 1];
        a->apply((float)(a->frames - 1));
    }
}

bool AddressBook::back_there() const {
    return !ask_.active() && (mode_ == kBook || mode_ == kCard || mode_ == kName || mode_ == kRegChoose || mode_ == kRegCard || mode_ == kRegAdded);
}
bool AddressBook::right_there() const {
    return !ask_.active() && ((mode_ == kBook && !choosing_) || mode_ == kName || (mode_ == kRegCard && step_done()) || mode_ == kRegAdded);
}

void AddressBook::back() {
    if (mode_ == kBook) enter(choosing_ ? kChooseBack : kClosing);
    else if (mode_ == kCard) enter(kFromCard);
    else if (mode_ == kName) enter(kFromName);
    else if (mode_ == kRegChoose) enter(kRegLeave);
    else if (mode_ == kRegCard) { if (step_ == 0) enter(kRegShrink); else swap_to(step_ - 1); }
    else if (mode_ == kRegAdded) enter(kRegUndo);
    else if (mode_ == kMiiUp) {
        mii_back_ = true;
        miis_.close();
        enter(kMiiGoes);
    }
}

void AddressBook::pick_mii(bool for_card) {
    s_.play("WIPL_SE_DECIDE");
    if (!miis_.read()) { ask_.open(s_.files.text(380), s_.files.text(46)); return; }
    for_card_ = for_card;
    if (!for_card) board_.bar(3414, 3426);
    enter(kMiiComes);
}

void AddressBook::mii_picked(const Bytes& mii) {
    if (mode_ != kMiiUp || mii.size() != 74) return;
    const Bytes id(mii.begin() + 0x18, mii.begin() + 0x20);
    s_.play("WIPL_SE_DECIDE");
    if (for_card_) {
        if (friends_.set_mii(chosen_, id, s_)) card_mii_ = id;
    } else new_mii_ = id;
    mii_back_ = false;
    miis_.close();
    board_.bar(3214, 3226);                           // the console's is a frame on already
    enter(kMiiGoes);
}

// The bar's buttons make way, the board's "Back" comes, the window grows; and the other way round. The
// console moves the buttons it has under an opened note, which at rest look and lie as these do.
void AddressBook::step_mii() {
    const std::string back = s_.files.text(35), ok = s_.files.text(46);
    if (mode_ == kMiiComes) {
        const int comes = for_card_ ? kCardBackCame : kMiiBackCame;
        if (for_card_ && t_ == kCardBarLeaves) board_.bar(3413, 3426);
        if (t_ == comes) board_.bar(3113, 3126);
        const int window = for_card_ ? kCardWindow : kMiiWindow;
        if (t_ == window) miis_.open(for_card_ ? MiiSelect::kChange : MiiSelect::kNewFriend);
        if (t_ >= std::max(window, comes)) enter(kMiiUp);
    } else if (mode_ == kMiiGoes) {
        const int press = mii_back_ ? kMiiPressed : 0;
        if (press && t_ == press) board_.bar(3213, 3226);
        if (t_ == press + kMiiButtons) {
            if (for_card_) board_.bar(3113, 3126);    // a card has only "Back"
            else { board_.words(back, ok); board_.bar(3313, 3326); }
        }
        if (t_ == press + kMiiDone) {
            if (for_card_) { board_.words(back, ""); board_.bar(4715, 4715); enter(kCard); }
            else { board_.bar(4313, 4313); enter(kRegCard); }
        }
    }
}

void AddressBook::show_face(Layout& l, const std::string& pane, const Bytes& id) {
    const Bytes mii = mii_by_id(places_, id);
    const Tex face = mii.empty() ? nullptr : faces_.icon(mii);
    if (face) l.set_texture(pane, 0, face);
    else l.set_texture(pane, 0, "th_mii_icon_a.tpl");
}

void AddressBook::right() {
    if (mode_ == kBook) {
        online(kRegAsk);                              // "Register" needs the Internet
    } else if (mode_ == kRegCard) {
        if (step_ < 2) swap_to(step_ + 1);
        else enter(kRegAdd);
    } else if (mode_ == kRegAdded) {
        enter(kRegTold);
    } else if (mode_ == kName) {
        if (friends_.rename(chosen_, nickname_, s_)) {
            card_->set_text("T_name_00", friends_.at(chosen_).name);
            fill();
        }
        enter(kFromName);
    }
}

// What needs the Internet tries it first, and says so when there is none. "Register" goes on from
// there; writing a letter is still to come.
void AddressBook::online(Mode then) {
    after_test_ = then;
    if (s_.start_net_test && s_.poll_net_test) { s_.start_net_test(); enter(kTesting); return; }
    ask_.open(s_.files.text(400) + "109144\n" + s_.files.text(410), s_.files.text(46), true);
    enter(then == kRegAsk ? kBook : kCard);
}

// A leaf goes away to show the page beyond it, or comes back to cover the one shown. The cover goes away
// whichever way it is left, and between it and the last page the whole book's leaves turn at once.
void AddressBook::turn(int dir) {
    if (mode_ != kBook || ask_.active()) return;
    const int from = page_, to = (page_ + dir + kPages + 1) % (kPages + 1);
    const bool away = from == 0 || (dir > 0 && to != 0);
    all_ = (from == 0 && to == kPages) || (from == kPages && to == 0);
    turning_ = dir;
    s_.play(dir > 0 ? "WIPL_SE_FL_PAGE_INC" : "WIPL_SE_FL_PAGE_DEC");
    page_ = away ? to : from;
    leaf_ = away ? from : to;
    const Anim* a = from == 0 || to == 0 ? cover_ : turn_;
    turn_p_.start(a, away ? 0 : kLeafFar, away ? kLeafFar : 0);
    fill();
    rows_rest();
    enter(kTurn);
}

bool AddressBook::step(bool input) {
    for (int i = 0; i < 2; i++) dark_[i] = std::min(kShadeFrames, std::max(0, dark_[i] + darkening_[i]));
    for (Play* p : {&fly_, &card_p_, &msg_p_, &name_p_, &choice_p_, &header_p_}) p->next();
    for (Play& p : row_p_) p.next();
    for (Play& p : button_p_) p.next();
    for (Play& p : choice_btn_p_) p.next();
    for (Play& p : word_p_) p.next();
    t_++;

    const std::string back = s_.files.text(35);
    switch (mode_) {
    case kOpening:
        if (t_ == kBookAway) {
            board_.words(back, "");
            board_.bar(4200, 4213);
            board_.cards(false);
        }
        if (t_ == kBookGrows) {
            fly_.once(grow_);
            board_.arrows(true);
        }
        if (t_ == kBookButtons) { board_.words(back, s_.files.text(41)); board_.bar(4300, 4313); }
        if (t_ == kOpen) enter(kBook);
        break;
    case kClosing:
        if (t_ == kBookShrinks) { fly_.once(shrink_); board_.arrows(false); }
        if (t_ == kCardsReturn) board_.cards(true);
        if (t_ == kBookButtonsOut) board_.bar(4513, 4528);
        if (t_ == kCardsBack) { board_.words(back, ""); board_.bar(4700, 4715); }
        if (t_ >= kShut) return true;
        break;
    case kBook: {
        if (ask_.active()) { ask_.step(input); break; }
        if (why_in_ > 0) {                            // a dialog on its way
            if (!--why_in_) ask_.open(s_.files.text(why_), s_.files.text(46));
            break;
        }
        // Somebody who cannot be written to does not light up, and pressing says why.
        for (int r = 0; choosing_ && input && r < kRows && page_ > 0; r++) {
            const Friend& f = friends_.at(place(r));
            if (f.there && greyed(f) && s_.pressed(kA, [&](const Pointer& p) { return book_->hit(fmt("B_name_b_%02d", r), p.x, p.y, s_.proj); })) {
                why_ = f.confirmed ? 34 : 87;         // a photo to an e-mail address, or not yet answered
                why_in_ = kWhyComes;
                break;
            }
        }
        if (why_in_) break;
        int on = -1;
        for (const Pointer& p : s_.ptr) {
            if (!input || !p.on || on >= 0) continue;
            for (int r = 0; r < kRows && page_ > 0; r++) if (friends_.at(place(r)).there && !(choosing_ && greyed(friends_.at(place(r)))) && book_->hit(fmt("B_name_b_%02d", r), p.x, p.y, s_.proj)) { on = r; break; }
        }
        if (on != over_row_) {
            if (over_row_ >= 0) row_p_[over_row_].once(row_[over_row_][greyed(friends_.at(place(over_row_))) ? 4 : 1]);
            over_row_ = on;
            if (on >= 0) {
                row_p_[on].once(row_[on][greyed(friends_.at(place(on))) ? 3 : 0]);
                s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return book_->hit(fmt("B_name_b_%02d", on), p.x, p.y, s_.proj); });
            }
        }
        if (on >= 0 && s_.pressed(kA, [&](const Pointer& p) { return book_->hit(fmt("B_name_b_%02d", on), p.x, p.y, s_.proj); })) {
            if (choosing_) {
                picked_ = place(on);
                row_p_[on].once(row_[on][2]);
                s_.play("WIPL_SE_DECIDE");
                enter(kPicked);
                break;
            }
            chosen_ = place(on);
            s_.play("WIPL_SE_DECIDE");
            enter(kToCard);
        }
        break;
    }
    case kChoosing:
        if (t_ == kChooseArrows) board_.arrows(true);
        if (t_ == kChooseTurns) { enter(kBook); turn(1); }
        break;
    case kPicked:
        if (t_ == kPickArrows) board_.arrows(false);
        if (t_ == kPickBarGoes) board_.bar(4200, 4213);
        if (t_ == kPickSlides) { fly_.once(slide_out_); header_p_.once(header_out_); }
        if (t_ == kPickButtons) { board_.words(s_.files.text(37), s_.files.text(39)); board_.bar(4300, 4313); }
        if (t_ >= kPickDone) return true;
        break;
    case kChooseBack:
        if (t_ == kLeaveArrows) board_.arrows(false);
        if (t_ == kLeaveSlides) { fly_.once(slide_out_); header_p_.once(header_out_); }
        if (t_ >= kLeaveDone) return true;
        break;
    case kTurn:
        if (t_ >= kLeafSets) turn_p_.next();
        if (t_ >= kLeafSets && turn_p_.done()) {
            const int shown = turn_p_.to > turn_p_.from ? page_ : leaf_;
            page_ = shown;
            fill();
            rows_rest();
            enter(kBook);
        }
        break;
    case kToCard: {
        const int r = chosen_ % kRows;
        const Friend& f = friends_.at(chosen_);
        if (t_ == kNameFlash) row_p_[r].once(row_[r][f.confirmed ? 2 : 5]);
        if (t_ == kBarGoes) board_.bar(4513, 4528);
        if (t_ == kArrowsGo) board_.arrows(false);
        if (t_ == kDark) {                            // the name goes back to being plain
            darkening_[0] = 1;
            row_p_[r].once(row_[r][f.confirmed ? 1 : 4]);
            over_row_ = -1;
        }
        if (t_ == kCardBar) { board_.words(back, ""); board_.bar(4700, 4715); }
        if (t_ == kCardGrows) {
            nickname_ = f.name;
            card_->set_text("T_name_00", f.name);
            card_->set_text("T_frnd_crd_00", f.address);
            card_mii_ = f.mii;
            card_->at("N_crd_btn_00").show(f.confirmed);
            card_->at("N_crd_btn_gry").show(!f.confirmed);
            for (int b = 0; b < kButtons; b++) { button_p_[b] = Play(); over_button_[b] = false; button_[b][3]->apply(0); }
            msg_p_ = Play();
            msg_in_->apply(0);
            card_p_.once(card_in_);
            card_shown_ = true;
        }
        if (t_ == kCardUp) enter(kCard);
        break;
    }
    case kCard: {
        if (ask_.active()) { ask_.step(input); break; }
        // Their face, or the empty head: another Mii can be given to them.
        if (input && s_.pressed(kA, [&](const Pointer& p) { return card_->hit("B_mii_icon_00", p.x, p.y, s_.proj); })) {
            pick_mii(true);
            break;
        }
        const bool confirmed = friends_.at(chosen_).confirmed;
        for (int b = 0; b < kButtons; b++) {
            if (b == (confirmed ? kGreyed : kSend)) continue;
            const std::string bound = fmt("B_%s", kButtonPane[b == kGreyed ? kSend : b]);
            const bool on = input && s_.any([&](const Pointer& p) { return card_->hit(bound, p.x, p.y, s_.proj); });
            if (b == kGreyed) continue;               // it answers to nothing
            if (on != over_button_[b]) {
                over_button_[b] = on;
                button_p_[b].once(button_[b][on ? 0 : 1]);
                if (on) s_.hover("WIPL_SE_BT_TARGETTING", [&](const Pointer& p) { return card_->hit(bound, p.x, p.y, s_.proj); });
            }
            if (!on || !s_.pressed(kA, [&](const Pointer& p) { return card_->hit(bound, p.x, p.y, s_.proj); })) continue;
            s_.play("WIPL_SE_DECIDE");
            button_p_[b].once(button_[b][2]);
            over_button_[b] = false;
            pressed_ = b;
            enter(b == kErase ? kToAsk : b == kRename ? kToName : kToSend);
            break;
        }
        break;
    }
    case kFromCard:
        if (t_ == kCardShrinks) card_p_.once(card_out_);
        if (t_ == kLight) darkening_[0] = -1;
        if (t_ == kCardBackGoes) board_.bar(4200, 4213);
        if (t_ == kArrowsReturn) { board_.arrows(true); card_shown_ = false; }
        if (t_ == kRowsRest) { fill(); rows_rest(); }
        if (t_ == kBookBar) { board_.words(back, s_.files.text(41)); board_.bar(4300, 4313); }
        if (t_ == kBookUp) enter(kBook);
        break;
    case kToAsk:
        if (t_ == kAskBarGoes) board_.bar(4200, 4213);
        if (t_ == kButtonsShrink) for (int b = 0; b < kButtons; b++) button_p_[b].once(button_[b][3]);
        if (t_ == kQuestion) {
            msg_p_.once(msg_in_);
            ask_.ask("", s_.files.text(321), s_.files.text(322), 1);
            enter(kAsk);
        }
        break;
    case kAsk:
        if (!ask_.step(input)) break;
        if (ask_.chosen() == 0 && friends_.erase(chosen_, s_)) enter(kYes);
        else enter(kNo);
        break;
    case kNo:
        if (t_ == kNoBar) { board_.words(back, ""); board_.bar(4700, 4715); msg_p_.once(msg_out_); }
        if (t_ == kNoGrow) for (int b = 0; b < kButtons; b++) button_p_[b].once(button_[b][4]);
        if (t_ == kNoDone) enter(kCard);
        break;
    case kYes:
        if (t_ == kYesFade) msg_p_.once(msg_out_);
        if (t_ == kYesTold) { ask_.open(s_.files.text(81), s_.files.text(46)); enter(kErased); }
        break;
    case kToSend:
        if (t_ == kSendAsks) online(kSendOff);
        break;
    case kSendOff:
        if (t_ == kSendCard) { card_p_.once(card_out_); fill(); rows_rest(); }
        if (t_ == kSendBarGoes) board_.bar(4200, 4213);
        if (t_ == kSendButtons) { board_.words(back, s_.files.text(39)); board_.bar(4300, 4313); }
        if (t_ == kSendDone) { card_shown_ = false; enter(kAway); }
        break;
    case kAway: break;
    case kReturn:
        if (t_ == (sent_ ? kSentLight : kBackLight)) darkening_[0] = -1;
        if (t_ == (sent_ ? kSentBarGoes : kBackBar)) board_.bar(4513, 4528);
        if (t_ == (sent_ ? kSentArrows : kBackArrows)) board_.arrows(true);
        if (t_ == (sent_ ? kSentBook : kBackBook)) { board_.words(back, s_.files.text(41)); board_.bar(4300, 4313); }
        if (t_ == (sent_ ? kSentUp : kBackUp)) enter(kBook);
        break;
    case kTesting: {
        const int result = s_.poll_net_test();
        if (!result) break;
        if (result < 0) {
            ask_.open(s_.files.text(400) + "109144\n" + s_.files.text(410), s_.files.text(46), true);
            enter(after_test_ == kRegAsk ? kBook : kCard);
        } else if (after_test_ == kRegAsk) start_add();
        else enter(after_test_);
        break;
    }
    case kErased:
        if (ask_.step(input) || !ask_.active()) enter(kGone);
        break;
    case kGone:
        if (t_ == kGoneShrinks) card_p_.once(card_out_);
        if (t_ == kGoneBar) { fill(); rows_rest(); board_.words(back, s_.files.text(41)); board_.bar(4300, 4313); }
        if (t_ == kGoneLight) darkening_[0] = -1;
        if (t_ == kGoneArrows) { board_.arrows(true); card_shown_ = false; }
        if (t_ == kGoneDone) enter(kBook);
        break;
    case kToName:
        if (t_ == kNameWindow) {
            name_->set_text("T_name_00", nickname_);
            name_p_.once(name_in_);
            name_shown_ = true;
            darkening_[1] = 1;
            board_.bar(4200, 4213);
        }
        if (t_ == kNameButtons) { board_.words(back, s_.files.text(46)); board_.bar(4300, 4313); }
        if (t_ == kNameUp) enter(kName);
        break;
    case kName:
        if (input && s_.pressed(kA, [&](const Pointer& p) { return name_->hit("B_crd_edgi_00", p.x, p.y, s_.proj); })) {
            Keyboard::Field f;
            f.text = nickname_;
            f.max = 10;
            s_.play("WIPL_SE_DECIDE");
            keys_.open(f);
            if (keys_.active()) enter(kKeys);
        }
        break;
    case kKeys:
        if (keys_.step(input)) {
            if (keys_.confirmed() && !keys_.text().empty()) nickname_ = keys_.text();
            name_->set_text("T_name_00", nickname_);
            enter(kName);
        }
        break;
    case kFromName:
        if (t_ == kNameShrinks) { name_p_.once(name_out_); darkening_[1] = -1; }
        if (t_ == kNameButtonsOut) board_.bar(4513, 4528);
        if (t_ == kNameCardBar) { board_.words(back, ""); board_.bar(4700, 4715); name_shown_ = false; }
        if (t_ == kNameDone) { nickname_ = friends_.at(chosen_).name; enter(kCard); }
        break;
    case kMiiComes: case kMiiUp: case kMiiGoes:
        step_mii();
        break;
    default:
        step_add(input);
        break;
    }
    return false;
}

// The console draws the book as thick as it is: under the open page a sheet for every page still to come,
// each a step further down and to the left, so that their outlines make its edge. Those turned over lie
// piled up the same way above the top left corner.
void AddressBook::draw_book() {
    if (mode_ == kOpening && t_ < kBookGrows) return;
    if (mode_ == kClosing && t_ >= kBookShrinks && fly_.done()) return;
    fly_.apply();
    for (const Play& p : row_p_) p.apply();
    for (int r = 0; r < kRows; r++) {
        show_face(*book_, fmt("mii_b_%02d", r), friends_.at((std::max(page_, 1) - 1) * kRows + r).mii);
        show_face(*book_, fmt("mii_c_%02d", r), friends_.at((std::max(leaf_, 1) - 1) * kRows + r).mii);
        const Friend& f = friends_.at((std::max(leaf_, 1) - 1) * kRows + r);
        grey_[r]->apply(f.there && greyed(f) ? 1.0f : 0.0f);
    }
    const bool turning = mode_ == kTurn, leaf = turning && turn_p_.a == turn_;
    if (leaf) turn_p_.apply();
    if (turning && turn_p_.a == cover_) turn_p_.apply();
    else cover_->apply(page_ > 0 ? kLeafFar : 0);
    book_->at("N_note_d_rtt").srt[Pane::RZ] = book_->at("N_note_e_rtt").srt[Pane::RZ];

    auto stack = [&](const char* pane, const char* sheet, int sheets) {
        Pane& q = book_->at(sheet);
        const float x = q.srt[Pane::X], y = q.srt[Pane::Y];
        for (int i = sheets; i > 0; i--) {
            q.srt[Pane::X] = x - i;
            q.srt[Pane::Y] = y - i;
            book_->draw_only(pane, s_.proj);
        }
        q.srt[Pane::X] = x;
        q.srt[Pane::Y] = y;
    };
    // A leaf on the move is neither under the page nor on the pile; between the cover and the last page
    // the whole pile moves with the cover.
    const int under = turning && !all_ ? std::max(page_, leaf_) : page_;
    const int over = turning ? all_ ? kPages : std::min(page_, leaf_) - 1 : page_ - 1;
    stack("N_note_a", "W_note_a", kPages - under);
    book_->draw_only("N_note_a", s_.proj);
    book_->draw_only("N_note_b", s_.proj);
    if (leaf) book_->draw_only("N_note_c", s_.proj);
    stack("N_note_d", "W_note_d", std::max(over, 0));
    book_->draw_only("N_note_e", s_.proj);
}

void AddressBook::draw_card() {
    card_p_.apply();
    msg_p_.apply();
    for (const Play& p : button_p_) p.apply();
    show_face(*card_, "mii_icon_00", card_mii_);
    card_->draw(s_.proj);
}

void AddressBook::draw_under() {
    auto dark = [&](int k) {
        const float u = (float)k / kShadeFrames;
        const u32 a = (u32)(kShade * u * u * (3 - 2 * u));
        if (a) gfx::fill(0, 0, gfx::kW, gfx::kH, a);
    };
    draw_book();
    dark(dark_[0]);
    if (card_shown_) draw_card();
    if (choice_shown_) {
        // The last to be applied wins: the buttons' own swelling, but not over their coming and going.
        const bool moving = choice_p_.a == choice_out_ || !choice_p_.done();
        if (!moving) choice_p_.apply();
        for (const Play& p : choice_btn_p_) p.apply();
        if (moving) choice_p_.apply();
        choice_->draw(s_.proj);
    }
    dark(dark_[1]);
}

void AddressBook::draw_over() {
    if (choosing_) { header_p_.apply(); header_->draw(s_.proj); }
    if (!name_shown_) return;
    name_p_.apply();
    for (const Play& p : word_p_) p.apply();
    show_face(*name_, "mii_icon_00", new_mii_);
    name_->draw(s_.proj);
}

}  // namespace mnw
