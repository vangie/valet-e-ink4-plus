#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <esp_timer.h>
#include "assets/lang_cellular.h"
#include "business/telephony/phone_call.h"
#include "business/telephony/phone_contacts.h"
#include "ui/apps/telephony/phone_views.h"
#include "ui/common/drawing/font/font_awesome.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/drawing/ui_scale.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/drawing/font/valet_fonts.h"
#include "ui/home/valet_page.h"
#include "ui/common/widgets/screen_text.h"
#include "assets/lang_config.h"
#include "infra/storage/key_bindings.h"

// Valet 设计（模拟器 sim/ 新设计 → 来电）：不画头像；大字姓名（或号码）居中，号码灰字、状态在下面，
// 振铃时再加一行「按电源键拒接」；底部一条斜切两格：振铃「拒接 | 接听」，接通后「拨号键盘 | 结束」，
// 接听 / 结束是黑格。拨号键盘是方格键（同拨号页），收起键盘回到这一页。
static constexpr lv_coord_t kPad = kValetPageSide;
static constexpr lv_coord_t kActsH = 112;  // 底部斜切两格（模拟器 42 × 2.67）
static constexpr lv_coord_t kInfoTopPct = 12;  // 通话卡片：内容区顶部到头像
static constexpr lv_coord_t kDialpadTop = UiSy(16);
static constexpr lv_coord_t kNameGap = UiSy(24);
static constexpr lv_coord_t kNumberGap = UiSy(10);
static constexpr lv_coord_t kStatusGap = UiSy(12);
static constexpr lv_coord_t kDialpadNameGap = UiSy(8);
static constexpr lv_coord_t kFooterGap = 26;
static constexpr lv_coord_t kKeyGap = 13;
static constexpr lv_coord_t kHeaderRuleGap = UiSy(12);
static constexpr lv_coord_t kDtmfAreaH = UiSy(56);
static constexpr unsigned kDtmfMaxChars = 32;

enum class CallFooterMode : uint8_t {
    Incoming,  // 拒接 / 接听
    InCall,    // 结束 / 拨号键盘或收起
};

struct PhoneIncomingUi {
    lv_obj_t* root = nullptr;
    lv_obj_t* info = nullptr;
    lv_obj_t* hint_lbl = nullptr;  // 振铃时「按电源键拒接」
    lv_obj_t* name_lbl = nullptr;
    lv_obj_t* number_lbl = nullptr;
    lv_obj_t* status_lbl = nullptr;
    lv_obj_t* dialpad = nullptr;
    lv_obj_t* dtmf_lbl = nullptr;
    lv_obj_t* footer = nullptr;   // 底部斜切两格
    lv_obj_t* buttons[2] = {};    // 两格（拒接/接听，或拨号键盘/结束）
    lv_coord_t width = 0;
    lv_coord_t height = 0;
    lv_coord_t text_w = 0;
    lv_coord_t footer_top = 0;
};

static PhoneIncomingUi s_ui;
static uint32_t s_seen_sequence = 0;
static uint32_t s_seen_contacts = 0;
static int s_seen_elapsed = -1;
static std::string s_shown_name;
static std::string s_shown_number;
static bool s_caller_shown = false;  // 已按当前来电号码排过一次
static CallFooterMode s_footer_mode = CallFooterMode::Incoming;
static bool s_buttons_enabled = false;
static char s_dtmf[kDtmfMaxChars + 1] = {};

static void BuildFooter(CallFooterMode mode);
static void CreateDialpadPanel();
static void CloseDialpadPanel();

static void DisableButtons() {
    if (!s_buttons_enabled) {
        return;
    }
    s_buttons_enabled = false;
    for (lv_obj_t* btn : s_ui.buttons) {
        if (btn != nullptr) {
            lv_obj_remove_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        }
    }
}

static void OnRejectClicked(lv_event_t*) {
    PhoneCallReject();
    DisableButtons();
}

static void OnAnswerClicked(lv_event_t*) {
    PhoneCallAnswer();
    DisableButtons();
}

static void OnHangupClicked(lv_event_t*) {
    CloseDialpadPanel();
    PhoneCallHangup();
    DisableButtons();
}

static void OnDialpadClicked(lv_event_t*) {
    if (s_ui.dialpad != nullptr) {
        CloseDialpadPanel();
        return;
    }
    CreateDialpadPanel();
}

static void OnDtmfKeyClicked(lv_event_t* e) {
    const auto* key = static_cast<const PhoneDialKey*>(lv_event_get_user_data(e));
    if (key == nullptr || key->digit[0] == '\0') {
        return;
    }
    const char digit = key->digit[0];
    PhoneCallSendDtmf(digit);
    const size_t len = std::strlen(s_dtmf);
    if (len < kDtmfMaxChars) {
        s_dtmf[len] = digit;
        s_dtmf[len + 1] = '\0';
        lv_label_set_text(s_ui.dtmf_lbl, s_dtmf);
    }
}

// 名字：界面大号粗体；号码（只有数字和空格）用拨号页的 44 px 数字字库，更醒目
static const lv_font_t* NameFont(const char* name) {
    bool digits = name[0] != '\0';
    for (const char* p = name; *p; ++p) {
        if (!((*p >= '0' && *p <= '9') || *p == ' ' || *p == '+' || *p == '*' || *p == '#')) {
            digits = false;
            break;
        }
    }
    if (digits) {
        return &kValetDialFont;
    }
    const lv_font_t* large = UiFont(UiFontRole::LargeEmphasis);
    lv_point_t size{};
    lv_text_get_size(&size, name, large, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x <= s_ui.text_w ? large : UiFont(UiFontRole::Emphasis);
}

static const char* ZhEn(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}

// 振铃时提示哪个键能拒接（默认电源键短按；改过绑定就写改过的那个）
static const char* RejectHint() {
    struct Key { BindingKey key; const char* zh; const char* en; };
    static constexpr Key kKeys[] = {
        {BindingKey::Power, "按电源键拒接", "Power key declines"},
        {BindingKey::Boot, "按 AI 键拒接", "AI key declines"},
        {BindingKey::VolumeUp, "按音量加键拒接", "Volume up declines"},
        {BindingKey::VolumeDown, "按音量减键拒接", "Volume down declines"},
    };
    const BindingMask reject = BindingBit(BindingAction::RejectCall);
    for (const auto& k : kKeys) {
        if (KeyBindingsGet(k.key, false) & reject) {
            return ZhEn(k.zh, k.en);
        }
    }
    return "";
}

static void ApplyDialpadCallerLayout() {
    if (s_ui.info == nullptr) {
        return;
    }
    if (s_ui.dialpad != nullptr) {
        lv_obj_set_pos(s_ui.info, 0, kDialpadTop);
        lv_obj_add_flag(s_ui.number_lbl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_ui.hint_lbl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_margin_top(s_ui.name_lbl, 0, 0);
        lv_obj_set_style_margin_top(s_ui.status_lbl, kDialpadNameGap, 0);
        lv_obj_remove_flag(s_ui.name_lbl, LV_OBJ_FLAG_HIDDEN);
        if (s_shown_name.empty()) {
            const char* title = s_shown_number.empty() ? LangString_PHONE_UNKNOWN_NUMBER
                                                       : lv_label_get_text(s_ui.number_lbl);
            lv_label_set_text(s_ui.name_lbl, title);
            lv_obj_set_style_text_font(s_ui.name_lbl, NameFont(title), 0);
        }
    } else {
        // 名字 / 号码 / 状态 / 提示一组，在操作条上面的空间里上下居中
        lv_obj_set_style_margin_top(s_ui.name_lbl, 0, 0);
        lv_obj_set_style_margin_top(s_ui.status_lbl, kStatusGap * 2, 0);
        lv_obj_set_style_margin_top(s_ui.number_lbl, kNumberGap, 0);
        lv_obj_remove_flag(s_ui.name_lbl, LV_OBJ_FLAG_HIDDEN);
        const std::string formatted = s_shown_number.empty() ? std::string() : PhoneFormatNumber(s_shown_number);
        const char* title = !s_shown_name.empty() ? s_shown_name.c_str()
                          : s_shown_number.empty() ? LangString_PHONE_UNKNOWN_NUMBER : formatted.c_str();
        lv_label_set_text(s_ui.name_lbl, title);
        lv_obj_set_style_text_font(s_ui.name_lbl, NameFont(title), 0);
        lv_obj_set_flag(s_ui.number_lbl, LV_OBJ_FLAG_HIDDEN, s_shown_name.empty());
        lv_obj_set_flag(s_ui.hint_lbl, LV_OBJ_FLAG_HIDDEN,
                        s_footer_mode != CallFooterMode::Incoming || lv_label_get_text(s_ui.hint_lbl)[0] == '\0');
        lv_obj_update_layout(s_ui.info);
        lv_obj_set_pos(s_ui.info, 0, std::max<lv_coord_t>(0, (s_ui.footer_top - lv_obj_get_height(s_ui.info)) / 2));
    }
}

static void UpdateCaller(const PhoneCallSnapshot& snap) {
    const auto contacts = PhoneContactsGet();
    const PhoneContact* contact = PhoneFindContact(contacts, snap.number);
    const std::string name = contact != nullptr ? contact->name : std::string();
    const std::string number = snap.number;
    if (s_caller_shown && name == s_shown_name && number == s_shown_number) {
        return;
    }
    s_caller_shown = true;
    const std::string formatted = number.empty() ? std::string() : PhoneFormatNumber(number);
    lv_label_set_text(s_ui.number_lbl, number.empty() ? LangString_PHONE_UNKNOWN_NUMBER : formatted.c_str());
    lv_obj_set_style_text_font(s_ui.number_lbl, UiFont(UiFontRole::Body), 0);
    s_shown_name = name;
    s_shown_number = number;
    ApplyDialpadCallerLayout();
}

static void UpdateStatus(const PhoneCallSnapshot& snap, int elapsed_s) {
    char text[48];
    const char* status = LangString_PHONE_INCOMING_TITLE;
    switch (snap.phase) {
        case PhoneCallPhase::Preparing:
            status = LangString_PHONE_PREPARING;
            break;
        case PhoneCallPhase::Dialing:
            status = LangString_PHONE_DIALING;
            break;
        case PhoneCallPhase::Alerting:
            status = LangString_PHONE_ALERTING;
            break;
        case PhoneCallPhase::Answering:
            status = LangString_PHONE_ANSWERING;
            break;
        case PhoneCallPhase::Active:
            std::snprintf(text, sizeof(text), "%02d:%02d", elapsed_s / 60, elapsed_s % 60);
            status = text;
            break;
        case PhoneCallPhase::Ending:
            status = LangString_PHONE_ENDING;
            break;
        case PhoneCallPhase::Incoming:
        default:
            // 页头已是「来电」，状态行不再重复
            status = snap.incoming ? ZhEn("正在响铃", "Ringing") : LangString_PHONE_DIALING;
            break;
    }
    if (std::strcmp(lv_label_get_text(s_ui.status_lbl), status) != 0) {
        lv_label_set_text(s_ui.status_lbl, status);
    }
}

static void OnFooterClicked(lv_event_t* e) {
    const int index = ValetSlantIndex(e);
    if (s_footer_mode == CallFooterMode::Incoming) {
        if (index == 0) {
            OnRejectClicked(e);
        } else {
            OnAnswerClicked(e);
        }
    } else if (index == 0) {
        OnDialpadClicked(e);
    } else {
        OnHangupClicked(e);
    }
}

static void BuildFooter(CallFooterMode mode) {
    lv_obj_clean(s_ui.footer);
    s_ui.buttons[0] = s_ui.buttons[1] = nullptr;
    const char* labels[2];
    if (mode == CallFooterMode::Incoming) {
        labels[0] = LangString_PHONE_REJECT;
        labels[1] = LangString_PHONE_ANSWER;
    } else {
        labels[0] = s_ui.dialpad != nullptr ? LangString_PHONE_COLLAPSE_KEYPAD : LangString_PHONE_TAB_DIALPAD;
        labels[1] = LangString_PHONE_END_CALL;
    }
    s_footer_mode = mode;
    lv_obj_t* slant = ValetSlantCreate(s_ui.footer, s_ui.width - 2 * kPad, kActsH, labels, 2, 0b10u, false,
                                       OnFooterClicked);
    lv_obj_set_pos(slant, 0, 0);
    for (int i = 0; i < 2; ++i) {
        s_ui.buttons[i] = ValetSlantCell(slant, i);
        if (lv_obj_t* label = s_ui.buttons[i] ? lv_obj_get_child(s_ui.buttons[i], 0) : nullptr) {
            lv_obj_set_style_text_font(label, UiFont(UiFontRole::Emphasis), 0);
            ScreenLabelCentreInk(label);
        }
    }
    s_buttons_enabled = true;
    ApplyDialpadCallerLayout();
}

static void CloseDialpadPanel() {
    const bool was_open = s_ui.dialpad != nullptr;
    if (s_ui.dialpad != nullptr) {
        lv_obj_delete(s_ui.dialpad);
        s_ui.dialpad = nullptr;
    }
    s_ui.dtmf_lbl = nullptr;
    s_dtmf[0] = '\0';
    ApplyDialpadCallerLayout();
    if (was_open && s_footer_mode == CallFooterMode::InCall) {
        BuildFooter(CallFooterMode::InCall);
    }
}

static void CreateDialpadPanel() {
    if (s_ui.root == nullptr || s_ui.dialpad != nullptr) {
        return;
    }
    s_ui.dialpad = lv_obj_create(s_ui.root);
    s_dtmf[0] = '\0';
    ApplyDialpadCallerLayout();

    const lv_coord_t content_w = s_ui.width - 2 * kPad;
    const lv_font_t* name_font = lv_obj_get_style_text_font(s_ui.name_lbl, LV_PART_MAIN);
    const lv_font_t* status_font = UiFont(UiFontRole::Caption);
    const lv_coord_t header_h =
        name_font->line_height + kDialpadNameGap + status_font->line_height + kHeaderRuleGap;
    const lv_coord_t panel_top = kDialpadTop + header_h;
    const lv_coord_t panel_h = std::max<lv_coord_t>(0, s_ui.footer_top - panel_top);

    lv_obj_remove_style_all(s_ui.dialpad);
    lv_obj_set_size(s_ui.dialpad, s_ui.width, panel_h);
    lv_obj_set_pos(s_ui.dialpad, 0, panel_top);
    lv_obj_set_style_bg_color(s_ui.dialpad, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(s_ui.dialpad, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_ui.dialpad, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));

    const lv_font_t* digit_font = UiFont(UiFontRole::LargeEmphasis);
    const lv_coord_t dtmf_h = std::max(kDtmfAreaH, static_cast<lv_coord_t>(digit_font->line_height + UiSy(8)));
    s_ui.dtmf_lbl = lv_label_create(s_ui.dialpad);
    lv_label_set_text(s_ui.dtmf_lbl, "");
    lv_obj_set_style_text_font(s_ui.dtmf_lbl, &kValetDialFont, 0);
    lv_obj_set_style_text_align(s_ui.dtmf_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_ui.dtmf_lbl, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_width(s_ui.dtmf_lbl, content_w);
    lv_obj_set_pos(s_ui.dtmf_lbl, kPad, std::max<lv_coord_t>(0, (dtmf_h - digit_font->line_height) / 2));

    // 方格键，铺满宽度（同拨号页）：直角、描边，数字 44 px
    const lv_coord_t keys_h = std::max<lv_coord_t>(0, panel_h - dtmf_h);
    const lv_coord_t key_w = (content_w - 2 * kKeyGap) / 3;
    const lv_coord_t key_h = std::max<lv_coord_t>(1, (keys_h - 3 * kKeyGap) / 4);
    for (const auto& key : kPhoneDialKeys) {
        lv_obj_t* btn = PhoneCreateOutlinedButton(s_ui.dialpad, key_w, key_h, 0);
        lv_obj_add_event_cb(btn, OnDtmfKeyClicked, LV_EVENT_CLICKED, const_cast<PhoneDialKey*>(&key));
        lv_obj_t* digit = lv_label_create(btn);
        lv_label_set_text(digit, key.digit);
        lv_obj_set_style_text_font(digit, &kValetDialFont, 0);
        lv_obj_clear_flag(digit, LV_OBJ_FLAG_CLICKABLE);
        if (key.letters[0] != '\0') {
            lv_obj_align(digit, LV_ALIGN_CENTER, 0, -10);
            lv_obj_t* letters = lv_label_create(btn);
            lv_label_set_text(letters, key.letters);
            lv_obj_set_style_text_font(letters, UiFont(UiFontRole::Caption), 0);
            lv_obj_clear_flag(letters, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_align(letters, LV_ALIGN_CENTER, 0, 24);
        } else {
            lv_obj_center(digit);
        }
        lv_obj_set_pos(btn, kPad + key.col * (key_w + kKeyGap), dtmf_h + key.row * (key_h + kKeyGap));
    }

    BuildFooter(CallFooterMode::InCall);
}

static void Apply(const PhoneCallSnapshot& snap, int elapsed_s, bool caller_changed) {
    if (caller_changed) {
        UpdateCaller(snap);
    }
    UpdateStatus(snap, elapsed_s);
    const CallFooterMode mode =
        snap.phase == PhoneCallPhase::Incoming ? CallFooterMode::Incoming : CallFooterMode::InCall;
    if (mode != s_footer_mode) {
        if (mode == CallFooterMode::Incoming) {
            CloseDialpadPanel();
        }
        BuildFooter(mode);
    }
    if (snap.phase == PhoneCallPhase::Ending) {
        DisableButtons();
    }
}

static int ElapsedSeconds(const PhoneCallSnapshot& snap) {
    if (snap.phase != PhoneCallPhase::Active || snap.active_since_us == 0) {
        return 0;
    }
    return static_cast<int>((esp_timer_get_time() - snap.active_since_us) / 1000000);
}

void IncomingViewCreate(const PhoneViewArea& area) {
    s_ui = {};
    s_shown_name.clear();
    s_shown_number.clear();
    s_caller_shown = false;
    s_dtmf[0] = '\0';
    s_footer_mode = CallFooterMode::Incoming;
    s_ui.root = area.root;
    s_ui.width = area.width;
    s_ui.height = area.height;
    s_ui.text_w = area.width - 2 * kPad;
    PhoneContactsRequestLoad();

    s_ui.info = lv_obj_create(area.root);
    lv_obj_remove_style_all(s_ui.info);
    lv_obj_set_size(s_ui.info, area.width, LV_SIZE_CONTENT);
    lv_obj_set_pos(s_ui.info, 0, area.height * kInfoTopPct / 100);
    lv_obj_set_flex_flow(s_ui.info, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_ui.info, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(s_ui.info, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));

    s_ui.name_lbl = lv_label_create(s_ui.info);
    lv_label_set_long_mode(s_ui.name_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_ui.name_lbl, s_ui.text_w);
    lv_obj_set_style_text_align(s_ui.name_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_top(s_ui.name_lbl, kNameGap, 0);

    s_ui.number_lbl = lv_label_create(s_ui.info);
    lv_label_set_long_mode(s_ui.number_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_ui.number_lbl, s_ui.text_w);
    lv_obj_set_style_text_align(s_ui.number_lbl, LV_TEXT_ALIGN_CENTER, 0);

    s_ui.status_lbl = lv_label_create(s_ui.info);
    lv_obj_set_style_text_font(s_ui.status_lbl, UiFont(UiFontRole::Emphasis), 0);
    lv_obj_set_style_text_align(s_ui.status_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_top(s_ui.status_lbl, kStatusGap, 0);
    lv_label_set_text(s_ui.status_lbl, "");

    s_ui.hint_lbl = lv_label_create(s_ui.info);
    lv_obj_set_style_text_font(s_ui.hint_lbl, UiFont(UiFontRole::Caption), 0);
    lv_obj_set_style_text_align(s_ui.hint_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_top(s_ui.hint_lbl, kStatusGap * 3, 0);
    lv_label_set_text(s_ui.hint_lbl, RejectHint());

    // 底部斜切两格贴在内容区底边（页面在通话时没有页脚分栏）
    s_ui.footer_top = area.height - kActsH - kFooterGap;
    s_ui.footer = lv_obj_create(area.root);
    lv_obj_remove_style_all(s_ui.footer);
    lv_obj_set_size(s_ui.footer, area.width - 2 * kPad, kActsH);
    lv_obj_set_pos(s_ui.footer, kPad, s_ui.footer_top + kFooterGap);
    lv_obj_clear_flag(s_ui.footer, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));

    const PhoneCallSnapshot snap = PhoneCallGetSnapshot();
    BuildFooter(snap.phase == PhoneCallPhase::Incoming ? CallFooterMode::Incoming : CallFooterMode::InCall);
    s_seen_sequence = snap.sequence;
    s_seen_contacts = PhoneContactsVersion();
    s_seen_elapsed = ElapsedSeconds(snap);
    Apply(snap, s_seen_elapsed, true);
}

void IncomingViewPoll() {
    if (s_ui.info == nullptr) {
        return;
    }
    const PhoneCallSnapshot snap = PhoneCallGetSnapshot();
    const uint32_t contacts = PhoneContactsVersion();
    const int elapsed_s = ElapsedSeconds(snap);
    if (snap.sequence == s_seen_sequence && contacts == s_seen_contacts && elapsed_s == s_seen_elapsed) {
        return;
    }
    const bool caller_changed = snap.sequence != s_seen_sequence || contacts != s_seen_contacts;
    Apply(snap, elapsed_s, caller_changed);
    s_seen_sequence = snap.sequence;
    s_seen_contacts = contacts;
    s_seen_elapsed = elapsed_s;
}

void IncomingViewDestroy() {
    s_ui = {};
    s_shown_name.clear();
    s_shown_number.clear();
    s_caller_shown = false;
    s_buttons_enabled = false;
}
