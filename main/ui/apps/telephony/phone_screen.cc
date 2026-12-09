#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <new>
#include <esp_log.h>
#include "assets/lang_cellular.h"
#include "assets/lang_screen.h"
#include "assets/lang_config.h"
#include "business/network/network_settings.h"
#include "business/telephony/phone_call.h"
#include "business/telephony/phone_contacts.h"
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

// 前三项是分栏（枚举值不是分栏顺序，见 kTabOrder）；AddContact / EditContact 为通讯录的子页，隐藏分栏
enum class PhoneTab : uint8_t {
    CallLog,      // 通话记录
    Contacts,     // 通讯录
    Dialpad,      // 拨号键盘
    AddContact,   // 新增联系人
    EditContact,  // 修改联系人
};

// 分栏从左到右：通话记录、通讯录、拨号键盘（同官方）
static constexpr PhoneTab kTabOrder[3] = {PhoneTab::CallLog, PhoneTab::Contacts, PhoneTab::Dialpad};

struct PhoneShellUi {
    lv_obj_t* screen = nullptr;     // 页面根控件
    ValetPageHead head;             // 页头：「电话」或子页标题
    lv_obj_t* tabs = nullptr;       // 斜切分栏
    lv_obj_t* tab_icons[3] = {};    // 分栏里的小图标（选中时画白色）
    lv_obj_t* foot = nullptr;       // 页脚页码标签（用来找返回名字）
    lv_obj_t* content = nullptr;    // 当前分栏内容
    lv_coord_t content_top = 0;     // 状态栏下沿
    lv_coord_t content_w = 0;       // 内容区宽度
    lv_coord_t content_h = 0;       // 状态栏以下的整屏高度
    bool call_mode = false;         // 通话中：分栏藏起，内容从页头下面开始
};

static PhoneShellUi s_ui;
static UiPageLifecycle s_page;
static PhoneTab s_tab = PhoneTab::Dialpad;
static PhoneTab s_pending_tab = PhoneTab::Dialpad;
static std::string s_pending_dial;
static PhoneContact s_editing_contact;
static uint32_t s_seen_call_sequence = 0;  // 所有电话分栏共用错误通知，避免重复提示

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
        case PhoneTab::Dialpad:
        default:
            return LangString_PHONE_TAB_DIALPAD;
    }
}

// clean 离页时为 false：屏幕可能正在删除，只重置页面状态不操作控件
static void DestroyActiveView(bool clean) {
    if (clean && IsContactForm(s_tab)) {
        AddContactViewCloseOverlay();
    }
    if (clean && s_tab == PhoneTab::Contacts) {
        ContactsViewCloseOverlay();
    }
    switch (s_tab) {
        case PhoneTab::CallLog:
            CallLogViewDestroy();
            break;
        case PhoneTab::Contacts:
            ContactsViewDestroy();
            break;
        case PhoneTab::Dialpad:
            DialpadViewDestroy();
            break;
        case PhoneTab::AddContact:
        case PhoneTab::EditContact:
            AddContactViewDestroy();
            break;
    }
    if (clean && s_ui.content != nullptr) {
        lv_obj_clean(s_ui.content);
    }
}

static void RefreshTabBar();

// 页头、分栏、页脚和内容区的位置随当前子页和通话状态走
static void PlaceContent() {
    const bool form = IsContactForm(s_tab);
    const bool tabs = !form && !(s_ui.call_mode && s_tab == PhoneTab::Dialpad);
    if (form) {
        ValetPageHeadSet(s_ui.head, TabTitle(s_tab), "");
    } else {
        const bool internal = NetworkSettingsSimSlot() == 1;  // 1 = 内置卡（同 phone_call.cc kSimSlotInternal）
        ValetPageHeadSet(s_ui.head, ZhEn("电话", "Phone"),
                         internal ? LangString_SETTINGS_NET_SIM_INT : LangString_SETTINGS_NET_SIM_EXT);
    }
    ValetPageFootSetBack(ValetPageFootBackLabel(s_ui.foot), form ? TabTitle(PhoneTab::Contacts) : ValetBackName());
    if (tabs) {
        lv_obj_remove_flag(s_ui.tabs, LV_OBJ_FLAG_HIDDEN);
        RefreshTabBar();
    } else {
        lv_obj_add_flag(s_ui.tabs, LV_OBJ_FLAG_HIDDEN);
    }
    const lv_coord_t top = kValetPageHeadH;
    lv_obj_set_pos(s_ui.content, 0, s_ui.content_top + top);
    lv_obj_set_height(s_ui.content, s_ui.content_h - top - kValetPageFootH - (tabs ? kPhoneTabsSpace : 0));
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
            ContactsViewCreate(area);
            break;
        case PhoneTab::Dialpad:
            DialpadViewCreate(area);
            break;
        case PhoneTab::AddContact:
        case PhoneTab::EditContact:
            AddContactViewCreate(area, tab == PhoneTab::EditContact ? &s_editing_contact : nullptr);
            break;
    }
} catch (const std::bad_alloc&) {
    ESP_LOGE("PhoneUi", "operation=update_ui result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

// 推迟到下一轮 UI 再切页，避免在触发按钮自身的事件里删除它
static void RequestTab(PhoneTab tab) {
    s_pending_tab = tab;
    if (!ScreenLvAsync([](void*) {
            if (s_ui.screen != nullptr && s_pending_tab != s_tab) {
                ShowTab(s_pending_tab);
            }
        })) {
        ESP_LOGW("PhoneUi", "operation=switch_tab stage=schedule result=unavailable");
    }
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

// 页面生命周期与按键
static void PollViews() try {
    if (s_ui.screen == nullptr) {
        return;
    }
    const PhoneCallSnapshot snap = PhoneCallGetSnapshot();
    if (snap.sequence != s_seen_call_sequence) {
        s_seen_call_sequence = snap.sequence;
        if (snap.phase == PhoneCallPhase::Idle && snap.last_end == PhoneCallEnd::AudioRouteFailed) {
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
    switch (s_tab) {
        case PhoneTab::CallLog:
            CallLogViewPoll();
            break;
        case PhoneTab::Contacts:
            ContactsViewPoll();
            break;
        case PhoneTab::Dialpad:
            DialpadViewPoll();
            break;
        case PhoneTab::AddContact:
        case PhoneTab::EditContact:
            break;
    }
} catch (const std::bad_alloc&) {
    ESP_LOGE("PhoneUi", "operation=update_ui result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

static void OnBackClicked(lv_event_t*) {
    if (IsContactForm(s_tab)) {
        PhoneShellShowContacts();
    } else {
        ScreenNavigateBack();
    }
}

static void OnLeave() {
    PhoneCallHangup();
    DestroyActiveView(false);
    s_ui = {};
}

static void OnFootBack(lv_event_t* e) {
    OnBackClicked(e);
}

static bool OnVkKey(const char* key) {
    const bool prev = std::strcmp(key, "vk_prev") == 0;
    const bool next = std::strcmp(key, "vk_next") == 0;
    if (!prev && !next) {
        return false;
    }
    const int delta = prev ? -1 : 1;
    switch (s_tab) {
        case PhoneTab::CallLog:
            return CallLogViewPage(delta);
        case PhoneTab::Contacts:
            return ContactsViewPage(delta);
        case PhoneTab::AddContact:
        case PhoneTab::EditContact:
            if (prev) {
                PhoneShellShowContacts();
            }
            return true;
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
            if (!long_press) {
                ContactsViewPage(delta);
            }
            return true;
        default:
            return false;
    }
}

lv_obj_t* PhoneCreateOutlinedButton(lv_obj_t* parent, lv_coord_t width, lv_coord_t height, lv_coord_t radius) {
    lv_obj_t* btn = lv_obj_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, width, height);
    lv_obj_set_style_bg_color(btn, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(btn, UiColorForeground(), 0);
    lv_obj_set_style_border_width(btn, 2, 0);
    lv_obj_set_style_radius(btn, radius, 0);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(btn);
    return btn;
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
    lv_obj_set_style_border_color(input, UiColorForeground(), LV_PART_CURSOR);
    lv_obj_set_style_border_width(input, cursor_width, LV_PART_CURSOR);
    lv_obj_set_style_border_side(input, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
    lv_obj_set_style_anim_duration(input, 0, LV_PART_CURSOR);
    lv_obj_set_style_opa(input, LV_OPA_TRANSP, LV_PART_CURSOR);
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
    lv_obj_t* avatar = PhoneCreateAvatar(row, name, avatar_size);
    lv_obj_set_pos(avatar, inset, (height - avatar_size) / 2);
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
    RequestTab(contact == nullptr ? PhoneTab::AddContact : PhoneTab::EditContact);
} catch (const std::bad_alloc&) {
    ESP_LOGE("PhoneUi", "operation=update_ui result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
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

lv_obj_t* PhoneScreen::Create() {
    s_ui = {};
    s_ui.call_mode = PhoneCallGetSnapshot().phase != PhoneCallPhase::Idle;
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

    // 公共状态栏：左上角网络信号、时间与电量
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
    CreateTabBar(scr);
    DialpadViewClearNumber();
    ShowTab(PhoneTab::Dialpad);

    VkKeyScreenDesc keys{PhoneScreen::Create, OnVkKey};
    keys.on_page_key = OnPageKey;
    VkKey_AttachScreen(scr, kScreenId, keys);
    s_page.Bind(scr, {PollViews, nullptr, OnLeave, kPollMs});
    return scr;
}
