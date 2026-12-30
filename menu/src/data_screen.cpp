#include "data_screen.h"

#include <algorithm>

#include "card_install.h"
#include "report.h"
#include "erase.h"
#include "gc_save.h"
#include "save_card.h"
#include "sd_channels.h"

namespace mnw {

namespace {
// The menu's messages.
constexpr u32 kMsgBlocksOpen = 156, kMsgMove = 167, kMsgCopy = 178, kMsgErase = 189, kMsgBlank = 242,
              kMsgNoCard = 289, kMsgWii = 317, kMsgSdCard = 318,
              kMsgEraseAsk = 247, kMsgErased = 248, kMsgErasing = 251, kMsgErasingCard = 314, kMsgEraseFailed = 229, kMsgYes = 321, kMsgNo = 322,
              kMsgCopyAsk = 261, kMsgCopying = 262, kMsgCopied = 263, kMsgCopyFailed = 227,
              kMsgMoveAsk = 267, kMsgMoving = 268, kMsgMoved = 269, kMsgMoveFailed = 215,
              kMsgCantCopy = 284, kMsgCantMove = 205, kMsgPartOnly = 311, kMsgCardBad = 56, kMsgCardFailed = 151,
              kMsgCardFull = 278, kMsgOnCard = 295, kMsgOk = 46, kMsgBack = 315,
              // From the card back to the console.
              kMsgToWiiAsk = 272, kMsgToWii = 273, kMsgWiiFull = 274, kMsgMoveToWiiAsk = 275, kMsgMovingToWii = 276,
              kMsgNotAllCopied = 291, kMsgPlayToCopy = 292, kMsgOnWii = 296, kMsgNotAllMoved = 307, kMsgPlayToMove = 310,
              // GameCube saves. Those of a pair are for Slot A and Slot B, or follow by 2.
              kMsgGcNoCardToMove = 206, kMsgGcDeviceToMove = 208, kMsgGcExistsToMove = 213, kMsgGcNoRoomToMove = 214,
              kMsgGcNoCardToCopy = 218, kMsgGcDeviceToCopy = 220, kMsgGcCantCopy = 217, kMsgGcExistsToCopy = 225, kMsgGcNoRoomToCopy = 226,
              kMsgGcEmpty = 230, kMsgGcDevice = 232, kMsgGcCard = 234, kMsgGcMoveAsk = 243, kMsgGcCopyAsk = 244,
              kMsgGcCopying = 249, kMsgGcMoving = 250, kMsgSlotA = 319, kMsgSlotB = 320,
              kMsgSdMenuData = 303,
              // A card's channel that cannot go to the console.
              kMsgNoRoomForChannel = 294, kMsgCantCopyHere = 300, kMsgCantMoveHere = 304, kMsgCopyNewer = 312, kMsgMoveNewer = 313;
constexpr float kWordsAt = 20;                        // the frame of the changing over at which the new words go in
constexpr int kZoom = 12;                             // frames the window takes to reach the middle
constexpr float kEdge = 244;                          // name tags stay this side of the picture's edges

// Why a card's channel is not put on the console; 0: it can be.
u32 card_note(CardInstall r, bool moving) {
    switch (r) {
    case CardInstall::kOk: case CardInstall::kShown: return 0;
    case CardInstall::kExists: return kMsgOnWii;
    case CardInstall::kNoRoom: return kMsgNoRoomForChannel;
    case CardInstall::kNewer: return moving ? kMsgMoveNewer : kMsgCopyNewer;
    case CardInstall::kCantHere: return moving ? kMsgCantMoveHere : kMsgCantCopyHere;
    default: return moving ? kMsgMoveFailed : kMsgCopyFailed;
    }
}

// An animation is over in the frame that shows its last picture: what follows it starts in the next.
bool finished(const Play& p) { return !p.on || p.at == p.to; }

// Seconds since 2000 by the clock, as a Memory Card dates its files.
u32 seconds_since_2000(const Clock& c) {
    const int year = c.year - (c.month <= 2), era = year / 400, of_era = year - era * 400;
    const int of_year = (153 * (c.month + (c.month > 2 ? -3 : 9)) + 2) / 5 + c.day - 1;           // counted from March
    const int days = era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 + of_year - 730425;  // the last: 1 January 2000
    return (u32)days * 86400u + c.hour * 3600 + c.minute * 60 + c.second;
}

// The icon of a channel; the console's own stand-in for one that cannot be read.
std::shared_ptr<Picture> picture_of(Shared& s, const Channel& c, bool broken) {
    if (!broken && !c.temporary) return channel_icon(s, c);
    try { return std::make_shared<Picture>(s.files.arc(c.temporary ? "tmptitle_icon.ash" : "corrupt_icon.ash"), "icon", s.set.language, s.files.fonts); }
    catch (const Error&) { return nullptr; }
}

Tex tpl_texture(const Bytes& file, int index) {
    View d(file);
    const size_t entry = d.r32(8) + 8 * (size_t)index, head = d.r32(entry);
    const int h = d.r16(head), w = d.r16(head + 2), fmt = (int)d.r32(head + 4);
    return gfx::tex_native(fmt, w, h, d.from(d.r32(head + 8)));
}
const char* arc_of(DataScreen::Kind kind) {
    return kind == DataScreen::kChannels ? "chanEdit" : kind == DataScreen::kGameCube ? "gcMem" : "wiiMem";
}
}  // namespace

DataScreen::DataScreen(Shared& s, Kind kind)
    : s_(s), kind_(kind),
      base_(s.files.layout(arc_of(kind)), kind == kChannels ? "it_ObjChannelEdit_a" : "it_ObjCubeEdit_a", s.files.fonts),
      win_(s.files.layout(arc_of(kind)), kind == kChannels ? "mn_ChannelDetail_a" : kind == kGameCube ? "it_CubeDetail_a" : "081210_sys4_mn_DataDetail_a", s.files.fonts),
      balloons_(s), ask_(s) {
    const bool channels = kind == kChannels;
    const std::string of_base = channels ? "it_ObjChannelEdit_a_" : "it_ObjCubeEdit_a_";
    const std::string of_box = channels ? "it_ObjChannelEdit_b_SaveData" : "it_ObjCubeEdit_b_SaveData";
    const bool gc = kind == kGameCube;
    const std::string of_window = channels ? "mn_ChannelDetail_a_" : gc ? "it_CubeDetail_a_" : "081210_sys4_mn_DataDetail_a_";
    auto base = [this, &of_base](const char* name, const char* group) { return base_.anim(of_base + name, group); };
    data_in_ = base("DataIn", "G_DataAll");
    data_out_ = base("DataOut", "G_DataAll");
    select_in_ = base("SelectIn", "G_Select");
    tab_over_[kWiiTab] = base("SelectWiiFoucusIn", "G_SelectWii");
    tab_off_[kWiiTab] = base("SelectWiiFoucusOut", "G_SelectWii");
    // The tabs change over with the flash named after the one being left: its overlay takes the
    // look of the other state over, and stays.
    tab_flash_[kWiiTab] = base("SelectSdFlash", "G_Select");
    tab_over_[kSdTab] = base("SelectSdIn", "G_SelectSd");
    tab_off_[kSdTab] = base("SelectSdOut", "G_SelectSd");
    tab_flash_[kSdTab] = base("SelectWiiFlash", "G_Select");
    text_in_ = base("ErrorTxtIn", "G_ErrorTxt");
    text_out_ = base("ErrorTxtOut", "G_ErrorTxt");
    move_[0] = base("ArwL1", "G_Arw");                // [0] towards the page before, [1] the one after
    move_[1] = base("AwrR1", "G_Arw");
    loop_ = base("Loop", "G_ArwRoop");
    const char* const side[] = {"L", "R"};
    for (int i = 0; i < 2; i++) {
        const std::string a = std::string("G_Arw") + side[i];
        appear_[i] = base_.anim(of_base + "Appear", a + "_End");
        lost_[i] = base_.anim(of_base + "Lost", a + "_End");
        over_[i] = base_.anim(of_base + "FocusOn", a + "_Focus");
        off_[i] = base_.anim(of_base + "FocusOff", a + "_Focus");
        press_[i] = base_.anim(of_base + "Select", a + "_Ac");
    }
    auto win = [this, &of_window](const std::string& name, const std::string& group) { return win_.anim(of_window + name, group); };
    win_in_ = win("SeenIn", "G_Mask");
    win_out_ = win("SeenOut", "G_Mask");
    const char* const button[] = {"Move", "Copy", "Del"};
    for (int i = 0; i < 3; i++) {
        const std::string b = button[i];
        btn_over_[i] = win(b + "FoucusIn", "G_" + b);
        btn_off_[i] = win(b + "FoucusOut", "G_" + b);
        btn_flash_[i] = win(b + "Flash", "G_" + b + "Flash");
    }

    buttons_out_ = win("SelectOut", "G_Select");
    said_ = win("SeenOutYes", "G_Mask");
    said_out_ = win("SeenOutYesOk", "G_Mask");
    wait_ = win("Wait", "G_Wait");
    if (channels) cover_in_ = win("CoverAlphaIn", "G_Cover");

    base_.set_text("T_SelectWii_00", s.files.text(gc ? kMsgSlotA : kMsgWii));
    base_.set_text("T_SelectWii_01", s.files.text(gc ? kMsgSlotA : kMsgWii));
    base_.set_text("T_SelectSd_00", s.files.text(gc ? kMsgSlotB : kMsgSdCard));
    base_.set_text("T_SelectSd_01", s.files.text(gc ? kMsgSlotB : kMsgSdCard));
    win_.set_text("T_Move_00", s.files.text(kMsgMove));
    win_.set_text("T_Copy_00", s.files.text(kMsgCopy));
    win_.set_text("T_Del_00", s.files.text(kMsgErase));
    for (const char* n : {"Mask_00", "N_Window", "N_Wait", "T_Block_01", "T_Block_03", "Banner_01", "BaseMove_off", "BaseMove_off_00", "T_Move_off", "T_Move_off_00"})
        if (Pane* q = win_.pane(n)) q->show(false);
    // The channel's window has one arrangement for each shape of TV.
    if (channels)
        if (Pane* q = win_.pane(s.proj.wide ? "N_Mask4x3" : "N_Mask16x9")) q->show(false);

    Arc a = s.files.layout(arc_of(kind));
    root_ = channels ? "N_All" : "N_Data_00";
    for (Box& b : boxes_) {
        b.lyt.reset(new Layout(a, channels ? "it_ObjChannelEdit_b" : gc ? "it_ObjCubeEdit_b" : "it_ObjDataEdit_b", s.files.fonts));
        b.in = b.lyt->anim(of_box + "In", "G_Data");
        b.out = b.lyt->anim(of_box + "Out", "G_Data");
        b.on = b.lyt->anim(of_box + "FoucusIn", "G_Data");
        b.off = b.lyt->anim(of_box + "FoucusOut", "G_Data");
        if (!channels) continue;
        b.lyt->at("N_Data4x3").show(!s.proj.wide);
        b.lyt->at("N_Data16x9").show(s.proj.wide);
        for (const char* n : {"DataBaseCover_00", "DataBaseCover_01"}) b.lyt->at(n).show(false);
    }
    if (channels) return;
    try {
        const Bytes tpl = s.files.file("corrupt_texture.tpl");
        broken_banner_ = tpl_texture(tpl, 0);
        broken_icon_ = tpl_texture(tpl, 1);
    } catch (const Error&) {}
}

void DataScreen::open() {
    state_ = kComing;
    tab_ = kWiiTab;
    page_ = 0;
    t_ = 0;
    open_ = -1;
    bar_ = kKeep;
    bar_word_ = kMsgBack;
    closing_ = message_ = false;
    free_ = -1;
    ask_.drop();
    work_.reset();
    check_.reset();
    s_.no_home = false;
    for (Play* p : {&buttons_p_, &said_p_, &wait_p_, &cover_p_}) *p = Play();
    win_.at("Mask_00").show(false);
    win_.at("N_Window").show(false);
    saves_.clear();
    channels_.clear();
    pictures_.reset();
    window_picture_.reset();
    balloons_.clear();
    for (Box& b : boxes_) {
        b.fade = b.point = Play();
        b.over = false;
        b.save = -1;
        b.picture.reset();
        b.lyt->at(root_).show(false);
    }
    for (int i = 0; i < 2; i++) tab_over_on_[i] = arrow_shown_[i] = arrow_on_[i] = false;
    select_p_ = text_p_ = move_p_ = loop_p_ = Play();
    for (Play* p : {&tab_p_[0], &tab_p_[1], &arrow_p_[0], &arrow_p_[1], &point_p_[0], &point_p_[1], &press_p_[0], &press_p_[1], &win_p_}) *p = Play();
    for (const char* n : {"N_ArwL", "N_ArwR", "N_Capa_00", "N_Error"}) base_.at(n).show(false);
    base_.set_text("T_Error_00", "");
    // The tab of the console's own memory is the one that is up. The GameCube's saves have a look of their own.
    if (kind_ != kChannels)
        if (const Anim* a = base_.anim(kind_ == kGameCube ? "it_ObjCubeEdit_a_CubeSwitch" : "it_ObjCubeEdit_a_WiiSwitch", "G_Switch")) a->apply((float)(a->frames - 1));
    if (select_in_) select_in_->apply(0);
    data_p_.once(data_in_);
    data_p_.apply();
    read();
}

void DataScreen::read() {
    std::shared_ptr<Job> job = std::make_shared<Job>();
    job_ = job;
    pictures_.reset();
    Shared* s = &s_;
    const bool card = tab_ == kSdTab, channels = kind_ == kChannels, gc = kind_ == kGameCube;
    const int slot = tab_;
    was_there_ = there();
    s_.background([s, job, card, channels, gc, slot] {
        try {
            if (gc) {
                const GcCards::State state = s->gc_cards ? s->gc_cards->open(slot) : GcCards::kNone;
                u32 free = 0;
                if (state == GcCards::kNone) job->note = kMsgGcEmpty + slot;
                else if (state == GcCards::kUnformatted) job->note = kMsgGcCard + slot;      // it is not offered to format it
                else if (state != GcCards::kOk || !list_gc_saves(*s->gc_cards, s->nand, job->saves, job->entries, free)) job->note = kMsgGcDevice + slot;
                else job->free = (int)free;
                if (s->gc_cards) s->gc_cards->close();
            } else if (!card && channels) {
                std::vector<u64> ids = list_user_channels(s->nand);
                ids.erase(std::remove_if(ids.begin(), ids.end(), [s](u64 id) { return s->library.erased(id); }), ids.end());
                const u64 temporary = temporary_title(s->nand);       // listed first
                const auto at = std::find(ids.begin(), ids.end(), temporary);
                if (at != ids.end()) std::rotate(ids.begin(), at, at + 1);
                for (u64 id : ids) {
                    Channel c;
                    Save v;
                    v.id = id;
                    v.broken = !load_channel(s->nand, id, s->set.language, c);
                    v.title = c.name;
                    v.sub = c.line2;
                    v.blocks = channel_blocks(s->nand, id);
                    if (id == temporary) {
                        // Only to be erased; under its own name stands whose it is.
                        c.temporary = v.no_copy = v.no_move = true;
                        v.broken = false;
                        v.title = s->files.text(kMsgSdMenuData);
                        v.sub = c.name;
                    }
                    if (job->saves.size() < kPerPage) job->pictures[job->saves.size()] = picture_of(*s, c, v.broken);
                    job->saves.push_back(std::move(v));
                    job->channels.push_back(std::move(c));
                }
                job->free = free_blocks(s->nand);
            } else if (!card) {
                for (u64 id : list_saves(s->nand)) job->saves.push_back(load_save(s->nand, id));
                job->free = free_blocks(s->nand);
            } else if (Nand* sd = s->open_card ? s->open_card() : nullptr) {
                if (!channels) job->saves = list_card_saves(*s, *sd);
                else if (s->card_decrypt) for (CardChannel& e : SdChannels::list(*sd, s->nand, s->card_decrypt, s->set.language)) {
                    Channel c = std::move(e.channel);
                    Save v;
                    v.id = c.id;
                    v.blocks = (e.bytes + 0x1FFFF) / 0x20000;
                    v.broken = e.broken;
                    // The icons of the first page now; a later page's as it arrives.
                    if (job->saves.size() < kPerPage) {
                        v.broken = v.broken || !SdChannels::icon(*sd, s->nand, s->card_decrypt, c);
                        job->pictures[job->saves.size()] = picture_of(*s, c, v.broken);
                    }
                    v.title = v.broken ? "???" : c.name;
                    v.sub = v.broken ? "" : c.line2;
                    job->saves.push_back(std::move(v));
                    job->channels.push_back(std::move(c));
                }
                job->free = card_free_blocks(*s);
            }
        } catch (const Error&) {}
        job->done = true;
    });
}

void DataScreen::take() {
    saves_ = std::move(job_->saves);
    channels_ = std::move(job_->channels);
    entries_ = std::move(job_->entries);
}

bool DataScreen::there() const { return kind_ == kGameCube ? s_.memcard[tab_] : tab_ == kWiiTab || s_.card; }

u32 DataScreen::arrival_note() const { return kind_ == kGameCube ? job_->note : there() ? 0 : kMsgNoCard; }

void DataScreen::arrive() {
    if (there() != was_there_) { read(); return; }    // put in or taken out while it was being read
    const u32 note = arrival_note();
    take();
    free_ = job_->free;
    if (note) {
        base_.set_text("T_Error_00", s_.files.text(note));
        base_.at("N_Error").show(true);
        run(text_p_, text_in_);
        message_ = true;
        state_ = kMessage;
    } else {
        boxes_in();
        state_ = kBoxesIn;
    }
}

void DataScreen::say(u32 message) {
    saying_ = message;
    run(said_p_, said_);
}

// Copying, moving and erasing save data are left to the Wii Menu, as are copying and moving channels:
// they have not worked on a console. (Erasing a channel only takes it off this menu.)
const char* DataScreen::elsewhere(Act act) const {
    if (kind_ != kChannels) return "To manage save data, please\ngo to the regular Wii Menu.";
    if (act != kActErase) return "To copy or move channels,\nplease go to the regular\nWii Menu.";
    return nullptr;
}

void DataScreen::press(Act act) {
    act_ = act;
    check_.reset();
    state_ = kPress;
    if (elsewhere(act)) return;
    if (act == kActErase && (tab_ == kWiiTab || kind_ == kGameCube)) return;
    // What stands in the way is looked into while the button flashes.
    const Save& v = saves_[boxes_[open_].save];
    std::shared_ptr<Work> check = std::make_shared<Work>();
    check_ = check;
    Shared* s = &s_;
    const u64 id = v.id;
    const bool moving = act == kActMove, no_move = v.no_move, no_copy = v.no_copy || (kind_ == kChannels && v.broken), present = s_.card;
    const bool channel = kind_ == kChannels;
    const bool erasing = act == kActErase, from_card = tab_ == kSdTab;    // erasing: only of a card's save comes here
    if (kind_ == kGameCube) {
        const int slot = tab_, other = 1 - tab_;
        const GcCards::Entry file = entries_[v.id];
        const bool there = s_.memcard[other];
        s_.background([s, check, file, slot, other, moving, there] {
            const GcCopy c = there && s->gc_cards ? may_copy_gc_save(*s->gc_cards, slot, file, moving) : GcCopy::kNoCard;
            switch (c) {
            case GcCopy::kOk: break;
            case GcCopy::kNoCard: check->note = (moving ? kMsgGcNoCardToMove : kMsgGcNoCardToCopy) + other; break;
            case GcCopy::kUnusable: check->note = (moving ? kMsgGcDeviceToMove : kMsgGcDeviceToCopy) + other; break;
            case GcCopy::kProtected: check->note = moving ? kMsgCantMove : kMsgGcCantCopy; break;
            case GcCopy::kExists: check->note = moving ? kMsgGcExistsToMove : kMsgGcExistsToCopy; break;
            case GcCopy::kNoRoom: check->note = moving ? kMsgGcNoRoomToMove : kMsgGcNoRoomToCopy; break;
            case GcCopy::kFailed: check->note = moving ? kMsgMoveFailed : kMsgCopyFailed; break;
            }
            check->done = true;
        });
        return;
    }
    s_.background([s, check, id, moving, no_move, no_copy, present, erasing, from_card, channel] {
        try {
            if (erasing) {
                if (!present || !s->card_store || !s->open_card || !s->open_card()) check->note = kMsgCardFailed;
            } else if (no_copy) check->note = moving ? kMsgCantMove : kMsgCantCopy;
            else if (from_card) {
                if (!present) check->note = kMsgNoCard;
                else if (channel) {
                    Nand* card = s->open_card ? s->open_card() : nullptr;
                    if (!card) check->note = kMsgCardBad;
                    else check->note = card_note(may_install_channel(*s, *card, id), moving);
                } else if (may_restore_save(*s, id) == CardRestore::kExists) check->note = kMsgOnWii;
            }
            else if (moving && no_move) check->note = kMsgPartOnly;
            else if (!present) check->note = kMsgNoCard;
            else if (Nand* card = s->open_card ? s->open_card() : nullptr) {
                switch (channel ? may_copy_channel_to_card(*s, *card, id) : may_copy_save_to_card(*s, *card, id)) {
                case CardCopy::kOk: break;
                case CardCopy::kExists: check->note = kMsgOnCard; break;
                case CardCopy::kNoRoom: check->note = kMsgCardFull; break;
                case CardCopy::kFailed: check->note = kMsgCardFailed; break;
                }
            } else check->note = kMsgCardBad;
        } catch (const Error& e) { report("data management: %s", e.what()); check->note = kMsgCardFailed; }
        if (check->note) report("data management: %08x%08x refused with message %u", (unsigned)(id >> 32), (unsigned)id, (unsigned)check->note);
        check->done = true;
    });
}

void DataScreen::start_work() {
    const u64 id = saves_[boxes_[open_].save].id;
    std::shared_ptr<Work> work = std::make_shared<Work>();
    work_ = work;
    Shared* s = &s_;
    const bool channel = kind_ == kChannels;
    const Act act = act_;
    const bool from_card = tab_ == kSdTab;
    s_.no_home = true;
    s_.play("WIPL_SE_COPYING");
    if (Pane* q = win_.pane("N_Wait")) q->show(true);
    if (wait_) { wait_p_.start(wait_); wait_p_.loop = true; wait_p_.to = (float)wait_->frames; wait_p_.apply(); }
    if (kind_ == kGameCube) {
        const int slot = tab_;
        const GcCards::Entry file = entries_[id];
        say(act == kActErase ? kMsgErasing : act == kActMove ? kMsgGcMoving : kMsgGcCopying);
        const u32 now = seconds_since_2000(s_.clock);
        s_.background([s, work, file, slot, act, now] {
            if (act == kActErase) {
                work->ok = erase_gc_save(*s->gc_cards, slot, file);
                work->note = work->ok ? kMsgErased : kMsgEraseFailed;
            } else {
                const bool moving = act == kActMove;
                work->ok = copy_gc_save(*s->gc_cards, slot, file, moving, now) == GcCopy::kOk;
                work->note = work->ok ? (moving ? kMsgMoved : kMsgCopied) : (moving ? kMsgMoveFailed : kMsgCopyFailed);
            }
            work->done = true;
        });
        state_ = kWorking;
        return;
    }
    say(act == kActErase ? (from_card ? kMsgErasingCard : kMsgErasing)
        : act == kActMove ? (from_card ? kMsgMovingToWii : kMsgMoving) : from_card ? kMsgToWii : kMsgCopying);
    if (channel && (from_card ? act != kActErase : act != kActCopy)) s_.channels_changed = true;
    s_.background([s, work, id, channel, act, from_card] {
        const bool moving = act == kActMove;
        try {
            if (act == kActErase && channel && !from_card) {
                // Off the menu only: the channel stays installed.
                s->library.erase(id);
                work->ok = s->library.save(*s);
                if (!work->ok) s->library.restore(id);
                work->note = work->ok ? kMsgErased : kMsgEraseFailed;
            } else if (act == kActErase) {
                work->ok = from_card ? s->card_store->remove(channel ? card_channel_path(id) : card_save_path(id)) : erase_save(*s, id);
                work->note = work->ok ? kMsgErased : kMsgEraseFailed;
            } else if (from_card && channel) {
                Nand* card = s->open_card ? s->open_card() : nullptr;
                const CardInstall r = card ? install_channel_from_card(*s, *card, id) : CardInstall::kFailed;
                // The card's copy goes only when what it holds is on the console.
                work->ok = r == CardInstall::kShown || (r == CardInstall::kOk && (!moving || s->card_store->remove(card_channel_path(id))));
                work->note = work->ok ? (moving ? kMsgMoved : kMsgCopied) : card_note(r, moving);
                if (!work->ok && !work->note) work->note = moving ? kMsgMoveFailed : kMsgCopyFailed;
            } else if (!from_card) {
                // A move is a copy, and then, only if all of it is on the card, an erase.
                work->ok = (channel ? copy_channel_to_card(*s, id) : copy_save_to_card(*s, id)) == CardCopy::kOk;
                if (work->ok && moving) work->ok = channel ? erase_channel(*s, id) : erase_save(*s, id);
                work->note = work->ok ? (moving ? kMsgMoved : kMsgCopied) : (moving ? kMsgMoveFailed : kMsgCopyFailed);
            } else {
                Nand* card = s->open_card ? s->open_card() : nullptr;
                const CardRestore r = card ? restore_save_from_card(*s, *card, id) : CardRestore::kFailed;
                // The card's file goes only when all of it is on the console.
                work->ok = r == CardRestore::kOk && (!moving || s->card_store->remove(card_save_path(id)));
                switch (r) {
                case CardRestore::kOk: work->note = work->ok ? (moving ? kMsgMoved : kMsgCopied) : kMsgMoveFailed; break;
                case CardRestore::kPartly: work->note = moving ? kMsgNotAllMoved : kMsgNotAllCopied; break;
                case CardRestore::kExists: work->note = kMsgOnWii; break;
                case CardRestore::kNotPlayed: work->note = moving ? kMsgPlayToMove : kMsgPlayToCopy; break;
                case CardRestore::kNoRoom: work->note = kMsgWiiFull; break;
                default: work->note = moving ? kMsgMoveFailed : kMsgCopyFailed; break;
                }
            }
        } catch (const Error& e) { report("data management: %s", e.what()); work->ok = false; work->note = kMsgCopyFailed; }
        report("data management: act %d on %s %08x%08x from %s: %s (message %u)", (int)act, channel ? "channel" : "save", (unsigned)(id >> 32), (unsigned)id,
               from_card ? "the card" : "the console", work->ok ? "done" : "failed", (unsigned)work->note);
        work->done = true;
    });
    state_ = kWorking;
}

void DataScreen::restore_buttons() {
    for (int k = 0; k < 3; k++) {
        btn_on_[k] = false;
        btn_p_[k] = btn_flash_p_[k] = Play();
        if (btn_off_[k]) btn_off_[k]->apply((float)(btn_off_[k]->frames - 1));
        if (btn_flash_[k]) btn_flash_[k]->apply(0);
    }
}

void DataScreen::clear_window() {
    for (const char* n : {"T_Title_00", "T_Title_01", "T_Title_02", "T_Title_03", "T_Block_00", "T_Block_02"})
        if (win_.pane(n)) win_.set_text(n, " ");     // the channel's window has two of each
    for (const char* n : {"Banner_00", "Banner_01", "BlockLine", "BlockLine01"})
        if (Pane* q = win_.pane(n)) q->show(false);
}

void DataScreen::finish_work() {
    s_.play("WIPL_SE_COPY_FINISH");
    wait_p_ = Play();
    if (act_ != kActCopy) window_picture_.reset();    // a copied channel stays in its window
    if (Pane* q = win_.pane("N_Wait")) q->show(false);
    say(work_->note);
    reloaded_ = act_ == kActCopy;                     // nothing here is changed by a copy
    if (!reloaded_) read();                           // the grid behind, without what has gone
    state_ = kSaid;
}

void DataScreen::step_act(bool input) {
    if (saying_ && said_p_.at >= kWordsAt) {
        win_.set_text("T_Message_00", s_.files.text(saying_));
        saying_ = 0;
    }
    auto decline = [this] {
        win_.set_text("T_Message_00", " ");
        run(buttons_p_, buttons_out_, true);
        bar_ = kShow;
        restore_buttons();
        state_ = kDeclined;
    };
    switch (state_) {
    case kPress:
        if (!finished(btn_flash_p_[act_]) || (check_ && !check_->done)) break;
        run(buttons_p_, buttons_out_);
        if (elsewhere(act_) || (check_ && check_->note)) {
            win_.set_text("T_Message_00", elsewhere(act_) ? std::string(elsewhere(act_)) : s_.files.text(check_->note));
            bar_word_ = kMsgOk;
            bar_ = kBlink;
            state_ = kNote;
            break;
        }
        win_.set_text("T_Message_00", s_.files.text(act_ == kActErase ? kMsgEraseAsk
            : kind_ == kGameCube ? (act_ == kActMove ? kMsgGcMoveAsk : kMsgGcCopyAsk) + 2 * (1 - tab_)
            : act_ == kActMove ? (tab_ == kSdTab ? kMsgMoveToWiiAsk : kMsgMoveAsk) : tab_ == kSdTab ? kMsgToWiiAsk : kMsgCopyAsk));
        bar_ = kHide;
        state_ = kAskComing;
        break;
    case kAskComing:
        if (!finished(buttons_p_)) break;
        if (!ask_.load()) { decline(); break; }
        ask_.ask("", s_.files.text(kMsgYes), s_.files.text(kMsgNo), 1);
        state_ = kAsking;
        break;
    case kAsking:
        if (!ask_.step(input)) break;
        if (ask_.chosen() == 0) start_work();
        else decline();
        break;
    case kDeclined:
        if (finished(buttons_p_)) state_ = kWindow;
        break;
    case kWorking:
        if (!work_->done || !finished(said_p_)) break;
        if (kind_ == kChannels && work_->ok && act_ != kActCopy) {     // a cover comes over the channel's window first
            clear_window();
            if (Pane* q = win_.pane(s_.proj.wide ? "Cover_16x9_del" : "Cover_4x3_del")) q->show(true);
            run(cover_p_, cover_in_);
            state_ = kClearing;
        } else {
            if (work_->ok && act_ != kActCopy) clear_window();
            finish_work();
        }
        break;
    case kClearing:
        if (finished(cover_p_)) finish_work();
        break;
    case kSaid:
        if (!reloaded_ && job_->done) {
            take();
            if (kind_ == kGameCube) free_ = job_->free;      // its count changes as soon as it is read
            if (page_ && page_ * kPerPage >= (int)saves_.size()) page_--;
            fill_page();
            reloaded_ = true;
        }
        if (reloaded_ && finished(said_p_) && !saying_) {
            run(said_p_, said_out_);
            bar_ = kShow;
            state_ = kDone;
        }
        break;
    case kDone:
        if (!finished(said_p_)) break;
        win_.at("Mask_00").show(false);
        win_.at("N_Window").show(false);
        open_ = -1;
        window_picture_.reset();
        free_ = job_->free;
        s_.no_home = false;
        state_ = kNormal;
        break;
    default:
        break;
    }
}

void DataScreen::run(Play& p, const Anim* a, bool backwards) {
    if (backwards) p.back(a); else p.once(a);
    p.next();
    p.apply();
}

int DataScreen::pages_after() const { return saves_.empty() ? 0 : ((int)saves_.size() - 1) / kPerPage - page_; }

void DataScreen::place_boxes() {
    for (int i = 0; i < kPerPage; i++) {
        const Mtx m = base_.world(fmt("N_Data_b_%02d", i), s_.proj);
        boxes_[i].x = m.m[0][3] / s_.proj.adjust();    // the grid is spread the same on a 16:9 screen
        boxes_[i].y = m.m[1][3];
        Pane& own = boxes_[i].lyt->at(root_);
        own.srt[Pane::X] = boxes_[i].x;
        own.srt[Pane::Y] = boxes_[i].y;
    }
}

void DataScreen::fill_page() {
    for (int i = 0; i < kPerPage; i++) {
        Box& b = boxes_[i];
        const int n = page_ * kPerPage + i;
        b.save = n < (int)saves_.size() ? n : -1;
        b.icons.clear();
        b.picture = page_ ? nullptr : job_->pictures[i];
        if (b.save < 0 || kind_ == kChannels) continue;
        const Save& s = saves_[b.save];
        const int side = kind_ == kGameCube ? 32 : 48;
        const size_t bytes = (size_t)side * side * 2;
        for (size_t at = 0; at + bytes <= s.icons.size(); at += bytes) b.icons.push_back(gfx::tex_native(5, side, side, View(s.icons.data() + at, bytes)));
        b.clock.start(s.speed, s.flags);
    }
    // The icons of a later page are read as it arrives.
    pictures_.reset();
    if (kind_ != kChannels || !page_) return;
    std::shared_ptr<Pictures> job = std::make_shared<Pictures>();
    pictures_ = job;
    std::vector<std::pair<Channel, bool>> page;
    for (const Box& b : boxes_) if (b.save >= 0) page.push_back({channels_[b.save], saves_[b.save].broken});
    Shared* s = &s_;
    const bool card = tab_ == kSdTab;
    s_.background([s, job, page, card] {
        Nand* sd = card && s->open_card ? s->open_card() : nullptr;
        for (size_t i = 0; i < page.size(); i++) {
            Channel c = page[i].first;
            bool broken = page[i].second;
            if (card) {
                try { broken = broken || !sd || !SdChannels::icon(*sd, s->nand, s->card_decrypt, c); }
                catch (const Error&) { broken = true; }
                job->card[i] = c;
                job->broken[i] = broken;
            }
            job->at[i] = picture_of(*s, c, broken);
        }
        job->done = true;
    });
}

void DataScreen::boxes_in() {
    place_boxes();
    fill_page();
    for (Box& b : boxes_) {
        b.lyt->at(root_).show(true);
        b.point = Play();
        b.over = false;
        run(b.fade, b.in);
    }
}

void DataScreen::boxes_out() {
    balloons_.drop();
    for (Box& b : boxes_) {
        b.save = -1;
        run(b.fade, b.out);
    }
}

bool DataScreen::boxes_idle() const {
    for (const Box& b : boxes_) if (!finished(b.fade)) return false;
    return true;
}

void DataScreen::arrows() {
    for (int i = 0; i < 2; i++) {
        const bool can = state_ == kNormal && (i ? pages_after() > 0 : page_ > 0);
        if (can == arrow_shown_[i]) continue;
        arrow_shown_[i] = can;
        if (can) {
            base_.at(i ? "N_ArwR" : "N_ArwL").show(true);
            run(point_p_[i], off_[i]);
            point_p_[i].at = point_p_[i].to;
            point_p_[i].apply();
            run(arrow_p_[i], appear_[i]);
            if (!loop_p_.on && loop_) { loop_p_.start(loop_); loop_p_.loop = true; loop_p_.to = (float)loop_->frames; }
        } else {
            run(arrow_p_[i], lost_[i]);
        }
    }
}

void DataScreen::scroll(int dir, bool pressed) {
    balloons_.drop();
    for (Box& b : boxes_) b.over = false;
    s_.play("WSD_SELECT");
    run(move_p_, move_[dir > 0]);
    if (pressed) run(press_p_[dir > 0], press_[dir > 0]);
    page_ += dir;
    state_ = kScrolling;
    for (Box& b : boxes_) { b.save = -1; b.picture.reset(); }      // the page comes in bare, and is filled where it stops
}

void DataScreen::open_window(int i) {
    const Save& s = saves_[boxes_[i].save];
    open_ = i;
    balloons_.clear();
    s_.play("WIPL_SE_DECIDE");
    win_.at("Mask_00").show(true);
    win_.at("N_Window").show(true);
    // As it was before anything was erased from it.
    if (buttons_out_) buttons_out_->apply(0);
    if (said_out_) said_out_->apply(0);
    if (said_) said_->apply(0);
    win_.set_text("T_Message_00", " ");
    if (Pane* q = win_.pane("N_Wait")) q->show(false);
    saying_ = 0;
    // A GameCube save's buttons all look alike, whatever may be done with it.
    if (Pane* q = win_.pane("BaseMove_off")) q->show(s.no_move && kind_ != kGameCube);
    if (Pane* q = win_.pane("BaseMove_off_00")) q->show(s.no_copy && kind_ != kGameCube);
    const bool wide = kind_ == kChannels && s_.proj.wide;
    win_.at(wide ? "BlockLine01" : "BlockLine").show(true);
    win_.set_text(wide ? "T_Title_02" : "T_Title_00", s.broken ? "???" : s.title);
    win_.set_text(wide ? "T_Title_03" : "T_Title_01", s.broken ? "" : s.sub);
    win_.set_text(wide ? "T_Block_02" : "T_Block_00", std::to_string(s.blocks));
    if (kind_ == kChannels) {
        for (const char* n : {"Cover_16x9_del", "Cover_4x3_del"}) if (Pane* q = win_.pane(n)) q->show(false);
        // The window's own icon, from the start of its animation.
        window_picture_.reset();
        // A card channel of a page just turned to may not have its icon read yet.
        Channel& c = channels_[boxes_[i].save];
        if (tab_ == kSdTab && !s.broken && !c.data && s_.open_card)
            if (Nand* sd = s_.open_card()) SdChannels::icon(*sd, s_.nand, s_.card_decrypt, c);
        window_picture_ = picture_of(s_, c, s.broken || (tab_ == kSdTab && !c.data));
    } else if (kind_ == kGameCube) {
        // The banner, or for a save without one its icon.
        const bool has = !s.banner.empty();
        win_.at("Banner_00").show(has);
        win_.at("Banner_01").show(!has && !boxes_[i].icons.empty());
        if (has) {
            banner_ = gfx::tex_native(5, 96, 32, View(s.banner));
            if (banner_) win_.set_texture("Banner_00", 0, banner_);
        }
    } else {
        win_.at("Banner_00").show(true);
        banner_ = s.broken ? broken_banner_ : gfx::tex_native(5, 192, 64, View(s.banner));
        if (banner_) win_.set_texture("Banner_00", 0, banner_);
    }
    restore_buttons();
    from_x_ = boxes_[i].x;
    from_y_ = boxes_[i].y;
    t_ = 0;
    closing_ = false;
    run(win_p_, win_in_);
    Pane& w = win_.at("N_Window");
    w.srt[Pane::X] = from_x_;
    w.srt[Pane::Y] = from_y_;
    bar_ = kBlink;
    state_ = kOpening;
}

void DataScreen::close_window() {
    window_picture_.reset();
    run(win_p_, win_out_);
    bar_ = kBlink;
    state_ = kClosing;
}

void DataScreen::step_window(bool input) {
    static const char* const kBound[] = {"B_Move_00", "B_Copy_00", "B_Del_00"};
    for (int k = 0; k < 3; k++) {
        auto under = [&](const Pointer& p) { return win_.hit(kBound[k], p.x, p.y, s_.proj); };
        const bool on = input && s_.any(under);
        if (on != btn_on_[k]) {
            btn_on_[k] = on;
            run(btn_p_[k], on ? btn_over_[k] : btn_off_[k]);
            if (on) s_.hover("WIPL_SE_BT_TARGETTING", under);
        }
        if (input && s_.pressed(kA, under)) {
            s_.play("WIPL_SE_DECIDE");
            run(btn_flash_p_[k], btn_flash_[k]);
            press((Act)k);
            break;
        }
    }
}

bool DataScreen::step(bool input, bool back, bool flashing) {
    t_++;
    for (Play* p : {&data_p_, &select_p_, &tab_p_[0], &tab_p_[1], &text_p_, &move_p_, &loop_p_, &arrow_p_[0], &arrow_p_[1],
                    &point_p_[0], &point_p_[1], &press_p_[0], &press_p_[1], &win_p_, &btn_p_[0], &btn_p_[1], &btn_p_[2],
                    &btn_flash_p_[0], &btn_flash_p_[1], &btn_flash_p_[2], &buttons_p_, &said_p_, &wait_p_, &cover_p_})
        if (p->on) { p->next(); p->apply(); }
    for (Box& b : boxes_) {
        for (Play* p : {&b.fade, &b.point})
            if (p->on) { p->next(); p->apply(); }
        if (b.save >= 0) b.clock.step();
        if (b.picture) b.picture->advance();
    }
    if (window_picture_) window_picture_->advance();
    if (pictures_ && pictures_->done) {
        for (int i = 0; i < kPerPage; i++) {
            if (boxes_[i].save < 0) continue;
            boxes_[i].picture = pictures_->at[i];
            if (tab_ != kSdTab) continue;
            channels_[boxes_[i].save] = pictures_->card[i];
            saves_[boxes_[i].save].broken = pictures_->broken[i];
        }
        pictures_.reset();
    }
    balloons_.step();

    switch (state_) {
    case kComing:
        if (finished(data_p_)) { run(select_p_, select_in_); state_ = kIn; }
        break;
    case kIn:
        if (finished(select_p_) && job_->done) arrive();
        break;
    case kBoxesIn:
        if (boxes_idle()) state_ = kNormal;
        break;
    case kMessageGoing:                               // the words go, then the tabs change over
        if (finished(text_p_)) { run(select_p_, tab_flash_[tab_]); state_ = kTab; }
        break;
    case kTab:                                        // the old page going, the tab changing over
        // The new page comes as soon as the old has gone; only the words wait for the tabs.
        if (!job_->done || !boxes_idle() || (arrival_note() && !finished(select_p_))) break;
        arrive();
        break;
    case kScrolling:
        place_boxes();
        if (finished(move_p_)) {
            if (move_[0]) move_[0]->apply(0);
            base_.at("N_DataAll_00").srt[Pane::X] = 0;
            place_boxes();
            fill_page();
            state_ = kNormal;
        }
        break;
    case kOpening:
    case kClosing:
        break;
    case kWindow:
        if (back) closing_ = true;
        if (closing_) { if (!flashing) close_window(); }
        else step_window(input);
        break;
    case kNote:
        if (!back) break;
        win_.set_text("T_Message_00", " ");
        run(buttons_p_, buttons_out_, true);
        restore_buttons();
        bar_word_ = kMsgBack;
        bar_ = kBlink;
        state_ = kDeclined;
        break;
    case kNormal:
    case kMessage:
    case kLeaving:
        break;
    default:
        step_act(input);
        break;
    }

    // The card taken out from under its saves.
    if (state_ == kNormal && !there()) {
        balloons_.drop();
        base_.at("N_Capa_00").show(false);
        page_ = 0;
        boxes_out();
        for (Box& b : boxes_) b.picture.reset();
        read();
        state_ = kTab;
    }
    // One put in where there was none, or taken out of a slot that had something to say of it.
    if (state_ == kMessage && there() != was_there_ && finished(text_p_)) {
        run(text_p_, text_out_);
        message_ = false;
        read();
        state_ = kTab;
    }

    if (state_ == kOpening) {
        Pane& w = win_.at("N_Window");
        const float f = clamp01((float)(t_ - 1) / kZoom);
        w.srt[Pane::X] = from_x_ * (1 - f);
        w.srt[Pane::Y] = from_y_ * (1 - f);
        if (finished(win_p_) && t_ > kZoom) state_ = kWindow;
    } else if (state_ == kClosing && finished(win_p_)) {
        win_.at("Mask_00").show(false);
        win_.at("N_Window").show(false);
        open_ = -1;
        state_ = kNormal;
    }

    if ((state_ == kNormal || state_ == kMessage) && back) {
        for (int i = 0; i < 2; i++) if (arrow_shown_[i]) { arrow_shown_[i] = false; run(arrow_p_[i], lost_[i]); }
        run(data_p_, data_out_);
        if (message_) run(text_p_, text_out_); else boxes_out();
        for (Box& b : boxes_) b.picture.reset();
        message_ = false;
        state_ = kLeaving;
    } else if (state_ == kNormal || state_ == kMessage) {
        // The two tabs: the one that is up takes no notice.
        for (int k = 0; k < 2; k++) {
            if (k == tab_) continue;
            auto under = [&](const Pointer& p) { return base_.hit(k ? "B_SelectSd_00" : "B_SelectWii_00", p.x, p.y, s_.proj); };
            const bool on = input && s_.any(under);
            if (on != tab_over_on_[k]) {
                tab_over_on_[k] = on;
                if (on) { run(tab_p_[k], tab_over_[k]); s_.hover("WIPL_SE_BT_TARGETTING", under); }
                else run(tab_p_[k], tab_off_[k], true);
            }
            if (input && s_.pressed(kA, under)) {
                s_.play("WIPL_SE_BT_PUSH");
                tab_ = k;
                page_ = 0;
                tab_over_on_[k] = false;
                tab_p_[k] = Play();
                base_.at("N_Capa_00").show(false);
                if (message_) {
                    run(text_p_, text_out_);
                    state_ = kMessageGoing;
                } else {
                    run(select_p_, tab_flash_[k]);
                    boxes_out();
                    for (Box& b : boxes_) b.picture.reset();
                    state_ = kTab;
                }
                message_ = false;
                read();
                break;
            }
        }
    }

    if (state_ == kNormal) {
        for (int i = 0; i < kPerPage; i++) {
            Box& b = boxes_[i];
            auto under = [&](const Pointer& p) { return b.lyt->hit(bound(), p.x, p.y, s_.proj); };
            const bool on = input && s_.any(under);
            if (on != b.over) {
                b.over = on;
                run(b.point, on ? b.on : b.off);
                if (on) s_.hover("WIPL_SE_BT_TARGETTING", under);
            }
        }
        int pointed = -1;
        for (int i = 0; i < kPerPage; i++) if (boxes_[i].over && boxes_[i].save >= 0) pointed = i;
        if (pointed >= 0) {
            const Box& b = boxes_[pointed];
            const Save& s = saves_[b.save];
            Balloons::Place at;
            at.x = b.x;
            at.y = b.y - 55;
            at.left = -kEdge;
            at.right = kEdge;
            balloons_.point(s.broken ? "???" : s.title, at);
        } else {
            balloons_.point("", Balloons::Place());
        }
        for (int i = 0; i < 2; i++) {
            auto under = [&](const Pointer& p) { return arrow_shown_[i] && base_.hit(i ? "B_ArwR" : "B_ArwL", p.x, p.y, s_.proj); };
            const bool on = input && s_.any(under);
            if (on != arrow_on_[i]) {
                arrow_on_[i] = on;
                if (arrow_shown_[i]) run(point_p_[i], on ? over_[i] : off_[i]);
                if (on) s_.hover("WIPL_SE_BT_TARGETTING", under);
            }
        }
        if (input) {
            const bool left = page_ > 0, right = pages_after() > 0;
            if (left && (s_.pressed(kA, [&](const Pointer& p) { return base_.hit("B_ArwL", p.x, p.y, s_.proj); }))) scroll(-1, true);
            else if (right && (s_.pressed(kA, [&](const Pointer& p) { return base_.hit("B_ArwR", p.x, p.y, s_.proj); }))) scroll(1, true);
            else if (left && (s_.down() & kPrev)) scroll(-1, false);
            else if (right && (s_.down() & kNext)) scroll(1, false);
            else if (pointed >= 0 && s_.pressed(kA, [&](const Pointer& p) { return boxes_[pointed].lyt->hit(bound(), p.x, p.y, s_.proj); }))
                open_window(pointed);
        }
    }
    arrows();
    // "Blocks Open" shows with the memory's own page.
    const bool count = there() && free_ >= 0 && state_ != kComing && state_ != kIn && state_ != kBoxesIn && state_ != kTab && state_ != kMessage && state_ != kMessageGoing && state_ != kLeaving;
    if (count) {
        std::string label = s_.files.text(kMsgBlocksOpen);
        while (!label.empty() && label.back() == ' ') label.pop_back();
        base_.set_text("T_Capa_00", label + " " + std::to_string(free_) + s_.files.text(kMsgBlank));
        base_.at("N_Capa_00").show(true);
        base_.at("T_Capa_00").show(true);
    }
    if (state_ == kLeaving && finished(data_p_) && boxes_idle()) return true;
    return false;
}

// An icon cut to the middle of its box or window; the halves are in layout units.
void DataScreen::draw_picture(Picture& picture, float x, float y, float scale, float half_w, float half_h) {
    const Projection& p = s_.proj;
    const float cx = p.cx + x * p.kx, cy = p.cy - y * p.ky;
    const int x0 = (int)(cx - half_w * p.kx), y0 = (int)(cy - half_h * p.ky);
    gfx::scissor(x0, y0, (int)(2 * half_w * p.kx), (int)(2 * half_h * p.ky));
    picture.draw(p, Mtx::translate(x, y) * Mtx::scale(scale, scale));
}

void DataScreen::draw() {
    const bool wide = s_.proj.wide;
    base_.draw(s_.proj);
    for (Box& b : boxes_) {
        if (kind_ == kChannels) {
            b.lyt->draw(s_.proj);
            // The icon shows once its box is all there, and not while a page slides.
            if (!b.picture || b.save < 0 || state_ == kScrolling || (b.fade.on && b.fade.a == b.in && !finished(b.fade))) continue;
            const float scale = b.lyt->at(wide ? "N_Atari16x9" : "N_Atari4x3").srt[Pane::SX] * b.lyt->at(wide ? "N_Data_01" : "N_Data_00").srt[Pane::SX];
            draw_picture(*b.picture, b.x, b.y, scale, wide ? 51.0f : 38.4f, 28.8f);
            Pane& cover = b.lyt->at(wide ? "DataBaseCover_01" : "DataBaseCover_00");
            cover.show(true);
            b.lyt->draw_only(cover.name, s_.proj);
            cover.show(false);
            gfx::scissor_off();
            continue;
        }
        Pane& icon = b.lyt->at("DataBanner_00");
        const bool has = b.save >= 0 && state_ != kLeaving && state_ != kTab;
        const Tex t = !has ? nullptr : saves_[b.save].broken || b.icons.empty() ? broken_icon_ : b.icons[std::min<size_t>(b.clock.frame(), b.icons.size() - 1)];
        icon.show(t != nullptr);
        if (t) b.lyt->set_texture("DataBanner_00", 0, t);
        b.lyt->draw(s_.proj);
    }
    balloons_.draw();
    for (const char* n : {"N_ArwL", "N_ArwR"}) base_.draw_only(n, s_.proj);
    if (kind_ == kGameCube && open_ >= 0 && boxes_[open_].save >= 0 && !boxes_[open_].icons.empty()) {
        const Box& b = boxes_[open_];
        win_.set_texture("Banner_01", 0, b.icons[std::min<size_t>(b.clock.frame(), b.icons.size() - 1)]);
    }
    win_.draw(s_.proj);
    // The window's icon comes once the window has arrived, under the frame that rounds its corners.
    const bool acting = (state_ >= kPress && state_ <= kClearing) || state_ == kNote;
    if (window_picture_ && (state_ == kWindow || acting || (state_ == kOpening && win_p_.at > 15))) {
        const Mtx m = win_.world(wide ? "N_Atari16x9" : "N_Atari4x3", s_.proj);
        draw_picture(*window_picture_, m.m[0][3], m.m[1][3], 1, wide ? 85.0f : 64.0f, 48);
        gfx::scissor_off();
        win_.draw_only(wide ? "N_Mask16x9" : "N_Mask4x3", s_.proj);
        if (state_ == kClearing)                      // the cover comes over it
            win_.draw_only(wide ? "Cover_16x9_del" : "Cover_4x3_del", s_.proj);
    }
    ask_.draw();
}

}  // namespace mnw
