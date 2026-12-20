#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <esp_log.h>
#include "assets/lang_cellular.h"
#include "assets/lang_config.h"
#include "assets/lang_screen.h"
#include "business/network/network_settings.h"
#include "business/sms/sms_codec.h"
#include "business/sms/sms_modem.h"
#include "business/sms/sms_store.h"
#include "business/telephony/phone_call.h"
#include "ui/application_ui.h"
#include "business/telephony/phone_contacts.h"
#include "ui/common/widgets/screen_layout.h"
#include "ui/apps/telephony/phone_screen.h"
#include "ui/apps/telephony/phone_views.h"
#include "ui/common/drawing/font/font_awesome.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/drawing/ui_scale.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/runtime/input/screen_gesture.h"
#include "ui/common/runtime/input/vk_key_handler.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/common/runtime/page_lifecycle.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/common/widgets/screen_keyboard.h"
#include "ui/common/drawing/font/valet_fonts.h"
#include "ui/common/widgets/ime/zh_CN/screen_pinyin_input.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_scrollbar.h"
#include "ui/home/valet_page.h"

// Valet 设计（模拟器 sim/ 新设计 → 电话）：统一页头「电话 · 外置卡」；斜切分栏放在下面、
// 紧贴页脚上面，大拇指好点，顺序和官方一样「通话记录 / 通讯录 / 拨号键盘」；
// 最下面是统一页脚「‹ 返回名」。直角，没有圆角。
// 通话中藏起分栏，拨号页换成通话中的样子（见 dialpad_view.cc）。
static constexpr const char* kScreenId = "phone";
static constexpr lv_coord_t kPad = kValetPageSide;
static constexpr lv_coord_t kTabsH = kPhoneTabsH;   // 斜切分栏高（同模拟器 .v-slant 32 px）
static constexpr lv_coord_t kRadius = 0;
static constexpr uint32_t kPollMs = 200;

// 前三项是分栏（枚举值不是分栏顺序，见 kTabOrder）；AddContact / EditContact 为通讯录的子页，隐藏分栏；
// Incoming 为来电整屏通话页（2.0.90）
enum class PhoneTab : uint8_t {
    CallLog,      // 通话记录
    Contacts,     // 通讯录
    Dialpad,      // 拨号键盘
    AddContact,   // 新增联系人
    EditContact,  // 修改联系人
    Incoming,     // 整屏通话页（来电振铃、去电与通话中）
    Messages,     // 短信会话列表
    Message,      // 短信会话
    Compose,      // 新建短信
};

// 分栏从左到右：通话记录、通讯录、拨号键盘（同官方）
static constexpr PhoneTab kTabOrder[3] = {PhoneTab::CallLog, PhoneTab::Contacts, PhoneTab::Dialpad};

struct PhoneShellUi {
    lv_obj_t* screen = nullptr;     // 页面根控件
    ValetPageHead head;             // 页头：「电话」或子页标题
    lv_obj_t* tabs = nullptr;       // 斜切分栏
    lv_obj_t* tab_icons[3] = {};    // 分栏里的小图标（选中时画白色）
    lv_obj_t* foot = nullptr;       // 页脚页码标签（用来找返回名字）
    lv_obj_t* sms_new = nullptr;    // 短信列表页头右上角「+ 新信息」（黑色斜切块）
    lv_obj_t* content = nullptr;    // 当前分栏内容
    lv_coord_t content_top = 0;     // 状态栏下沿
    lv_coord_t content_w = 0;       // 内容区宽度
    lv_coord_t content_h = 0;       // 状态栏以下的整屏高度
    bool call_mode = false;         // 通话中：分栏藏起，内容从页头下面开始
};

static PhoneShellUi s_ui;
static UiPageLifecycle s_page;
static PhoneTab s_tab = PhoneTab::Dialpad;
static std::string s_pending_dial;
static bool s_sms_mode = false;
static uint32_t s_generation = 0;
static std::string s_sms_number;
static std::string s_sms_launch;
static uint32_t s_seen_sms_sequence = 0;
static uint32_t s_seen_contacts = 0;
static uint32_t s_sms_sync_ticks = 0;
static PhoneContact s_editing_contact;
static std::string s_form_number;                 // 新增联系人时预填的号码（从通话记录来）
static PhoneTab s_form_return = PhoneTab::Contacts;  // 联系人表单保存或返回后回到哪个分栏
static uint32_t s_seen_call_sequence = 0;
static uint32_t s_seen_title_sequence = 0;  // 通话页页头按通话阶段换「来电 / 通话」  // 所有电话分栏共用错误通知，避免重复提示
static PhoneTab s_tab_before_call = PhoneTab::Dialpad;  // 进入通话页前所在分栏，通话结束后恢复
static bool s_opened_for_call = false;                  // 电话页因来电打开，通话结束后返回上一页面
static bool s_returning = false;                        // 已请求返回上一页面，等待导航执行

static bool IsSmsPage(PhoneTab tab) {
    return tab == PhoneTab::Messages || tab == PhoneTab::Message || tab == PhoneTab::Compose;
}

static bool ScrollPhoneList(void* context, int delta) {
    auto* list = static_cast<lv_obj_t*>(context);
    ScreenScrollbarShow(list);
    return ScreenScrollViewportPage(list, delta, list);
}

static bool IsContactForm(PhoneTab tab) {
    return tab == PhoneTab::AddContact || tab == PhoneTab::EditContact;
}

static const char* ZhEn(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}

// 来电（振铃、接听后通话中）用 2.0.90 的整屏通话页；拨出仍是 Valet 拨号页里的通话视图
static bool IsFullscreenCall(const PhoneCallSnapshot& snap) {
    return snap.incoming && snap.phase != PhoneCallPhase::Idle;
}

static const char* TabTitle(PhoneTab tab) {
    switch (tab) {
        case PhoneTab::CallLog:
            return ZhEn("通话记录", "Recents");
        case PhoneTab::Contacts:
            return LangString_PHONE_TAB_CONTACTS;
        case PhoneTab::AddContact:
            return LangString_PHONE_ADD_TITLE;
        case PhoneTab::EditContact:
            return LangString_PHONE_EDIT_TITLE;
        case PhoneTab::Messages:
            return LangString_HOME_APP_SMS;
        case PhoneTab::Message:
            return LangString_HOME_APP_SMS;
        case PhoneTab::Compose:
            return ZhEn("新信息", "New message");
        case PhoneTab::Dialpad:
        default:
            return LangString_PHONE_TAB_DIALPAD;
    }
}

// 会话页：标题是联系人名字，号码放在旁边的灰色小字（同模拟器）；没有名字时标题就是号码
static void RefreshPageTitle() {
    if (s_tab != PhoneTab::Message) {
        ValetPageHeadSet(s_ui.head, TabTitle(s_tab), "");
        return;
    }
    const std::string name = SmsResolveDisplayName(s_sms_number);
    const std::string number = PhoneFormatNumber(s_sms_number);
    ValetPageHeadSet(s_ui.head, name.empty() ? number.c_str() : name.c_str(), name.empty() ? "" : number.c_str());
}

// 页头右上角「+ 新信息」：黑色斜切块（左边斜，高的 3/8），白字
static void DrawHeadChip(lv_event_t* e) {
    lv_area_t a;
    lv_obj_get_coords(static_cast<lv_obj_t*>(lv_event_get_current_target(e)), &a);
    const int span = (a.y2 - a.y1 + 1) * 3 / 8;
    auto P = [](int x, int y) { return lv_point_precise_t{static_cast<lv_value_precise_t>(x), static_cast<lv_value_precise_t>(y)}; };
    lv_draw_triangle_dsc_t tri;
    lv_draw_triangle_dsc_init(&tri);
    tri.color = UiColorForeground();
    tri.opa = LV_OPA_COVER;
    const lv_point_precise_t q[4] = {P(a.x1 + span, a.y1), P(a.x2 + 1, a.y1), P(a.x2 + 1, a.y2 + 1), P(a.x1, a.y2 + 1)};
    tri.p[0] = q[0]; tri.p[1] = q[1]; tri.p[2] = q[2];
    lv_draw_triangle(lv_event_get_layer(e), &tri);
    tri.p[1] = q[2]; tri.p[2] = q[3];
    lv_draw_triangle(lv_event_get_layer(e), &tri);
}

static void CreateSmsHeadChip() {
    constexpr lv_coord_t kChipH = 60;
    lv_obj_t* chip = lv_obj_create(s_ui.head.right);
    lv_obj_remove_style_all(chip);
    lv_obj_set_size(chip, LV_SIZE_CONTENT, kChipH);
    lv_obj_set_style_pad_left(chip, kChipH * 3 / 8 + 14, 0);
    lv_obj_set_style_pad_right(chip, 18, 0);
    lv_obj_set_ext_click_area(chip, 12);
    lv_obj_clear_flag(chip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(chip, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(chip);
    lv_obj_add_event_cb(chip, DrawHeadChip, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(chip, [](lv_event_t*) { SmsShellShowCompose(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* label = lv_label_create(chip);
    lv_label_set_text(label, LangString_SMS_NEW_MESSAGE);
    lv_obj_set_style_text_font(label, UiFont(UiFontRole::CaptionEmphasis), 0);
    lv_obj_set_style_text_color(label, UiColorBackground(), 0);
    lv_obj_center(label);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    s_ui.sms_new = chip;
}

// clean 离页时为 false：屏幕可能正在删除，只重置页面状态不操作控件
static void DestroyActiveView(bool clean) {
    if (clean && IsContactForm(s_tab)) {
        AddContactViewCloseOverlay();
    }
    if (clean && (s_tab == PhoneTab::Contacts || s_tab == PhoneTab::Messages)) {
        CellularListViewCloseOverlay();
    }
    if (clean && s_tab == PhoneTab::CallLog) {
        CallLogViewCloseOverlay();
    }
    if (clean && (s_tab == PhoneTab::Message || s_tab == PhoneTab::Compose)) {
        SmsThreadViewCloseOverlay();
    }
    switch (s_tab) {
        case PhoneTab::CallLog:
            CallLogViewDestroy();
            break;
        case PhoneTab::Contacts:
        case PhoneTab::Messages:
            CellularListViewDestroy();
            break;
        case PhoneTab::Dialpad:
            DialpadViewDestroy();
            break;
        case PhoneTab::AddContact:
        case PhoneTab::EditContact:
            AddContactViewDestroy();
            break;
        case PhoneTab::Incoming:
            IncomingViewDestroy();
            break;
        case PhoneTab::Message:
        case PhoneTab::Compose:
            SmsThreadViewDestroy();
            break;
    }
    if (clean && s_ui.content != nullptr) {
        lv_obj_clean(s_ui.content);
    }
}

static void RefreshTabBar();

// 整屏通话页的页头：振铃时「来电」，接起后「通话」（同模拟器）
static void RefreshCallTitle(const PhoneCallSnapshot& snap) {
    const bool ringing = snap.phase == PhoneCallPhase::Incoming;
    ValetPageHeadSet(s_ui.head, ringing ? LangString_PHONE_INCOMING_TITLE : ZhEn("通话", "Call"), "");
}

// 页头、分栏、页脚和内容区的位置随当前子页和通话状态走
static void PlaceContent() {
    const bool form = IsContactForm(s_tab);
    const bool sms = IsSmsPage(s_tab);
    const bool tabs = !form && !sms && s_tab != PhoneTab::Incoming && !(s_ui.call_mode && s_tab == PhoneTab::Dialpad);
    if (form) {
        ValetPageHeadSet(s_ui.head, TabTitle(s_tab), "");
    } else if (sms) {
        RefreshPageTitle();
    } else if (s_tab == PhoneTab::Incoming) {
        RefreshCallTitle(PhoneCallGetSnapshot());
    } else {
        const bool internal = NetworkSettingsSimSlot() == 1;  // 1 = 内置卡（同 phone_call.cc kSimSlotInternal）
        ValetPageHeadSet(s_ui.head, ZhEn("电话", "Phone"),
                         internal ? LangString_SETTINGS_NET_SIM_INT : LangString_SETTINGS_NET_SIM_EXT);
    }
    const char* back = form ? TabTitle(s_form_return)
                      : (sms && s_tab != PhoneTab::Messages) ? LangString_HOME_APP_SMS
                      : ValetBackName();
    ValetPageFootSetBack(ValetPageFootBackLabel(s_ui.foot), back);
    if (s_ui.sms_new != nullptr) {
        lv_obj_set_flag(s_ui.sms_new, LV_OBJ_FLAG_HIDDEN, s_tab != PhoneTab::Messages);
    }
    if (s_ui.tabs != nullptr) {
        if (tabs) {
            lv_obj_remove_flag(s_ui.tabs, LV_OBJ_FLAG_HIDDEN);
            RefreshTabBar();
        } else {
            lv_obj_add_flag(s_ui.tabs, LV_OBJ_FLAG_HIDDEN);
        }
    }
    // 整屏通话页没有页脚（返回靠挂断 / 拒接），底部操作条贴着屏幕下沿留 26 px
    const bool call_page = s_tab == PhoneTab::Incoming;
    if (lv_obj_t* foot_box = s_ui.foot ? lv_obj_get_parent(s_ui.foot) : nullptr) {
        lv_obj_set_flag(foot_box, LV_OBJ_FLAG_HIDDEN, call_page);
    }
    const lv_coord_t top = kValetPageHeadH;
    lv_obj_set_pos(s_ui.content, 0, s_ui.content_top + top);
    lv_obj_set_height(s_ui.content, s_ui.content_h - top - (call_page ? 0 : kValetPageFootH) -
                                    (tabs ? kPhoneTabsSpace : 0));
    lv_obj_update_layout(s_ui.content);
}

void PhoneShellSetCallMode(bool calling) {
    if (s_ui.screen == nullptr || s_ui.call_mode == calling) {
        return;
    }
    s_ui.call_mode = calling;
    if (s_tab == PhoneTab::Dialpad) {
        PlaceContent();
    }
}

static void ShowTab(PhoneTab tab) try {
    if (s_ui.screen == nullptr) {
        return;
    }
    DestroyActiveView(true);
    s_tab = tab;
    PlaceContent();
    const lv_coord_t height = lv_obj_get_height(s_ui.content);
    const PhoneViewArea area{s_ui.content, s_ui.content_w, height};
    switch (tab) {
        case PhoneTab::CallLog:
            CallLogViewCreate(area);
            break;
        case PhoneTab::Contacts:
            CellularListViewCreate(area);
            break;
        case PhoneTab::Dialpad:
            DialpadViewCreate(area);
            break;
        case PhoneTab::AddContact:
        case PhoneTab::EditContact:
            AddContactViewCreate(area, tab == PhoneTab::EditContact ? &s_editing_contact : nullptr, s_form_number);
            break;
        case PhoneTab::Incoming:
            IncomingViewCreate(area);
            break;
        case PhoneTab::Messages:
            CellularListViewCreate(area, CellularListMode::Messages);
            break;
        case PhoneTab::Message:
        case PhoneTab::Compose:
            SmsThreadViewCreate(area, tab == PhoneTab::Message ? s_sms_number : std::string{});
            break;
    }
} catch (const std::bad_alloc&) {
    ESP_LOGE("PhoneUi", "operation=update_ui result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

// 控件事件退出后切页，页面代次隔离旧页面尚未交付的导航。
struct PhoneNavigation {
    uint32_t generation; // 发起导航的页面代次
    PhoneTab tab; // 目标页面
    std::string number; // 短信会话或拨号号码
    bool dial; // 先拨号再进入通话页
};

static void RequestTab(PhoneTab tab, const std::string& number = {}, bool dial = false) try {
    auto request = std::make_unique<PhoneNavigation>(PhoneNavigation{s_generation, tab, number, dial});
    if (ScreenLvAsync([](void* data) {
            std::unique_ptr<PhoneNavigation> next(static_cast<PhoneNavigation*>(data));
            if (!s_ui.screen || next->generation != s_generation) {
                return;
            }
            if (next->dial) {
                if (!PhoneCallDial(next->number.c_str())) {
                    return;
                }
                s_tab_before_call = s_tab;
            } else if (next->tab == PhoneTab::Message) {
                s_sms_number = std::move(next->number);
            }
            ShowTab(next->tab);
        }, request.get())) {
        request.release();
    } else {
        ESP_LOGW("CellularUi", "operation=navigate stage=dispatch result=unavailable");
    }
} catch (const std::bad_alloc&) {
    ESP_LOGE("CellularUi", "operation=navigate result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

// 分栏图标：九宫格、钟、人像，画在 28 px 的格子里；选中的那一栏是黑底，图标画白色
static void DrawTabIcon(lv_event_t* e) {
    auto* obj = static_cast<lv_obj_t*>(lv_event_get_target(e));
    const auto tab = static_cast<PhoneTab>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    const lv_color_t color = tab == s_tab ? UiColorBackground() : UiColorForeground();
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    auto* layer = lv_event_get_layer(e);
    const lv_coord_t size = lv_area_get_width(&a);
    if (tab == PhoneTab::Dialpad) {
        lv_draw_rect_dsc_t dot;
        lv_draw_rect_dsc_init(&dot);
        dot.bg_color = color;
        dot.radius = LV_RADIUS_CIRCLE;
        const lv_coord_t d = size * 5 / 24, step = size / 3;
        for (int i = 0; i < 9; ++i) {
            const lv_coord_t x = a.x1 + (i % 3) * step + (step - d) / 2, y = a.y1 + (i / 3) * step + (step - d) / 2;
            const lv_area_t area{x, y, x + d - 1, y + d - 1};
            lv_draw_rect(layer, &dot, &area);
        }
        return;
    }
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = color;
    if (tab == PhoneTab::CallLog) {
        const lv_coord_t cx = a.x1 + size / 2, cy = a.y1 + size / 2;
        arc.center = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy)};
        arc.radius = size / 2;
        arc.width = 3;
        arc.start_angle = 0;
        arc.end_angle = 360;
        lv_draw_arc(layer, &arc);
        lv_draw_line_dsc_t line;
        lv_draw_line_dsc_init(&line);
        line.color = color;
        line.width = 3;
        line.round_start = line.round_end = 1;
        line.p1 = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(a.y1 + size * 6 / 24)};
        line.p2 = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(cy)};
        lv_draw_line(layer, &line);
        line.p1 = line.p2;
        line.p2 = {static_cast<lv_value_precise_t>(cx + size * 4 / 24), static_cast<lv_value_precise_t>(cy + size * 3 / 24)};
        lv_draw_line(layer, &line);
        return;
    }
    // 人像：实心头，下面半圆肩膀
    const lv_coord_t cx = a.x1 + size / 2;
    arc.center = {static_cast<lv_value_precise_t>(cx), static_cast<lv_value_precise_t>(a.y1 + size * 6 / 24)};
    arc.radius = size * 5 / 24;
    arc.width = arc.radius;
    arc.start_angle = 0;
    arc.end_angle = 360;
    lv_draw_arc(layer, &arc);
    lv_draw_rect_dsc_t body;
    lv_draw_rect_dsc_init(&body);
    body.bg_color = color;
    body.radius = size * 7 / 24;
    const lv_area_t shoulders{a.x1 + size * 2 / 24, a.y1 + size * 13 / 24, a.x2 - size * 2 / 24, a.y2};
    lv_draw_rect(layer, &body, &shoulders);
}

static void RefreshTabBar() {
    if (s_ui.tabs == nullptr) {
        return;
    }
    uint32_t fill = 0;
    for (int i = 0; i < 3; ++i) {
        if (kTabOrder[i] == s_tab) {
            fill = 1u << i;
        }
        if (s_ui.tab_icons[i] != nullptr) {
            lv_obj_invalidate(s_ui.tab_icons[i]);
        }
    }
    ValetSlantSetFill(s_ui.tabs, fill);
}

static void OnTabClicked(lv_event_t* e) {
    const auto tab = static_cast<PhoneTab>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    if (tab != s_tab) {
        ShowTab(tab);
    }
}

static void CreateTabBar(lv_obj_t* scr) {
    const char* labels[3];
    intptr_t users[3];
    for (int i = 0; i < 3; ++i) {
        labels[i] = TabTitle(kTabOrder[i]);
        users[i] = static_cast<intptr_t>(kTabOrder[i]);
    }
    const lv_coord_t width = LV_HOR_RES - 2 * kPad;
    s_ui.tabs = ValetSlantCreate(scr, width, kTabsH, labels, 3, 1u, false, OnTabClicked, nullptr, users);
    lv_obj_set_pos(s_ui.tabs, kPad, s_ui.content_top + s_ui.content_h - kValetPageFootH - kTabsH);
    // 每一栏：图标 + 名字，一起居中
    constexpr lv_coord_t kIcon = 26, kGap = 9;
    for (int i = 0; i < 3; ++i) {
        lv_obj_t* cell = ValetSlantCell(s_ui.tabs, i);
        lv_obj_t* label = cell ? lv_obj_get_child(cell, 0) : nullptr;
        if (label == nullptr) {
            continue;
        }
        lv_obj_update_layout(label);
        const lv_coord_t total = kIcon + kGap + lv_obj_get_width(label);
        const lv_coord_t x = (lv_obj_get_width(cell) - total) / 2;
        lv_obj_t* icon = lv_obj_create(cell);
        lv_obj_remove_style_all(icon);
        lv_obj_set_size(icon, kIcon, kIcon);
        lv_obj_align(icon, LV_ALIGN_LEFT_MID, x, 0);
        lv_obj_clear_flag(icon, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
        lv_obj_add_event_cb(icon, DrawTabIcon, LV_EVENT_DRAW_MAIN, reinterpret_cast<void*>(static_cast<uintptr_t>(users[i])));
        s_ui.tab_icons[i] = icon;
        lv_obj_align(label, LV_ALIGN_LEFT_MID, x + kIcon + kGap, 0);
    }
}

static const char* SendResultText(SmsSendResult result) {
    switch (result) {
        case SmsSendResult::Ok:
            return LangString_SMS_SEND_OK;
        case SmsSendResult::NeedCellular:
            return LangString_SMS_NEED_4G;
        case SmsSendResult::CellularOff:
            return LangString_SMS_CELLULAR_OFF;
        case SmsSendResult::SimNotReady:
            return LangString_PHONE_SIM_NOT_READY;
        case SmsSendResult::ModemBusy:
            return LangString_PHONE_MODEM_BUSY;
        case SmsSendResult::InvalidNumber:
            return LangString_PHONE_NUMBER_INVALID;
        case SmsSendResult::EmptyText:
            return LangString_SMS_CONTENT_EMPTY;
        case SmsSendResult::StoreFailed:
            return LangString_SMS_SENT_STORE_FAILED;
        case SmsSendResult::Failed:
        case SmsSendResult::StartFailed:
        default:
            return LangString_SMS_SEND_FAILED;
    }
}

// 页面生命周期与按键
static void PollViews() try {
    if (s_ui.screen == nullptr || s_returning) {
        return;
    }
    if (s_sms_mode) {
        const auto sms = SmsModemGetSnapshot();
        if (sms.sequence != s_seen_sms_sequence) {
            s_seen_sms_sequence = sms.sequence;
            ScreenShowToast(sms.last_send == SmsSendResult::Ok && sms.truncated
                ? LangString_SMS_TOO_LONG : SendResultText(sms.last_send));
            SmsThreadViewSendFinished(sms.sequence, sms.last_send == SmsSendResult::Ok || sms.last_send == SmsSendResult::StoreFailed);
        }
        const uint32_t contacts = PhoneContactsVersion();
        if (contacts != s_seen_contacts) {
            s_seen_contacts = contacts;
            if (s_tab == PhoneTab::Message) {
                RefreshPageTitle();
            }
        }
        if (sms.phase == SmsModemPhase::Idle && ++s_sms_sync_ticks >= 75) {
            s_sms_sync_ticks = 0;
            SmsModemRequestSync();
        }
        if (s_tab == PhoneTab::Messages) {
            CellularListViewPoll();
        } else {
            SmsThreadViewPoll();
        }
        return;
    }
    const PhoneCallSnapshot snap = PhoneCallGetSnapshot();
    if (snap.sequence != s_seen_call_sequence) {
        s_seen_call_sequence = snap.sequence;
        if (snap.phase == PhoneCallPhase::Idle && snap.last_end == PhoneCallEnd::AudioRouteFailed && !snap.incoming) {
            const char* reason = LangString_PHONE_AUDIO_IO;
            switch (snap.audio_route_error) {
                case ESP_ERR_INVALID_STATE:
                    reason = LangString_PHONE_AUDIO_NOT_READY;
                    break;
                case ESP_ERR_NOT_SUPPORTED:
                    reason = LangString_PHONE_AUDIO_UNSUPPORTED;
                    break;
                case ESP_ERR_TIMEOUT:
                    reason = LangString_PHONE_AUDIO_TIMEOUT;
                    break;
                case ESP_ERR_NO_MEM:
                    reason = LangString_COMMON_MEMORY_RETRY;
                    break;
                default:
                    break;
            }
            char message[256];
            std::snprintf(message, sizeof(message), LangString_PHONE_AUDIO_ERROR_FMT, reason,
                          int(snap.audio_route_error));
            ScreenShowToast(message);
        }
    }
    // 通话期间整屏显示通话页；结束后回到通话前的页面或分栏
    const bool in_call = IsFullscreenCall(snap);
    if (in_call && s_tab != PhoneTab::Incoming) {
        s_tab_before_call = s_tab;
        ShowTab(PhoneTab::Incoming);
        return;
    }
    if (!in_call && s_tab == PhoneTab::Incoming) {
        if (s_opened_for_call) {
            // 返回在下一轮导航中执行，期间不再重建分栏
            s_returning = true;
            ScreenNavigateBack();
        } else {
            ShowTab(s_tab_before_call);
        }
        return;
    }
    switch (s_tab) {
        case PhoneTab::CallLog:
            CallLogViewPoll();
            break;
        case PhoneTab::Contacts:
            CellularListViewPoll();
            break;
        case PhoneTab::Dialpad:
            DialpadViewPoll();
            break;
        case PhoneTab::Incoming:
            if (snap.sequence != s_seen_title_sequence) {
                s_seen_title_sequence = snap.sequence;
                RefreshCallTitle(snap);
            }
            IncomingViewPoll();
            break;
        case PhoneTab::AddContact:
        case PhoneTab::EditContact:
        case PhoneTab::Messages:
        case PhoneTab::Message:
        case PhoneTab::Compose:
            break;
    }
} catch (const std::bad_alloc&) {
    ESP_LOGE("PhoneUi", "operation=update_ui result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

static void OnBackClicked(lv_event_t*) {
    if (s_sms_mode) {
        if (s_tab == PhoneTab::Messages) {
            if (!CellularListViewHandleBack()) {
                ScreenNavigateBack();
            }
        } else {
            RequestTab(PhoneTab::Messages);
        }
        return;
    }
    if (IsContactForm(s_tab)) {
        PhoneShellLeaveContactForm();
    } else {
        ScreenNavigateBack();
    }
}

static void OnLeave() {
    ++s_generation;
    if (!s_sms_mode) {
        PhoneCallHangup();
    }
    DestroyActiveView(false);
    s_ui = {};
}

static void OnFootBack(lv_event_t* e) {
    OnBackClicked(e);
}

static bool OnVkKey(const char* key) {
    if (std::strcmp(key, "vk_home") == 0 &&
        (IsContactForm(s_tab) || (s_sms_mode && s_tab != PhoneTab::Messages))) {
        OnBackClicked(nullptr);
        return true;
    }
    const bool prev = std::strcmp(key, "vk_prev") == 0;
    const bool next = std::strcmp(key, "vk_next") == 0;
    if (!prev && !next) {
        return false;
    }
    const int delta = prev ? -1 : 1;
    switch (s_tab) {
        case PhoneTab::Messages:
            return CellularListViewPage(delta);
        case PhoneTab::Message:
            return SmsThreadViewPage(delta);
        case PhoneTab::Compose:
            if (prev) {
                RequestTab(PhoneTab::Messages);
                return true;
            }
            return false;
        case PhoneTab::CallLog:
            return CallLogViewPage(delta);
        case PhoneTab::Contacts:
            return CellularListViewPage(delta);
        case PhoneTab::AddContact:
        case PhoneTab::EditContact:
            if (prev) {
                PhoneShellLeaveContactForm();
            }
            return true;
        case PhoneTab::Incoming:
            return !prev; // 返回由默认导航处理，纯翻页仍由 OnPageKey 接管
        case PhoneTab::Dialpad:
        default:
            return false;  // 拨号键盘页保持默认：PREV 返回上一页
    }
}

static bool OnPageKey(const char* key, bool long_press) {
    const int delta = std::strcmp(key, "vk_next") == 0 ? 1 : -1;
    switch (s_tab) {
        case PhoneTab::CallLog:
            if (!long_press) {
                CallLogViewPage(delta);
            }
            return true;
        case PhoneTab::Contacts:
        case PhoneTab::Messages:
            if (!long_press) {
                CellularListViewPage(delta);
            }
            return true;
        case PhoneTab::Message:
            if (!long_press) {
                SmsThreadViewPage(delta);
            }
            return true;
        case PhoneTab::Incoming:
            return true;
        default:
            return false;
    }
}

static lv_obj_t* CreatePhoneButton(lv_obj_t* parent, lv_coord_t width, lv_coord_t height, lv_coord_t radius,
                                  bool filled) {
    lv_obj_t* btn = lv_obj_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, width, height);
    lv_obj_set_style_bg_color(btn, filled ? UiColorForeground() : UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    if (!filled) {
        lv_obj_set_style_border_color(btn, UiColorForeground(), 0);
        lv_obj_set_style_border_width(btn, 2, 0);
    }
    lv_obj_set_style_radius(btn, radius, 0);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(btn);
    return btn;
}

lv_obj_t* PhoneCreateOutlinedButton(lv_obj_t* parent, lv_coord_t width, lv_coord_t height, lv_coord_t radius) {
    return CreatePhoneButton(parent, width, height, radius, false);
}

lv_obj_t* PhoneCreateFilledButton(lv_obj_t* parent, lv_coord_t width, lv_coord_t height, lv_coord_t radius) {
    return CreatePhoneButton(parent, width, height, radius, true);
}

void PhoneCreateGridGlyph(lv_obj_t* parent, lv_color_t color) {
    // 九宫格图标：图标字体中没有，用 3×3 圆点绘制
    const lv_coord_t dot = UiSx(5);
    const lv_coord_t gap = UiSx(3);
    lv_obj_t* grid = lv_obj_create(parent);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, dot * 3 + gap * 2, dot * 3 + gap * 2);
    lv_obj_clear_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(grid, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 0; i < 9; ++i) {
        lv_obj_t* d = lv_obj_create(grid);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, dot, dot);
        lv_obj_set_pos(d, (i % 3) * (dot + gap), (i / 3) * (dot + gap));
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, color, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
    }
}

PhoneDialGridLayout PhoneComputeDialGrid(lv_coord_t area_w, lv_coord_t area_h, int rows) {
    PhoneDialGridLayout layout{};
    if (area_w <= 0 || area_h <= 0 || rows <= 0) {
        return layout;
    }
    // 横纵同一 pitch，避免键横向贴满、纵向却空出一大截
    const lv_coord_t pitch = std::min(area_w / 3, area_h / rows);
    if (pitch <= 0) {
        return layout;
    }
    lv_coord_t gap = pitch / 5;
    if (gap < UiSx(10)) {
        gap = std::min<lv_coord_t>(UiSx(10), pitch / 4);
    }
    lv_coord_t key = pitch - gap;
    if (key < 1) {
        key = pitch;
        gap = 0;
    }
    layout.key_size = key;
    layout.gap = gap;
    layout.grid_w = 3 * key + 2 * gap;
    layout.grid_h = rows * key + (rows - 1) * gap;
    layout.origin_x = std::max<lv_coord_t>(0, (area_w - layout.grid_w) / 2);
    layout.origin_y = std::max<lv_coord_t>(0, (area_h - layout.grid_h) / 2);
    return layout;
}

static void PhoneMeasureGlyphSpan(const lv_font_t* font, const char* text, lv_coord_t* top, lv_coord_t* bottom) {
    lv_coord_t ink_top = LV_COORD_MAX;
    lv_coord_t ink_bottom = LV_COORD_MIN;
    for (const char* p = text; p != nullptr && *p != '\0'; ++p) {
        lv_font_glyph_dsc_t g{};
        if (!lv_font_get_glyph_dsc(font, &g, static_cast<uint8_t>(*p), 0) || g.box_h == 0) {
            continue;
        }
        const lv_coord_t glyph_top = font->line_height - font->base_line - g.box_h - g.ofs_y;
        ink_top = std::min(ink_top, glyph_top);
        ink_bottom = std::max<lv_coord_t>(ink_bottom, glyph_top + g.box_h);
    }
    if (ink_top > ink_bottom) {
        *top = 0;
        *bottom = static_cast<lv_coord_t>(font->line_height);
        return;
    }
    *top = ink_top;
    *bottom = ink_bottom;
}

lv_obj_t* PhoneCreateDialKey(lv_obj_t* parent, const char* digit, const char* letters, lv_coord_t size,
                             lv_event_cb_t callback, void* user_data) {
    lv_obj_t* btn = PhoneCreateOutlinedButton(parent, size, size, LV_RADIUS_CIRCLE);
    lv_obj_add_flag(btn, kTouchUiOwnsHorizontalDrag);
    if (callback != nullptr) {
        lv_obj_add_event_cb(btn, callback, LV_EVENT_CLICKED, user_data);
    }
    const lv_font_t* digit_font = UiFont(UiFontRole::LargeEmphasis);
    lv_obj_t* digit_lbl = lv_label_create(btn);
    lv_label_set_text(digit_lbl, digit != nullptr ? digit : "");
    lv_obj_set_style_text_font(digit_lbl, digit_font, 0);
    lv_obj_clear_flag(digit_lbl, LV_OBJ_FLAG_CLICKABLE);

    lv_coord_t digit_top = 0;
    lv_coord_t digit_bottom = 0;
    PhoneMeasureGlyphSpan(digit_font, digit != nullptr ? digit : "", &digit_top, &digit_bottom);
    const lv_coord_t digit_ink = digit_bottom - digit_top;
    const bool has_letters = letters != nullptr && letters[0] != '\0';
    if (!has_letters) {
        lv_obj_align(digit_lbl, LV_ALIGN_TOP_MID, 0, (size - digit_ink) / 2 - digit_top);
        return btn;
    }

    static constexpr lv_coord_t kTextGap = UiSy(4);
    const lv_font_t* letters_font = UiFont(UiFontRole::Caption);
    lv_coord_t letters_top = 0;
    lv_coord_t letters_bottom = 0;
    PhoneMeasureGlyphSpan(letters_font, letters, &letters_top, &letters_bottom);
    const lv_coord_t letters_ink = letters_bottom - letters_top;
    const lv_coord_t group_top = (size - digit_ink - kTextGap - letters_ink) / 2;
    lv_obj_align(digit_lbl, LV_ALIGN_TOP_MID, 0, group_top - digit_top);
    lv_obj_t* letters_lbl = lv_label_create(btn);
    lv_label_set_text(letters_lbl, letters);
    lv_obj_set_style_text_font(letters_lbl, letters_font, 0);
    lv_obj_clear_flag(letters_lbl, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(letters_lbl, LV_ALIGN_TOP_MID, 0, group_top + digit_ink + kTextGap - letters_top);
    return btn;
}

// 忽略非数字字符，只比较末 11 位；不构造临时字符串。
bool PhoneNumbersMatch(std::string_view left, std::string_view right) {
    size_t l = left.size();
    size_t r = right.size();
    for (unsigned digits = 0; digits < 11; ++digits) {
        while (l && (left[l - 1] < '0' || left[l - 1] > '9')) {
            --l;
        }
        while (r && (right[r - 1] < '0' || right[r - 1] > '9')) {
            --r;
        }
        if (!l || !r) {
            return l == r;
        }
        if (left[--l] != right[--r]) {
            return false;
        }
    }
    return true;
}

const PhoneContact* PhoneFindContact(const PhoneContactList& contacts, std::string_view number) {
    if (!contacts || number.empty()) {
        return nullptr;
    }
    for (const auto& contact : *contacts) {
        if (!contact.name.empty() && PhoneNumbersMatch(contact.number, number)) {
            return &contact;
        }
    }
    return nullptr;
}

lv_obj_t* PhoneCreateIconButton(lv_obj_t* parent, const char* glyph, lv_coord_t size) {
    lv_obj_t* btn = PhoneCreateOutlinedButton(parent, size, size, kRadius);
    lv_obj_t* icon = lv_label_create(btn);
    lv_label_set_text(icon, glyph);
    lv_obj_set_style_text_font(icon, &font_awesome_30_1, 0);
    lv_obj_set_style_text_color(icon, UiColorForeground(), 0);
    lv_obj_center(icon);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    return btn;
}

lv_obj_t* PhoneCreateAvatar(lv_obj_t* parent, std::string_view name, lv_coord_t size) {
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, size, size);
    lv_obj_set_style_border_color(box, UiColorForeground(), 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_radius(box, kRadius, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* label = lv_label_create(box);
    if (name.empty()) {
        lv_label_set_text(label, FONT_AWESOME_USER);
        lv_obj_set_style_text_font(label, &font_awesome_30_1, 0);
    } else {
        // 取首个 UTF-8 字符
        const unsigned char lead = static_cast<unsigned char>(name[0]);
        const size_t len = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        char first[5] = {};
        std::memcpy(first, name.data(), std::min(len, name.size()));
        if (len == 1) {
            first[0] = static_cast<char>(std::toupper(lead));
        }
        lv_label_set_text(label, first);
        lv_obj_set_style_text_font(label, UiFont(UiFontRole::Emphasis), 0);
    }
    lv_obj_set_style_text_color(label, UiColorForeground(), 0);
    lv_obj_center(label);
    return box;
}

std::string PhoneFormatNumber(std::string_view raw) {
    const bool mobile = raw.size() == 11 && raw[0] == '1' && std::all_of(raw.begin(), raw.end(), [](char c) {
                            return std::isdigit(static_cast<unsigned char>(c));
                        });
    if (!mobile) {
        return std::string(raw);
    }
    char formatted[13];
    std::memcpy(formatted, raw.data(), 3);
    formatted[3] = ' ';
    std::memcpy(formatted + 4, raw.data() + 3, 4);
    formatted[8] = ' ';
    std::memcpy(formatted + 9, raw.data() + 7, 4);
    return std::string(formatted, sizeof(formatted));
}

void PhoneCreateEmptyHint(lv_obj_t* parent, const char* text) {
    // Valet：贴左边线，列表顶下面一点，和列表行的文字对齐
    lv_obj_t* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label, LV_HOR_RES - 2 * kPad);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_pos(label, kPad, 56);
}

lv_obj_t* PhoneCreateSingleLineInput(lv_obj_t* parent, const char* hint, lv_coord_t width, lv_coord_t height,
                                    lv_coord_t cursor_width) {
    lv_obj_t* input = lv_textarea_create(parent);
    lv_obj_remove_style_all(input);
    const lv_font_t* font = UiFont();
    lv_obj_set_style_text_font(input, font, LV_PART_MAIN);
    // LVGL 从内容区顶部绘制提示和正文，按字体行高分配上下留白。
    const lv_coord_t vertical_space = std::max<lv_coord_t>(0, height - lv_font_get_line_height(font));
    lv_obj_set_style_pad_top(input, vertical_space / 2, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(input, vertical_space - vertical_space / 2, LV_PART_MAIN);
    lv_textarea_set_one_line(input, true);
    lv_obj_set_size(input, width, height);
    lv_obj_set_scroll_dir(input, LV_DIR_HOR);
    lv_textarea_set_placeholder_text(input, hint);
    ScreenKeyboardPrepareInput(input);
    if (cursor_width > 0) {
        lv_obj_set_style_border_color(input, UiColorForeground(), LV_PART_CURSOR);
        lv_obj_set_style_border_width(input, cursor_width, LV_PART_CURSOR);
        lv_obj_set_style_border_side(input, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
        lv_obj_set_style_opa(input, LV_OPA_COVER, LV_PART_CURSOR);
    }
    return input;
}

// ── 号码用的拨号键盘：和拨号页一样的方格键（直角、2 px 框、44 px 数字），右边一列是删除和确认。
//   1 2 3 ⌫
//   4 5 6 ⌫      ⌫ 点一下删一位，按住清空
//   7 8 9 ✓      ✓ 黑底，同全键盘的勾选
//   + 0 # ✓
namespace {
struct NumberPad {
    lv_obj_t* textarea = nullptr;
    void (*confirm)() = nullptr;
};

void PadKeyStyle(lv_obj_t* key, bool dark) {
    lv_obj_remove_style_all(key);
    lv_obj_set_style_border_color(key, UiColorForeground(), 0);
    lv_obj_set_style_border_width(key, 2, 0);
    lv_obj_set_style_bg_color(key, dark ? UiColorForeground() : UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(key, LV_OPA_COVER, 0);
    lv_obj_clear_flag(key, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(key, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(key, kTouchUiOwnsHorizontalDrag);
    HapticAttachClick(key);
}

// 按字形墨迹上下居中（拨号页同样做法），不受字体行框留白影响
lv_obj_t* PadLabel(lv_obj_t* key, const char* text, const lv_font_t* font, lv_coord_t key_h) {
    lv_obj_t* label = lv_label_create(key);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, UiColorForeground(), 0);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_coord_t top = LV_COORD_MAX, bottom = LV_COORD_MIN;
    for (const char* p = text; *p != '\0'; ++p) {   // 只有 ASCII
        lv_font_glyph_dsc_t g{};
        if (lv_font_get_glyph_dsc(font, &g, static_cast<uint8_t>(*p), 0) && g.box_h > 0) {
            const lv_coord_t t = font->line_height - font->base_line - g.box_h - g.ofs_y;
            top = std::min(top, t);
            bottom = std::max<lv_coord_t>(bottom, t + g.box_h);
        }
    }
    if (top > bottom) {
        lv_obj_center(label);
    } else {
        lv_obj_align(label, LV_ALIGN_TOP_MID, 0, (key_h - 4 - (bottom - top)) / 2 - top);   // 4 = 上下框
    }
    return label;
}

// 退格符号：字体里没有，和拨号页一样用折线画左尖头框加叉号
void PadBackspaceGlyph(lv_obj_t* key) {
    static constexpr lv_coord_t W = 36, H = 28, T = W * 3 / 10;
    static const lv_point_precise_t kFrame[] = {{T, 1}, {W - 1, 1}, {W - 1, H - 1}, {T, H - 1}, {1, H / 2}, {T, 1}};
    static const lv_point_precise_t kCross1[] = {{W * 9 / 20, H * 3 / 10}, {W * 15 / 20, H * 7 / 10}};
    static const lv_point_precise_t kCross2[] = {{W * 15 / 20, H * 3 / 10}, {W * 9 / 20, H * 7 / 10}};
    lv_obj_t* glyph = lv_obj_create(key);
    lv_obj_remove_style_all(glyph);
    lv_obj_set_size(glyph, W, H);
    lv_obj_center(glyph);
    lv_obj_clear_flag(glyph, LV_OBJ_FLAG_CLICKABLE);
    const struct { const lv_point_precise_t* points; uint32_t count; } kParts[] = {{kFrame, 6}, {kCross1, 2}, {kCross2, 2}};
    for (const auto& part : kParts) {
        lv_obj_t* line = lv_line_create(glyph);
        lv_line_set_points(line, part.points, part.count);
        lv_obj_set_style_line_width(line, 3, 0);
        lv_obj_set_style_line_rounded(line, true, 0);
        lv_obj_set_style_line_color(line, UiColorForeground(), 0);
    }
}

lv_obj_t* CreateNumberPad(lv_obj_t* parent, lv_obj_t* textarea, void (*confirm)()) {
    auto* pad = new (std::nothrow) NumberPad{textarea, confirm};
    if (pad == nullptr) {
        return nullptr;
    }
    const lv_coord_t height = ScreenKeyboardForTextareaHeight();
    lv_obj_t* sheet = lv_obj_create(parent);
    lv_obj_remove_style_all(sheet);
    lv_obj_set_size(sheet, lv_pct(100), height);
    lv_obj_align(sheet, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(sheet, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(sheet, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(sheet, 1, 0);
    lv_obj_set_style_border_color(sheet, UiColorForeground(), 0);
    lv_obj_clear_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);   // 键之间的空隙不落到下面的页面
    lv_obj_add_event_cb(sheet, [](lv_event_t* e) {
        if (lv_event_get_target_obj(e) == lv_event_get_current_target_obj(e)) {
            delete static_cast<NumberPad*>(lv_event_get_user_data(e));
        }
    }, LV_EVENT_DELETE, pad);

    constexpr lv_coord_t kSide = kValetPageSide, kGap = 12, kTop = 16, kBottom = 16;
    const lv_coord_t w = LV_HOR_RES - 2 * kSide;
    const lv_coord_t key_w = (w - 3 * kGap) / 4;
    const lv_coord_t key_h = (height - kTop - kBottom - 3 * kGap) / 4;
    static const char* const kDigits[4][3] = {{"1", "2", "3"}, {"4", "5", "6"}, {"7", "8", "9"}, {"+", "0", "#"}};
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 3; ++c) {
            lv_obj_t* key = lv_obj_create(sheet);
            PadKeyStyle(key, false);
            lv_obj_set_size(key, key_w, key_h);
            lv_obj_set_pos(key, kSide + c * (key_w + kGap), kTop + r * (key_h + kGap));
            PadLabel(key, kDigits[r][c], &kValetDialFont, key_h);
            lv_obj_add_event_cb(key, [](lv_event_t* e) {
                auto* pad = static_cast<NumberPad*>(lv_event_get_user_data(e));
                auto* label = lv_obj_get_child(lv_event_get_current_target_obj(e), 0);
                lv_textarea_add_text(pad->textarea, lv_label_get_text(label));
            }, LV_EVENT_CLICKED, pad);
        }
    }
    const lv_coord_t right_x = kSide + 3 * (key_w + kGap);
    lv_obj_t* erase = lv_obj_create(sheet);
    PadKeyStyle(erase, false);
    lv_obj_set_size(erase, key_w, 2 * key_h + kGap);
    lv_obj_set_pos(erase, right_x, kTop);
    PadBackspaceGlyph(erase);
    lv_obj_add_event_cb(erase, [](lv_event_t* e) {
        lv_textarea_delete_char(static_cast<NumberPad*>(lv_event_get_user_data(e))->textarea);
    }, LV_EVENT_CLICKED, pad);
    lv_obj_add_event_cb(erase, [](lv_event_t* e) {
        lv_textarea_set_text(static_cast<NumberPad*>(lv_event_get_user_data(e))->textarea, "");
    }, LV_EVENT_LONG_PRESSED, pad);
    lv_obj_t* done = lv_obj_create(sheet);
    PadKeyStyle(done, true);
    lv_obj_set_size(done, key_w, 2 * key_h + kGap);
    lv_obj_set_pos(done, right_x, kTop + 2 * (key_h + kGap));
    // 勾也用折线画：图标字体里的勾在这块黑键上太小
    static const lv_point_precise_t kCheck[] = {{2, 17}, {13, 28}, {38, 3}};
    lv_obj_t* tick = lv_line_create(done);
    lv_line_set_points(tick, kCheck, 3);
    lv_obj_set_style_line_width(tick, 4, 0);
    lv_obj_set_style_line_rounded(tick, true, 0);
    lv_obj_set_style_line_color(tick, UiColorBackground(), 0);
    lv_obj_clear_flag(tick, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(tick);
    lv_obj_add_event_cb(done, [](lv_event_t* e) {
        auto* pad = static_cast<NumberPad*>(lv_event_get_user_data(e));
        if (pad->confirm) {
            // 下一轮再调：回调会删掉这块键盘
            lv_async_call([](void* fn) { reinterpret_cast<void (*)()>(fn)(); }, reinterpret_cast<void*>(pad->confirm));
        }
    }, LV_EVENT_CLICKED, pad);
    return sheet;
}
}  // namespace

lv_obj_t* PhoneCreateKeyboardOverlay(lv_obj_t* input, lv_obj_t* field, lv_event_cb_t dismiss, void (*confirm)(),
                                     bool chinese) {
    lv_obj_t* screen = lv_obj_get_screen(field);
    lv_obj_t* panel = lv_obj_create(screen);
    lv_obj_remove_style_all(panel);
    lv_obj_set_size(panel, lv_pct(100), lv_pct(100));
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_CLICKABLE);

    // 保留输入区与键盘的触摸，其余区域点击时收起键盘。
    lv_area_t bounds{};
    lv_obj_get_coords(field, &bounds);
    const lv_coord_t keyboard_top = lv_obj_get_height(screen) - ScreenKeyboardForTextareaHeight();
    auto create_dismiss_area = [&](lv_coord_t y, lv_coord_t height) {
        if (height <= 0) {
            return;
        }
        lv_obj_t* area = lv_obj_create(panel);
        lv_obj_remove_style_all(area);
        lv_obj_set_pos(area, 0, y);
        lv_obj_set_size(area, lv_obj_get_width(screen), height);
        lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(area, dismiss, LV_EVENT_CLICKED, nullptr);
    };
    create_dismiss_area(0, bounds.y1);
    create_dismiss_area(bounds.y2 + 1, keyboard_top - bounds.y2 - 1);

    // 文字用 Valet 系统键盘（和书架搜书同一个，词库、下载和官方拼音键盘共用）；号码用拨号键盘
    lv_obj_t* keyboard = chinese ? ScreenKeyboardForTextarea(panel, input, confirm) : CreateNumberPad(panel, input, confirm);
    if (keyboard == nullptr) {
        lv_obj_delete(panel);
        return nullptr;
    }
    return panel;
}

static lv_obj_t* PhoneCreateListFilter(lv_obj_t* parent, const char* text, lv_coord_t x, lv_coord_t y,
                                 lv_event_cb_t callback, void* data) {
    lv_obj_t* btn = lv_obj_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, UiSx(76), kPhoneListBarH);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(btn, UiColorForeground(), 0);
    lv_obj_set_style_border_width(btn, 2, 0);
    lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(btn);
    lv_obj_add_event_cb(btn, callback, LV_EVENT_CLICKED, data);
    lv_obj_t* label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, UiFont(UiFontRole::CaptionEmphasis), 0);
    lv_obj_center(label);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return btn;
}


static void PhoneSetListFilterActive(lv_obj_t* button, bool active) {
    lv_obj_set_style_bg_color(button, active ? UiColorForeground() : UiColorBackground(), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(button, 0),
                                active ? UiColorBackground() : UiColorForeground(), 0);
}

lv_coord_t PhoneCreateListFilterBar(lv_obj_t* parent, lv_coord_t width, lv_coord_t y,
                                   const char* const* labels, unsigned count, lv_event_cb_t changed) {
    auto* bar = lv_obj_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    const auto inset = ScreenPageInset(kPhoneListPad);
    lv_obj_set_pos(bar, inset, y);
    lv_obj_set_size(bar, width - 2 * inset, kPhoneListBarH + kPhoneListBarGap);
    lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(bar, 1, 0);
    lv_obj_set_style_border_color(bar, UiColorForeground(), 0);
    lv_obj_set_style_border_opa(bar, LV_OPA_40, 0);
    for (unsigned i = 0; i < count; ++i) {
        auto* button = PhoneCreateListFilter(bar, labels[i], i * UiSx(84), 0,
            [](lv_event_t* event) {
                auto* selected = lv_event_get_target_obj(event);
                auto* bar = lv_obj_get_parent(selected);
                for (uint32_t n = 0; n < lv_obj_get_child_count(bar); ++n) {
                    auto* button = lv_obj_get_child(bar, n);
                    PhoneSetListFilterActive(button, button == selected);
                }
            }, nullptr);
        PhoneSetListFilterActive(button, i == 0);
        lv_obj_add_event_cb(button, changed, LV_EVENT_CLICKED, reinterpret_cast<void*>(uintptr_t(i)));
    }
    return y + kPhoneListBarH + kPhoneListBarGap;
}

void PhoneListGesture(lv_event_t* event) {
    ScreenHandlePagedGesture(event, ScrollPhoneList, lv_event_get_user_data(event));
}

bool PhoneListPage(lv_obj_t* list, int delta) {
    return list != nullptr && (ScrollPhoneList(list, delta) || delta > 0);
}

void PhoneRestoreListScroll(lv_obj_t* list, int32_t scroll_y) {
    lv_obj_update_layout(list);
    const int32_t maximum = std::max<int32_t>(0, lv_obj_get_scroll_bottom(list));
    lv_obj_scroll_to_y(list, std::clamp<int32_t>(scroll_y, 0, maximum), LV_ANIM_OFF);
}

lv_obj_t* PhoneCreateListRow(lv_obj_t* list, std::string_view name, lv_coord_t width, lv_coord_t height,
                            lv_coord_t y, lv_coord_t inset, lv_coord_t avatar_size) {
    lv_obj_t* row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, width, height);
    lv_obj_set_pos(row, 0, y);
    lv_obj_clear_flag(row, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    // Valet 不画首字头像（avatar_size 为 0）：认不出是谁，还占一列（模拟器新设计同）
    if (avatar_size > 0) {
        lv_obj_t* avatar = PhoneCreateAvatar(row, name, avatar_size);
        lv_obj_set_pos(avatar, inset, (height - avatar_size) / 2);
    }
    return row;
}

void PhoneCreateListTitle(lv_obj_t* row, const char* text, lv_coord_t x, lv_coord_t y, lv_coord_t width) {
    lv_obj_t* title = lv_label_create(row);
    lv_label_set_text(title, text);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_width(title, width);
    lv_obj_set_style_text_font(title, UiFont(UiFontRole::Emphasis), 0);
    lv_obj_set_pos(title, x, y);
}

lv_obj_t* PhoneCreateListCallButton(lv_obj_t* row, lv_coord_t x, lv_coord_t y, lv_coord_t size,
                                   lv_event_cb_t callback, void* data) {
    lv_obj_t* call = PhoneCreateIconButton(row, FONT_AWESOME_PHONE, size);
    lv_obj_set_pos(call, x, y);
    lv_obj_add_event_cb(call, callback, LV_EVENT_CLICKED, data);
    return call;
}

void PhoneCreateListDivider(lv_obj_t* parent, lv_coord_t x, lv_coord_t y, lv_coord_t width) {
    lv_obj_t* line = lv_obj_create(parent);
    lv_obj_remove_style_all(line);
    lv_obj_set_size(line, width, 1);
    lv_obj_set_pos(line, x, y);
    lv_obj_set_style_bg_color(line, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_40, 0);
}

void PhoneShellShowContactForm(const PhoneContact* contact) try {
    if (contact != nullptr) {
        s_editing_contact = *contact;
    }
    s_form_number.clear();
    s_form_return = PhoneTab::Contacts;
    RequestTab(contact == nullptr ? PhoneTab::AddContact : PhoneTab::EditContact);
} catch (const std::bad_alloc&) {
    ESP_LOGE("PhoneUi", "operation=update_ui result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

void PhoneShellContactFromCallLog(const std::string& number) try {
    const auto contacts = PhoneContactsGet();
    const PhoneContact* contact = PhoneFindContact(contacts, number.c_str());
    if (contact != nullptr) {
        s_editing_contact = *contact;
        s_form_number.clear();
    } else {
        s_form_number = number;
    }
    s_form_return = PhoneTab::CallLog;
    RequestTab(contact != nullptr ? PhoneTab::EditContact : PhoneTab::AddContact);
} catch (const std::bad_alloc&) {
    ESP_LOGE("PhoneUi", "operation=update_ui result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

void PhoneShellLeaveContactForm() {
    const PhoneTab back = s_form_return;
    s_form_return = PhoneTab::Contacts;
    s_form_number.clear();
    RequestTab(back);
}

void PhoneShellShowContacts() {
    RequestTab(PhoneTab::Contacts);
}

void PhoneShellDial(const std::string& number) try {
    // 由列表行内按钮触发：推迟到下一轮 UI 再切页，避免在按钮自身的事件里删除它
    s_pending_dial = number;
    if (!ScreenLvAsync([](void*) {
            if (s_ui.screen == nullptr || s_pending_dial.empty()) {
                return;
            }
            const std::string number = std::move(s_pending_dial);
            s_pending_dial.clear();
            // Valet：拨出走拨号页里的通话视图（显示切 4G、等 VoLTE 等阶段）；2.0.90 的整屏通话页只给来电
            if (s_tab != PhoneTab::Dialpad) {
                ShowTab(PhoneTab::Dialpad);
            }
            DialpadViewDial(number);
        })) {
        s_pending_dial.clear();
        ESP_LOGW("PhoneUi", "operation=dial stage=schedule result=unavailable");
    }
} catch (const std::bad_alloc&) {
    ESP_LOGE("PhoneUi", "operation=update_ui result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

void SmsShellShowThread(const std::string& number) {
    RequestTab(PhoneTab::Message, number);
}

void SmsShellShowCompose() {
    RequestTab(PhoneTab::Compose);
}

void SmsShellShowMessages() {
    RequestTab(PhoneTab::Messages);
}

bool SmsUiSubmitSend(const std::string& number, const std::string& text, uint32_t& completion) {
    const auto result = SmsModemSend(number, text, completion);
    ScreenShowToast(result == SmsSendResult::Ok ? LangString_SMS_SENDING : SendResultText(result));
    return result == SmsSendResult::Ok;
}

static lv_obj_t* CreateCellularScreen(bool sms) {
    if (s_ui.screen) {
        OnLeave();
    }
    s_page.Unbind();
    ++s_generation;
    s_ui = {};
    s_ui.call_mode = PhoneCallGetSnapshot().phase != PhoneCallPhase::Idle;
    s_sms_mode = sms;
    s_returning = false;
    s_seen_call_sequence = PhoneCallGetSnapshot().sequence;
    s_tab = PhoneTab::Dialpad;
    ScreenSetIsHome(false);

    lv_obj_t* scr = lv_obj_create(nullptr);
    s_ui.screen = scr;
    lv_obj_set_style_bg_color(scr, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_font(scr, UiFont(), 0);
    lv_obj_set_style_text_color(scr, UiColorForeground(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    const EpdStatusBar status = ScreenCreateStatusBar(scr);

    s_ui.content_top = status.height;
    s_ui.content_w = LV_HOR_RES;
    s_ui.content_h = LV_VER_RES - status.height;
    s_ui.content = lv_obj_create(scr);
    lv_obj_remove_style_all(s_ui.content);
    lv_obj_set_size(s_ui.content, s_ui.content_w, s_ui.content_h);
    lv_obj_set_pos(s_ui.content, 0, s_ui.content_top);
    lv_obj_clear_flag(s_ui.content, LV_OBJ_FLAG_SCROLLABLE);

    s_ui.head = ValetPageHeadCreate(scr, ZhEn("电话", "Phone"), "");
    lv_obj_set_y(s_ui.head.box, status.height);
    s_ui.foot = ValetPageFootCreate(scr, "", ValetBackName(), OnFootBack);
    if (sms) {
        CreateSmsHeadChip();
    } else {
        CreateTabBar(scr);
    }
    DialpadViewClearNumber();
    s_tab_before_call = PhoneTab::Dialpad;
    s_returning = false;
    const PhoneCallSnapshot snap = PhoneCallGetSnapshot();
    s_opened_for_call = snap.incoming && IsFullscreenCall(snap);
    if (sms) {
        s_seen_sms_sequence = SmsModemGetSnapshot().sequence;
        s_seen_contacts = PhoneContactsVersion();
        s_sms_sync_ticks = 0;
        SmsStoreRequestLoad();
        PhoneContactsRequestLoad();
        SmsModemRequestSync();
        s_sms_number = std::move(s_sms_launch);
        s_sms_launch.clear();
        ShowTab(s_sms_number.empty() ? PhoneTab::Messages : PhoneTab::Message);
    } else {
        ShowTab(IsFullscreenCall(snap) ? PhoneTab::Incoming : PhoneTab::Dialpad);
    }

    VkKeyScreenDesc keys{sms ? PhoneScreen::CreateSms : PhoneScreen::Create, OnVkKey};
    keys.on_page_key = OnPageKey;
    VkKey_AttachScreen(scr, sms ? "sms" : kScreenId, keys);
    s_page.Bind(scr, {PollViews, nullptr, OnLeave, kPollMs});
    return scr;
}

// 2.0.90 来电整屏页用的底部分隔线
void PhoneCreateFooterRule(lv_obj_t* parent, lv_coord_t width, lv_coord_t y) {
    lv_obj_t* rule = lv_obj_create(parent);
    lv_obj_remove_style_all(rule);
    lv_obj_set_size(rule, width - 2 * kPad, 2);
    lv_obj_set_pos(rule, kPad, y);
    lv_obj_set_style_bg_color(rule, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    lv_obj_clear_flag(rule, LV_OBJ_FLAG_CLICKABLE);
}

lv_obj_t* PhoneScreen::Create() {
    return CreateCellularScreen(false);
}

bool PhoneScreen::IsActive() {
    return s_ui.screen && !s_sms_mode;
}

lv_obj_t* PhoneScreen::CreateSms() {
    return CreateCellularScreen(true);
}

bool PhoneScreen::IsViewingSmsThread(const std::string& number) {
    return s_ui.screen && s_sms_mode && s_tab == PhoneTab::Message &&
        SmsNormalizeNumber(number) == SmsNormalizeNumber(s_sms_number);
}

void PhoneScreen::OpenSmsThread(const std::string& number) try {
    if (s_ui.screen && s_sms_mode) {
        SmsShellShowThread(number);
    } else {
        s_sms_launch = number;
        if (!UiOpenApp(UiAppId::Sms)) {
            s_sms_launch.clear();
            ESP_LOGW("CellularUi", "operation=open_message result=blocked");
        }
    }
} catch (const std::bad_alloc&) {
    s_sms_launch.clear();
    ESP_LOGE("CellularUi", "operation=open_message result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}
