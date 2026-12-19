#include <algorithm>
#include <cstring>
#include <new>
#include <string>
#include <vector>
#include <esp_log.h>
#include "assets/lang_cellular.h"
#include "assets/lang_config.h"
#include "assets/lang_screen.h"
#include "business/sms/sms_store.h"
#include "business/telephony/phone_call.h"
#include "business/telephony/phone_contacts.h"
#include "ui/apps/telephony/phone_views.h"
#include "ui/common/widgets/screen_layout.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/drawing/ui_scale.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/modal.h"
#include "ui/common/widgets/paged_chat_view.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_text.h"
#include "ui/common/widgets/screen_keyboard.h"
#include "ui/common/widgets/ime/zh_CN/screen_pinyin_input.h"
#include "ui/home/valet_page.h"
#include "ui/common/runtime/haptic_feedback.h"

// Valet 设计（模拟器 sim/ 新设计 → 短信）：
//  - 会话：对方纯文字靠左、自己黑底斜切块靠右（PagedChatView 的 valet 样式）；底部一条直角描边栏，
//    左边输入，右边黑色斜切「发送」贴着外框（同「按住说话」那一条）。
//  - 新信息：「收件人」输入框 + 「通讯录」，「内容」框撑满剩下的高度，右上角 0 / 70 字数，
//    最下面斜切「取消 | 发送」两格，发送是黑格。
static constexpr const char* kTag = "SmsEditor";
static constexpr lv_coord_t kGap = UiSy(8);
static constexpr lv_coord_t kSide = kValetPageSide;
static constexpr lv_coord_t kBarH = 96;      // 会话底部输入栏高（模拟器 36 × 2.67）
static constexpr lv_coord_t kFieldH = 80;    // 收件人输入框高
static constexpr lv_coord_t kActsH = 89;     // 「取消 | 发送」高（同拨号页「拨打」）
static constexpr lv_coord_t kBorder = kValetSlantBorder;

struct SmsEditorUi {
    lv_obj_t* root = nullptr;
    lv_obj_t* input = nullptr;
    lv_obj_t* composer = nullptr;
    lv_obj_t* recipient_input = nullptr;
    lv_obj_t* active_input = nullptr;
    lv_obj_t* keyboard_panel = nullptr;
    lv_obj_t* contact_mask = nullptr;
    lv_obj_t* count = nullptr;   // 新信息：右上角「n / 70」
    lv_obj_t* send = nullptr;    // 发送按钮（发送中置灰）
    std::string number;
    std::string send_number; // 已接纳请求的目标，完成前不改变
    bool sending = false;
    uint32_t send_sequence = 0; // 对应本次请求的完成版本，忽略其他任务结果
    PagedChatView chat;
};

static SmsEditorUi s_ui;

static const char* ZhEn(const char* zh, const char* en) {
    return std::strcmp(LangCurrent(), "zh-CN") == 0 ? zh : en;
}
static UiModal s_picker_modal;
static uint32_t s_seen_version = 0;

static void CloseKeyboard() {
    if (s_ui.keyboard_panel) {
        lv_obj_delete(s_ui.keyboard_panel);
    }
    s_ui.keyboard_panel = nullptr;
    s_ui.active_input = nullptr;
}

static void OpenKeyboard(lv_event_t* event) {
    auto* input = static_cast<lv_obj_t*>(lv_event_get_user_data(event));
    if (s_ui.sending || s_ui.active_input == input) {
        return;
    }
    CloseKeyboard();
    auto* keyboard = ScreenPinyinInputCreate(lv_obj_get_screen(input), input, CloseKeyboard);
    if (keyboard) {
        s_ui.active_input = input;
        s_ui.keyboard_panel = keyboard;
        ScreenKeyboardBindInput(keyboard, input, CloseKeyboard, s_ui.composer, s_ui.root);
    }
}

static void CloseContactPicker() {
    if (s_ui.contact_mask) {
        CellularListViewCloseOverlay();
        s_picker_modal.Unbind();
        CellularListViewDestroy();
        lv_obj_delete(s_ui.contact_mask);
        s_ui.contact_mask = nullptr;
    }
}

static void PickContact(const PhoneContact& contact) try {
    const std::string number = contact.number;
    CloseContactPicker();
    lv_textarea_set_text(s_ui.recipient_input, number.c_str());
} catch (const std::bad_alloc&) {
    ESP_LOGE(kTag, "operation=pick_contact result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

static void ShowContactPicker() try {
    CloseKeyboard();
    if (s_ui.sending || s_ui.contact_mask || !s_ui.root) {
        return;
    }
    PhoneContactsRequestLoad();
    lv_obj_t* screen = lv_obj_get_screen(s_ui.root);
    s_ui.contact_mask = lv_obj_create(screen);
    lv_obj_remove_style_all(s_ui.contact_mask);
    // 保留电话页面的状态栏绑定，关闭选择器后时钟和电量继续更新。
    const lv_coord_t status_h = ScreenStatusBarHeight();
    lv_obj_set_size(s_ui.contact_mask, LV_HOR_RES, LV_VER_RES - status_h);
    lv_obj_set_y(s_ui.contact_mask, status_h);
    lv_obj_set_style_bg_color(s_ui.contact_mask, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(s_ui.contact_mask, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_ui.contact_mask, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_ui.contact_mask, LV_OBJ_FLAG_CLICKABLE);

    auto* header = ScreenCreatePageHeader(s_ui.contact_mask, 0);
    auto* close = ScreenCreateBackButton(header, [](lv_event_t*) { CloseContactPicker(); });
    lv_obj_align(close, LV_ALIGN_LEFT_MID, ScreenPageInset(kPhoneListPad), 0);
    auto* title = lv_label_create(header);
    lv_label_set_text(title, LangString_PHONE_TAB_CONTACTS);
    lv_obj_set_style_text_font(title, ScreenListTitleFont(), 0);
    lv_obj_align_to(title, close, LV_ALIGN_OUT_RIGHT_MID, 0, 0);
    const lv_coord_t content_h = LV_VER_RES - status_h - kScreenListContentTop;
    lv_obj_t* content = lv_obj_create(s_ui.contact_mask);
    lv_obj_remove_style_all(content);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(content, LV_HOR_RES, content_h);
    lv_obj_set_y(content, kScreenListContentTop);
    CellularListViewCreate({content, LV_HOR_RES, content_h},
                           CellularListMode::ChooseContact, PickContact);
    s_picker_modal.Bind(s_ui.contact_mask, [](void*) {
        if (!CellularListViewHandleBack()) {
            CloseContactPicker();
        }
    }, nullptr, UiModalPolicy::Dismissible, [](void*) { CloseContactPicker(); },
    [](void*, int delta) { return CellularListViewPage(delta); });
} catch (const std::bad_alloc&) {
    ESP_LOGE(kTag, "operation=contact_picker result=no_memory");
    CloseContactPicker();
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

static void SetSending(bool sending) {
    s_ui.sending = sending;
    for (auto* object : {s_ui.input, s_ui.recipient_input, s_ui.send}) {
        if (object) {
            lv_obj_set_state(object, LV_STATE_DISABLED, sending);
        }
    }
}

static void OnSendClicked(lv_event_t*) try {
    if (s_ui.sending) {
        return;
    }
    std::string number = s_ui.number;
    if (number.empty()) {
        number = lv_textarea_get_text(s_ui.recipient_input);
        if (!PhoneNumberValid(number.c_str())) {
            const auto contacts = PhoneContactsGet();
            if (contacts) {
                for (const auto& contact : *contacts) {
                    if (contact.name == number) {
                        number = contact.number;
                        break;
                    }
                }
            }
        }
    }
    if (!SmsUiSubmitSend(number, lv_textarea_get_text(s_ui.input), s_ui.send_sequence)) {
        return;
    }
    s_ui.send_number = std::move(number);
    CloseKeyboard();
    SetSending(true);
} catch (const std::bad_alloc&) {
    ESP_LOGE(kTag, "operation=send result=no_memory");
    ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
}

static void PaintMessages(bool follow) {
    if (s_ui.number.empty()) {
        return;
    }
    SmsStoreMarkThreadRead(s_ui.number);
    const uint32_t version = SmsStoreVersion();
    const auto messages = SmsStoreGetThreadMessages(s_ui.number);
    if (!messages) {
        return;
    }
    std::vector<PagedChatMessage> view;
    view.reserve(messages->size());
    for (const auto& message : *messages) {
        view.push_back({message.direction == SmsDirection::Outgoing, message.text, message.time_epoch});
    }
    if (!s_ui.chat.ReplaceMessages(view, follow)) {
        ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
    }
    s_seen_version = version;
}

// 黑色斜切块（左边斜，高的 3/8）：会话里的「发送」
static void DrawSendSlant(lv_event_t* e) {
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

static lv_obj_t* Box(lv_obj_t* parent, lv_coord_t w, lv_coord_t h, bool border) {
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, w, h);
    if (border) {
        lv_obj_set_style_border_color(box, UiColorForeground(), 0);
        lv_obj_set_style_border_width(box, kBorder, 0);
    }
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    return box;
}

static lv_obj_t* Caption(lv_obj_t* parent, const char* text, lv_coord_t x, lv_coord_t y) {
    lv_obj_t* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, UiFont(UiFontRole::Caption), 0);
    lv_obj_set_pos(label, x, y);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    return label;
}

static void RefreshCount() {
    if (s_ui.count == nullptr || s_ui.input == nullptr) {
        return;
    }
    const char* text = lv_textarea_get_text(s_ui.input);
    unsigned chars = 0;
    for (const char* p = text; *p; ++p) {
        chars += (static_cast<unsigned char>(*p) & 0xC0) != 0x80;   // 只数 UTF-8 首字节
    }
    lv_label_set_text_fmt(s_ui.count, "%u / %u", chars, static_cast<unsigned>(kSmsMaxTextChars));
}

// 一列排开的容器：键盘弹出时公共层把它压矮（ScreenKeyboardBindInput 的 content），最下面那条始终在键盘上面
static lv_obj_t* Column(lv_obj_t* parent, const PhoneViewArea& area, lv_coord_t pad_hor, lv_coord_t gap) {
    lv_obj_t* col = lv_obj_create(parent);
    lv_obj_remove_style_all(col);
    lv_obj_set_size(col, area.width, area.height);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(col, pad_hor, 0);
    lv_obj_set_style_pad_row(col, gap, 0);
    lv_obj_clear_flag(col, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    return col;
}

// 会话：底部直角描边栏，左边输入，右边黑色斜切「发送」
static void CreateThreadBar(lv_obj_t* parent, lv_coord_t w) {
    lv_obj_t* bar = Box(parent, w, kBarH, true);
    lv_obj_set_style_margin_left(bar, kSide, 0);
    s_ui.composer = bar;
    s_ui.input = PhoneCreateSingleLineInput(bar, LangString_SMS_INPUT_HINT, 0, kBarH - 2 * kBorder - 8);
    lv_obj_add_event_cb(s_ui.input, OpenKeyboard, LV_EVENT_CLICKED, s_ui.input);
    lv_obj_add_event_cb(bar, OpenKeyboard, LV_EVENT_CLICKED, s_ui.input);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* send = lv_obj_create(bar);
    lv_obj_remove_style_all(send);
    lv_obj_set_size(send, LV_SIZE_CONTENT, lv_pct(100));
    lv_obj_set_style_pad_left(send, (kBarH - 2 * kBorder) * 3 / 8 + 22, 0);
    lv_obj_set_style_pad_right(send, 30, 0);
    lv_obj_clear_flag(send, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(send, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(send);
    lv_obj_add_event_cb(send, DrawSendSlant, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(send, OnSendClicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* label = lv_label_create(send);
    lv_label_set_text(label, LangString_ASSISTANT_SEND);
    lv_obj_set_style_text_font(label, UiFont(UiFontRole::Emphasis), 0);
    lv_obj_set_style_text_color(label, UiColorBackground(), 0);
    lv_obj_center(label);
    lv_obj_clear_flag(label, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(send, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_update_layout(send);
    lv_obj_set_width(s_ui.input, w - 2 * kBorder - lv_obj_get_width(send) - 20);
    lv_obj_align(s_ui.input, LV_ALIGN_LEFT_MID, 16, 0);
    s_ui.send = send;
}

// 新信息：收件人 + 通讯录、撑满的内容框、斜切「取消 | 发送」
static void CreateComposeForm(const PhoneViewArea& area) {
    const lv_coord_t w = area.width - 2 * kSide;
    s_ui.root = Column(area.root, area, kSide, 8);
    lv_obj_set_style_pad_top(s_ui.root, 8, 0);
    lv_obj_t* col = s_ui.root;
    Caption(col, ZhEn("收件人", "To"), 0, 0);

    constexpr lv_coord_t kPickW = 150;
    lv_obj_t* to_row = Box(col, w, kFieldH, false);
    lv_obj_t* to_box = Box(to_row, w - kPickW - 16, kFieldH, true);
    lv_obj_add_flag(to_box, LV_OBJ_FLAG_CLICKABLE);
    s_ui.recipient_input = PhoneCreateSingleLineInput(to_box, LangString_SMS_RECIPIENT_HINT,
        w - kPickW - 16 - 2 * kBorder - 32, kFieldH - 2 * kBorder - 8);
    lv_obj_align(s_ui.recipient_input, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_add_event_cb(s_ui.recipient_input, OpenKeyboard, LV_EVENT_CLICKED, s_ui.recipient_input);
    lv_obj_add_event_cb(to_box, OpenKeyboard, LV_EVENT_CLICKED, s_ui.recipient_input);
    lv_obj_t* pick = Box(to_row, kPickW, kFieldH, true);
    lv_obj_set_x(pick, w - kPickW);
    lv_obj_add_flag(pick, LV_OBJ_FLAG_CLICKABLE);
    HapticAttachClick(pick);
    lv_obj_add_event_cb(pick, [](lv_event_t*) { ShowContactPicker(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* pick_label = lv_label_create(pick);
    lv_label_set_text(pick_label, LangString_PHONE_TAB_CONTACTS);
    lv_obj_set_style_text_font(pick_label, UiFont(UiFontRole::Caption), 0);
    lv_obj_center(pick_label);
    lv_obj_clear_flag(pick_label, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* cap_row = Box(col, w, lv_font_get_line_height(UiFont(UiFontRole::Caption)), false);
    lv_obj_set_style_margin_top(cap_row, 16, 0);
    Caption(cap_row, ZhEn("内容", "Message"), 0, 0);
    s_ui.count = Caption(cap_row, "", 0, 0);
    lv_obj_align(s_ui.count, LV_ALIGN_TOP_RIGHT, 0, 0);

    lv_obj_t* body = Box(col, w, 0, true);
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_min_height(body, kFieldH, 0);
    lv_obj_set_style_pad_hor(body, 16, 0);
    lv_obj_set_style_pad_ver(body, 14, 0);
    lv_obj_add_flag(body, LV_OBJ_FLAG_CLICKABLE);
    s_ui.composer = body;
    s_ui.input = lv_textarea_create(body);
    lv_obj_remove_style_all(s_ui.input);
    lv_obj_set_style_text_font(s_ui.input, UiFont(), 0);
    lv_obj_set_style_text_line_space(s_ui.input, 8, 0);
    lv_textarea_set_placeholder_text(s_ui.input, LangString_SMS_INPUT_HINT);
    lv_textarea_set_max_length(s_ui.input, kSmsMaxTextChars);
    lv_obj_set_size(s_ui.input, lv_pct(100), lv_pct(100));
    ScreenKeyboardPrepareInput(s_ui.input);
    lv_obj_add_event_cb(s_ui.input, OpenKeyboard, LV_EVENT_CLICKED, s_ui.input);
    lv_obj_add_event_cb(body, OpenKeyboard, LV_EVENT_CLICKED, s_ui.input);
    lv_obj_add_event_cb(s_ui.input, [](lv_event_t*) { RefreshCount(); }, LV_EVENT_VALUE_CHANGED, nullptr);
    RefreshCount();

    const char* labels[] = {LangString_COMMON_CANCEL, LangString_ASSISTANT_SEND};
    lv_obj_t* acts = ValetSlantCreate(col, w, kActsH, labels, 2, 0b10u, false, [](lv_event_t* e) {
        if (ValetSlantIndex(e) == 1) {
            OnSendClicked(e);
        } else if (!s_ui.sending) {
            CloseKeyboard();
            SmsShellShowMessages();
        }
    });
    lv_obj_set_style_margin_top(acts, 16, 0);
    s_ui.send = ValetSlantCell(acts, 1);
}

void SmsThreadViewCreate(const PhoneViewArea& area, const std::string& number) {
    s_ui = {};
    s_ui.number = number;
    if (number.empty()) {
        CreateComposeForm(area);
        return;
    }
    s_ui.root = Column(area.root, area, 0, kGap);
    auto* list = lv_obj_create(s_ui.root);
    lv_obj_remove_style_all(list);
    lv_obj_clear_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(list, area.width, 0);
    lv_obj_set_flex_grow(list, 1);
    CreateThreadBar(s_ui.root, area.width - 2 * kSide);
    lv_obj_update_layout(s_ui.root);
    s_ui.chat.Create(list, {LangString_SMS_ME, s_ui.number.c_str(), LangString_SMS_EMPTY,
                            LangString_COMMON_MEMORY_RETRY, nullptr, nullptr, true});
    lv_obj_add_event_cb(list, [](lv_event_t*) { s_ui.chat.Resize(); }, LV_EVENT_SIZE_CHANGED, nullptr);
    lv_obj_add_event_cb(list, [](lv_event_t*) {
        if (auto* input = lv_indev_active()) {
            lv_point_t point{};
            lv_indev_get_point(input, &point);
            s_ui.chat.TurnPage(point.x < LV_HOR_RES / 2 ? -1 : 1);
        }
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_flag(list, LV_OBJ_FLAG_CLICKABLE);
    PaintMessages(true);
}

void SmsThreadViewSendFinished(uint32_t sequence, bool sent) {
    if (!s_ui.sending || sequence != s_ui.send_sequence) {
        return;
    }
    SetSending(false);
    if (sent) {
        lv_textarea_set_text(s_ui.input, "");
        RefreshCount();
        if (s_ui.number.empty()) {
            SmsShellShowThread(s_ui.send_number);
        } else {
            PaintMessages(true);
        }
    }
}

void SmsThreadViewPoll() {
    if (s_ui.contact_mask) {
        CellularListViewPoll();
    }
    if (!s_ui.number.empty() && SmsStoreVersion() != s_seen_version) {
        PaintMessages(false);
    }
}

bool SmsThreadViewPage(int delta) {
    return !s_ui.number.empty() && s_ui.chat.TurnPage(delta);
}

void SmsThreadViewCloseOverlay() {
    CloseKeyboard();
    CloseContactPicker();
}

void SmsThreadViewDestroy() {
    s_picker_modal.Unbind();
    if (s_ui.contact_mask) {
        CellularListViewDestroy();
    }
    s_ui = {};
}
