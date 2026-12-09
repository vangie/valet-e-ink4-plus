#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <esp_log.h>
#include <lvgl.h>
#include "ui/apps/settings/settings_conversation_tab.h"
#include "assets/lang_config.h"
#include "assets/lang_screen.h"
#include "assistant_profiles.h"
#include "custom_chat_config.h"
#include "valet_setup/server.h"
#include "business/conversation/chat_cloud.h"
#include "business/conversation/conversation_controller.h"
#include "business/conversation/conversation_settings.h"
#include "business/muse/muse_ble.h"
#include "business/muse/muse_store.h"
#include "sysmgmt/tasks/task_executor.h"
#include "ui/apps/settings/settings_common.h"
#include "ui/home/valet_page.h"
#include "ui/apps/settings/settings_screen.h"
#include "ui/common/runtime/page_lifecycle.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/screen_keyboard.h"
#include "ui/common/widgets/ui_qrcode.h"
#include "ui/common/drawing/font/ui_fonts.h"
#include "ui/common/drawing/ui_theme.h"

static constexpr const char* TAG = "SettingsConv";

struct SettingsConversationUi {
    lv_obj_t* toggle = nullptr;
    lv_obj_t* status_lbl = nullptr;
    bool alive = false;
    bool known = false;
    bool enabled = true;
    // Valet layout
    lv_obj_t* provider_seg = nullptr;
    lv_obj_t* book_ask_seg = nullptr;
    lv_obj_t* speech_seg = nullptr;
    lv_obj_t* cloud_status = nullptr;
};

static SettingsConversationUi s_ui;
static UiPageLifecycle s_page;
static ConversationSettingsRequest s_request;
// Valet: the own assistant's speech switch is local (upstream would send it to the official server).
static std::atomic<bool> s_local_busy{false};
static std::atomic<bool> s_cloud_busy{false};
// Accessed on the LVGL thread; workers carry the generation captured at launch.
static uint32_t s_ui_generation = 0;
static lv_obj_t* s_page_obj = nullptr;   // 换云服务后整页按新的云服务重画

static bool TtsBusy() {
    return s_local_busy.load() || (s_request && !s_request->completed.load(std::memory_order_acquire));
}

static void RefreshOptions();
static const char* CloudText(const char* zh, const char* en);
static void RefreshCloudOptions();
static lv_obj_t* s_assistants = nullptr;
static void BuildAssistants(lv_obj_t* page);

static lv_timer_t* s_setup_poll = nullptr;
static std::atomic<bool> s_setup_starting{false};
static bool s_setup_visible = false;
static lv_obj_t* s_rename_sheet = nullptr;
static lv_obj_t* s_rename_keyboard = nullptr;
static lv_obj_t* s_rename_input_lbl = nullptr;
static lv_obj_t* s_rename_hint_lbl = nullptr;
static std::string s_rename_id;
static std::string s_rename_draft;
static std::atomic<bool> s_rename_saving{false};
static std::string s_remove_id;
static int s_detail = -1;             // 「管理」打开的是第几个助理（同模拟器 assistantDetail）；-1 = 列表
static void RefreshAssistantList(bool reset_scroll = false) {
    if (!s_ui.alive || !s_assistants) return;
    lv_obj_clean(s_assistants);
    BuildAssistants(s_assistants);
    if (s_page_obj && lv_obj_is_valid(s_page_obj)) {
        lv_obj_update_layout(s_page_obj);
        if (reset_scroll) {
            lv_obj_scroll_to_y(s_page_obj, 0, LV_ANIM_OFF);
        } else {
            const lv_coord_t bottom = lv_obj_get_scroll_bottom(s_page_obj);
            if (bottom < 0) {
                const lv_coord_t y = lv_obj_get_scroll_y(s_page_obj) + bottom;
                lv_obj_scroll_to_y(s_page_obj, y > 0 ? y : 0, LV_ANIM_OFF);
            }
        }
    }
}
// Entering or leaving "add assistant" changes the whole page, not just the list.
static void RebuildPage() {
    if (!s_ui.alive || !s_assistants) return;
    auto* page = lv_obj_get_parent(s_assistants);
    if (s_setup_poll) { lv_timer_delete(s_setup_poll); s_setup_poll = nullptr; }
    s_assistants = nullptr;
    lv_obj_clean(page);
    SettingsConversationTab_Build(page);
    SettingsConversationTab_OnActivated();
    lv_obj_scroll_to_y(page, 0, LV_ANIM_OFF);
}
static void CloseRenameSheet();
static void StopSetupClicked(lv_event_t*) {
    CloseRenameSheet();
    s_setup_visible = false;
    valet::CloseSetupSession();
    // The button being tapped is inside the page; rebuild after this event returns.
    lv_async_call([](void*) { RebuildPage(); }, nullptr);
}
static void StartSetup();
static void StartSetupClicked(lv_event_t*) { StartSetup(); }
static void CloseRenameSheet() {
    if (s_rename_sheet && lv_obj_is_valid(s_rename_sheet)) {
        lv_obj_delete(s_rename_sheet);
    }
    s_rename_sheet = nullptr;
    s_rename_keyboard = nullptr;
    s_rename_input_lbl = nullptr;
    s_rename_hint_lbl = nullptr;
    s_rename_id.clear();
    s_rename_draft.clear();
}
static void RefreshRenameSheet() {
    if (s_rename_input_lbl && lv_obj_is_valid(s_rename_input_lbl)) {
        lv_label_set_text(s_rename_input_lbl, s_rename_draft.c_str());
    }
}
static bool ValidateAndTrimName(std::string& name) {
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.pop_back();
    while (!name.empty() && (name.front() == ' ' || name.front() == '\t')) name.erase(0, 1);
    size_t chars = 0;
    for (unsigned char c : name) {
        if ((c & 0xC0) != 0x80) ++chars;
        if (c < 0x20 || c == 0x7F) return false;
    }
    return !name.empty() && chars <= 32;
}
static void SubmitRename() {
    if (s_rename_saving.load() || s_rename_id.empty()) return;
    std::string trimmed = s_rename_draft;
    if (!ValidateAndTrimName(trimmed)) {
        if (s_rename_hint_lbl && lv_obj_is_valid(s_rename_hint_lbl)) {
            lv_label_set_text(s_rename_hint_lbl, CloudText("名字不能为空，最多 32 个字", "Name cannot be empty, max 32 chars"));
        }
        return;
    }
    s_rename_saving.store(true);
    if (s_rename_hint_lbl && lv_obj_is_valid(s_rename_hint_lbl)) {
        lv_label_set_text(s_rename_hint_lbl, CloudText("正在保存…", "Saving..."));
    }
    const uint32_t gen = s_ui_generation;
    const std::string id = s_rename_id;
    if (!TaskExecutor::Schedule([gen, id, trimmed]() {
        auto profiles = valet::LoadAssistantProfiles();
        bool saved = false;
        for (auto& item : profiles.items) {
            if (item.id == id) {
                if (item.name == trimmed) {
                    saved = true;
                } else {
                    item.name = trimmed;
                    saved = valet::ValidProfile(item) && valet::SaveAssistantProfiles(profiles);
                }
                break;
            }
        }
        struct RenameSaveDone { uint32_t gen; bool saved; };
        auto* done = new RenameSaveDone{gen, saved};
        if (!ScreenLvAsync([](void* arg) {
            auto* res = static_cast<RenameSaveDone*>(arg);
            const uint32_t done_gen = res->gen;
            const bool done_saved = res->saved;
            delete res;
            s_rename_saving.store(false);
            if (s_ui_generation != done_gen || !s_ui.alive) return;
            if (done_saved) {
                CloseRenameSheet();
                RefreshAssistantList();
            } else if (s_rename_hint_lbl && lv_obj_is_valid(s_rename_hint_lbl)) {
                lv_label_set_text(s_rename_hint_lbl, CloudText("保存失败，请重试", "Save failed, try again"));
            }
        }, done)) {
            delete done;
            s_rename_saving.store(false);
        }
    }, TaskDomain::Storage)) {
        s_rename_saving.store(false);
    }
}
static void OpenRenameSheet(const std::string& id, const std::string& current_name) {
    if (!s_assistants || !lv_obj_is_valid(s_assistants)) return;
    lv_obj_t* scr = lv_obj_get_screen(s_assistants);
    if (!scr) return;
    CloseRenameSheet();
    s_rename_id = id;
    s_rename_draft = current_name;

    auto* mask = lv_obj_create(scr);
    s_rename_sheet = mask;
    lv_obj_remove_style_all(mask);
    lv_obj_set_size(mask, lv_pct(100), lv_pct(100));
    ScreenApplyPopupDots(mask);
    lv_obj_add_flag(mask, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(mask, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(mask, [](lv_event_t*) {
        s_rename_sheet = nullptr;
        s_rename_keyboard = nullptr;
        s_rename_input_lbl = nullptr;
        s_rename_hint_lbl = nullptr;
    }, LV_EVENT_DELETE, nullptr);

    auto* kb_box = lv_obj_create(mask);
    lv_obj_remove_style_all(kb_box);
    lv_obj_set_size(kb_box, lv_pct(100), UiSx(260) + UiSy(54) + UiSx(7) + 20);
    lv_obj_align(kb_box, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(kb_box, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(kb_box, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(kb_box, 24, 0);
    lv_obj_set_style_pad_bottom(kb_box, 12, 0);
    lv_obj_set_flex_flow(kb_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(kb_box, LV_OBJ_FLAG_SCROLLABLE);

    s_rename_keyboard = ScreenKeyboardCreate(kb_box, [](ScreenKeyboardEvent event, const char* text, void* ctx) {
        auto* box = static_cast<lv_obj_t*>(ctx);
        switch (event) {
            case ScreenKeyboardEvent::kInsert:
                if (text && s_rename_draft.size() + std::strlen(text) < 128) s_rename_draft += text;
                break;
            case ScreenKeyboardEvent::kBackspace:
                while (!s_rename_draft.empty()) {
                    const unsigned char c = static_cast<unsigned char>(s_rename_draft.back());
                    s_rename_draft.pop_back();
                    if ((c & 0xC0) != 0x80) break;
                }
                break;
            case ScreenKeyboardEvent::kClear:
                s_rename_draft.clear();
                break;
            case ScreenKeyboardEvent::kConfirm:
                lv_async_call([](void*) { SubmitRename(); }, nullptr);
                return;
            case ScreenKeyboardEvent::kLayout:
                if (box && lv_obj_is_valid(box)) {
                    const bool bar = s_rename_keyboard && ScreenKeyboardHasCandidateBar(s_rename_keyboard);
                    lv_obj_set_height(box, UiSx(260) + 20 + (bar ? (UiSy(54) + UiSx(7)) : 0));
                    lv_obj_align(box, LV_ALIGN_BOTTOM_MID, 0, 0);
                }
                return;
        }
        if (s_rename_keyboard && lv_obj_is_valid(s_rename_keyboard)) {
            ScreenKeyboardSetContextText(s_rename_keyboard, s_rename_draft.c_str());
        }
        RefreshRenameSheet();
    }, kb_box);
    if (s_rename_keyboard) {
        lv_obj_set_height(s_rename_keyboard, 0);
        lv_obj_set_flex_grow(s_rename_keyboard, 1);
        ScreenKeyboardEnableChinese(s_rename_keyboard, std::strcmp(LangCode, "zh-CN") == 0);
        ScreenKeyboardSetContextText(s_rename_keyboard, s_rename_draft.c_str());
        const bool bar = ScreenKeyboardHasCandidateBar(s_rename_keyboard);
        lv_obj_set_height(kb_box, UiSx(260) + 20 + (bar ? (UiSy(54) + UiSx(7)) : 0));
        lv_obj_align(kb_box, LV_ALIGN_BOTTOM_MID, 0, 0);
    }

    auto* card = lv_obj_create(mask);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, LV_HOR_RES - UiSx(48), LV_SIZE_CONTENT);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, ScreenStatusBarHeight() + UiSy(32));
    lv_obj_set_style_bg_color(card, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 3, 0);
    lv_obj_set_style_border_color(card, UiColorForeground(), 0);
    lv_obj_set_style_radius(card, UiSx(14), 0);
    lv_obj_set_style_pad_all(card, UiSx(20), 0);
    lv_obj_set_style_pad_row(card, UiSy(12), 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    const auto* strong = fontpack_lv_font_get(30, 4);
    if (!strong) strong = UiFont();
    const auto* small = fontpack_lv_font_get(25, 2);
    if (!small) small = UiFont();

    auto* title = lv_label_create(card);
    lv_label_set_text(title, CloudText("给助理改名", "Rename assistant"));
    lv_obj_set_style_text_font(title, strong, 0);
    lv_obj_set_style_text_color(title, UiColorForeground(), 0);

    auto* input_box = lv_obj_create(card);
    lv_obj_remove_style_all(input_box);
    lv_obj_set_size(input_box, lv_pct(100), UiSy(64));
    lv_obj_set_style_border_width(input_box, 3, 0);
    lv_obj_set_style_border_color(input_box, UiColorForeground(), 0);
    lv_obj_set_style_radius(input_box, UiSx(10), 0);
    lv_obj_set_style_pad_hor(input_box, UiSx(14), 0);
    lv_obj_set_style_pad_column(input_box, UiSx(2), 0);
    lv_obj_set_flex_flow(input_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(input_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(input_box, LV_OBJ_FLAG_SCROLLABLE);

    s_rename_input_lbl = lv_label_create(input_box);
    lv_obj_set_width(s_rename_input_lbl, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(s_rename_input_lbl, LV_HOR_RES - UiSx(48 + 40 + 28 + 16), 0);
    lv_label_set_long_mode(s_rename_input_lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(s_rename_input_lbl, UiFont(), 0);
    lv_obj_set_style_text_color(s_rename_input_lbl, UiColorForeground(), 0);
    lv_obj_clear_flag(s_rename_input_lbl, LV_OBJ_FLAG_CLICKABLE);

    static const lv_point_precise_t cursor_points[] = {
        {0, 0}, {UiSx(8), 0}, {UiSx(4), 0}, {UiSx(4), UiSy(38)}, {0, UiSy(38)}, {UiSx(8), UiSy(38)}};
    auto* cursor = lv_line_create(input_box);
    lv_line_set_points(cursor, cursor_points, 6);
    lv_obj_set_style_line_width(cursor, UiSx(2), 0);
    lv_obj_set_style_line_color(cursor, UiColorForeground(), 0);
    lv_obj_clear_flag(cursor, LV_OBJ_FLAG_CLICKABLE);

    s_rename_hint_lbl = lv_label_create(card);
    lv_obj_set_width(s_rename_hint_lbl, lv_pct(100));
    lv_label_set_long_mode(s_rename_hint_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_rename_hint_lbl, small, 0);
    lv_obj_set_style_text_color(s_rename_hint_lbl, UiColorForeground(), 0);
    lv_label_set_text(s_rename_hint_lbl, CloudText("最多 32 个字 · 点确定保存", "Max 32 chars · tap Confirm to save"));

    auto* btn_row = lv_obj_create(card);
    lv_obj_remove_style_all(btn_row);
    lv_obj_set_size(btn_row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(btn_row, UiSx(12), 0);
    lv_obj_clear_flag(btn_row, LV_OBJ_FLAG_SCROLLABLE);

    auto* cancel_btn = SettingsValetButton(btn_row, CloudText("取消", "Cancel"), [](lv_event_t*) {
        lv_async_call([](void*) { CloseRenameSheet(); }, nullptr);
    });
    lv_obj_set_flex_grow(cancel_btn, 1);
    auto* save_btn = SettingsValetButton(btn_row, CloudText("保存", "Save"), [](lv_event_t*) {
        SubmitRename();
    }, 0, true);
    lv_obj_set_flex_grow(save_btn, 1);

    RefreshRenameSheet();
}
static void StartRenameClicked(lv_event_t* event) {
    const auto profiles = valet::LoadAssistantProfiles();
    const auto index = static_cast<size_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (index >= profiles.items.size()) return;
    OpenRenameSheet(profiles.items[index].id, profiles.items[index].name);
}
static void StartSetup() {
    if (s_setup_starting) return;
    s_setup_visible = true;
    s_setup_starting = true;
    // 进入「添加助理」会整页重建，页面代数随之变化，所以这里不能用代数判断页面还在不在：
    // 只看页面是否还开着、是否仍在添加流程里（离开页面时 Reset 会清掉 s_setup_visible）。
    if (!TaskExecutor::Schedule([]() {
        valet::StartSetupServer();
        if (!ScreenLvAsync([](void*) {
            s_setup_starting = false;
            if (s_ui.alive && s_setup_visible) RefreshAssistantList();
            else valet::CloseSetupSession();
        }, nullptr)) { s_setup_starting = false; valet::CloseSetupSession(); }
    }, TaskDomain::Network)) s_setup_starting = false;
    lv_async_call([](void*) { RebuildPage(); }, nullptr);
}
static void OpenWifi(lv_event_t*) { ScreenNavigateTo(SettingsScreen::CreateNetwork); }
static void AskRemove(lv_event_t* event) {
    const auto profiles = valet::LoadAssistantProfiles();
    const auto index = static_cast<size_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (index >= profiles.items.size()) return;
    s_remove_id = profiles.items[index].id;
    // 点的按钮就在要重画的列表里：等这次点击处理完再重画
    lv_async_call([](void*) { RefreshAssistantList(); }, nullptr);
}
static void CancelRemove(lv_event_t*) {
    s_remove_id.clear();
    lv_async_call([](void*) { RefreshAssistantList(); }, nullptr);
}
static void ApplyProfileChange(lv_event_t* event) {
    if (s_cloud_busy.exchange(true)) return;
    auto profiles = valet::LoadAssistantProfiles();
    const intptr_t action = reinterpret_cast<intptr_t>(lv_event_get_user_data(event));
    const auto index = static_cast<size_t>(action >= 0 ? action : -action - 1);
    if (index >= profiles.items.size()) { s_cloud_busy.store(false); return; }
    const auto id = profiles.items[index].id;

    s_remove_id.clear();
    if (action < 0) s_detail = -1;
    const uint32_t generation = s_ui_generation;
    RefreshCloudOptions();
    if (!TaskExecutor::Schedule([id, action, generation]() {
        auto latest = valet::LoadAssistantProfiles();
        bool changed = action >= 0 ? latest.Select(id) : latest.Remove(id);
        bool ok = changed && valet::SaveAssistantProfiles(latest);
        if (ok && action >= 0 && ChatCloudSavedProvider() != ChatCloudProvider::Custom) {
            ok = ChatCloudSaveProvider(ChatCloudProvider::Custom) &&
                 ConversationController::GetInstance().SwitchToSavedProvider();
        } else if (ok && action >= 0 && ChatCloudSavedProvider() == ChatCloudProvider::Custom) {
            (void)ConversationController::GetInstance().SwitchToSavedProvider();
        } else if (ok && action < 0 && latest.items.empty() && ChatCloudSavedProvider() == ChatCloudProvider::Custom) {
            (void)ChatCloudSaveProvider(kChatCloudDefaultProvider);
            (void)ConversationController::GetInstance().SwitchToSavedProvider();
        }
        s_cloud_busy.store(false);
        struct Result { bool ok; bool need_rebuild; bool reset_scroll; uint32_t generation; };
        auto* result = new Result{ok, action < 0 && latest.items.empty(), action < 0, generation};
        if (!ScreenLvAsync([](void* context) {
            auto* result = static_cast<Result*>(context);
            if (s_ui.alive && s_ui_generation == result->generation) {
                if (result->ok) {
                    if (result->need_rebuild) {
                        RebuildPage();
                    } else if (s_assistants) {
                        RefreshAssistantList(result->reset_scroll);
                    }
                }
                RefreshCloudOptions();
                ScreenShowToast(result->ok ? CloudText("已切换", "Switched")
                                           : CloudText("保存失败，请重试", "Could not save. Try again."));
            }
            delete result;
        }, result)) delete result;
    }, TaskDomain::Voice)) {
        s_cloud_busy.store(false);
        RefreshCloudOptions();
    }
}
// 点的按钮就在要重画的列表里：等这次点击处理完再重画
static void RefreshAssistantListLater(bool reset_scroll = false) {
    lv_async_call(reset_scroll ? [](void*) { RefreshAssistantList(true); }
                               : [](void*) { RefreshAssistantList(false); },
                  nullptr);
}
// 列表里每张卡底下一排斜切：使用（在用的是「✓ 正在使用」，点不了）/ 管理
static void OnCardAction(lv_event_t* event) {
    if (ValetSlantIndex(event) == 0) {
        ApplyProfileChange(event);
        return;
    }
    s_detail = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    RefreshAssistantListLater(true);
}
static void CloseDetail(lv_event_t*) {
    s_detail = -1;
    s_remove_id.clear();
    RefreshAssistantListLater(true);
}
static lv_obj_t* AssistantText(lv_obj_t* parent, const char* text, const lv_font_t* font) {
    auto* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_line_space(label, 6, 0);
    return label;
}
static const char* AssistantBackend(const valet::AssistantProfile& profile) {
    return custom_chat::BackendLabel(profile.connection.backend);
}
static bool AssistantPaired(const valet::AssistantProfile& profile) {
    return profile.connection.backend == custom_chat::Backend::Muse
        ? valet::muse::IsPaired()
        : !profile.device_token.empty();
}
static void StartMusePairClicked(lv_event_t*) {
    TaskExecutor::Schedule([] { (void)valet::muse::OpenPairing(); }, TaskDomain::Network);
}
static void StartMusePairFromSetupClicked(lv_event_t*) {
    s_setup_visible = false;
    valet::CloseSetupSession();
    TaskExecutor::Schedule([] { (void)valet::muse::OpenPairing(); }, TaskDomain::Network);
    lv_async_call([](void*) { RebuildPage(); }, nullptr);
}
static void SwitchToOfficialClicked(lv_event_t*) {
    if (ChatCloudSavedProvider() != ChatCloudProvider::Custom || s_cloud_busy.exchange(true)) return;
    ++s_ui_generation;
    if (!TaskExecutor::Schedule([]() {
        const bool ok = ChatCloudSaveProvider(kChatCloudDefaultProvider) &&
                        ConversationController::GetInstance().SwitchToSavedProvider();
        auto* result = new bool(ok);
        if (!ScreenLvAsync([](void* context) {
            const bool ok = *static_cast<bool*>(context);
            delete static_cast<bool*>(context);
            s_cloud_busy.store(false);
            if (s_ui.alive && s_page_obj && lv_obj_is_valid(s_page_obj)) {
                RebuildPage();
            }
            ScreenShowToast(ok ? CloudText("已切换", "Switched")
                               : CloudText("保存失败，请重试", "Could not save. Try again."));
        }, result)) {
            delete result;
            s_cloud_busy.store(false);
        }
    }, TaskDomain::Voice)) {
        s_cloud_busy.store(false);
    }
}
static void OnBookAskClicked(lv_event_t* event) {
    const auto choice = static_cast<ChatCloudBookAsk>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    if (choice == ChatCloudBookAskChoice()) return;
    if (!TaskExecutor::Schedule([choice]() {
        (void)ChatCloudSaveBookAsk(choice);
        ScreenLvAsync([](void*) {
            if (s_ui.alive && s_ui.book_ask_seg && lv_obj_is_valid(s_ui.book_ask_seg)) {
                SettingsValetSelect(s_ui.book_ask_seg, static_cast<int>(ChatCloudBookAskChoice()));
            }
        }, nullptr);
    }, TaskDomain::Storage)) {}
}
static void ConfirmMusePairClicked(lv_event_t*) {
    (void)valet::muse::ConfirmPairing();
}
static void CloseMusePairClicked(lv_event_t*) {
    TaskExecutor::Schedule([] { valet::muse::ClosePairing(); }, TaskDomain::Network);
}
// 「管理」：一个助理一页（同模拟器）。在用的不显示「使用这个助理」；移除先问一句。
static bool BuildAssistantDetail(lv_obj_t* page, const valet::AssistantProfiles& profiles,
                                 const lv_font_t* small, const lv_font_t* strong) {
    const auto i = static_cast<size_t>(s_detail);
    if (i >= profiles.items.size()) {
        s_detail = -1;
        return false;
    }
    const auto& profile = profiles.items[i];
    const bool current = profile.id == profiles.active_id;
    const bool paired = AssistantPaired(profile);
    if (s_remove_id == profile.id) {
        AssistantText(page, CloudText("移除助理？", "Remove assistant?"), strong);
        char line[160];
        std::snprintf(line, sizeof(line), "%s · %s", profile.name.c_str(), AssistantBackend(profile));
        AssistantText(page, line, small);
        AssistantText(page, CloudText("只删这台设备上存的连接。", "Only the copy on this device is removed."), small);
        SettingsValetButton(page, CloudText("确认移除", "Remove"), ApplyProfileChange, -static_cast<intptr_t>(i) - 1, true);
        SettingsValetButton(page, CloudText("取消", "Cancel"), CancelRemove);
        return true;
    }
    SettingsValetButton(page, CloudText("返回助理列表", "Back to assistants"), CloseDetail);
    AssistantText(page, profile.name.c_str(), strong);
    char line[160];
    std::snprintf(line, sizeof(line), "%s · %s", AssistantBackend(profile),
                  current ? CloudText("当前使用", "In use") : CloudText("已保存", "Saved"));
    AssistantText(page, line, small);
    const bool supports_call = custom_chat::BackendSupportsCall(profile.connection.backend);
    AssistantText(page, !paired
                        ? (profile.connection.backend == custom_chat::Backend::Muse
                               ? CloudText("请在 Muse App 里完成蓝牙配对，并在设备端确认绑定。", "Pair via Bluetooth in the Muse App and confirm on device.")
                               : CloudText("添加时设备会马上去连助理；助理那边要求批准的话，请在十分钟内批准。", "The device connects as soon as you add an assistant. If it asks for approval, approve within ten minutes."))
                        : !supports_call
                              ? CloudText("能提问，带上正在读的页（不支持通话）。", "Ask and share the page you read (no Call).")
                              : profile.live
                                    ? CloudText("能提问、通话，带上正在读的页。", "Ask, call, and share the page you read.")
                                    : CloudText("能提问；通话还没配好。", "Ask works; calls are not set up yet."),
                  small);
    if (!profile.connection.url.empty()) {
        AssistantText(page, profile.connection.url.c_str(), small);
    }
    if (!current || ChatCloudSavedProvider() != ChatCloudProvider::Custom) {
        SettingsValetButton(page, CloudText("使用这个助理", "Use this assistant"), ApplyProfileChange, static_cast<intptr_t>(i), true);
    }
    if (profile.connection.backend == custom_chat::Backend::Muse) {
        SettingsValetButton(page, CloudText("蓝牙配对 / 重新配对", "Bluetooth pairing"), StartMusePairClicked);
    }
    SettingsValetButton(page, CloudText("改名", "Rename"), StartRenameClicked, static_cast<intptr_t>(i));
    SettingsValetButton(page, CloudText("移除此助理", "Remove assistant"), AskRemove, static_cast<intptr_t>(i));
    return true;
}
static void BuildAssistants(lv_obj_t* page) {
    if (s_setup_visible) {
        const auto setup = valet::GetSetupStatus();
        auto* title = lv_label_create(page);
        lv_label_set_text(title, CloudText("在手机或电脑上添加助理", "Add on a phone or computer"));
        auto* hint = lv_label_create(page);
        lv_obj_set_width(hint, lv_pct(100));
        lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
        const bool opening = s_setup_starting || setup.starting;
        lv_label_set_text(hint, opening ? CloudText("正在连 Wi-Fi 并打开配置页，要十来秒…", "Connecting Wi-Fi and opening setup…") : setup.note.c_str());
        if (setup.running) {
            auto* qr = UiCreateQrCode(page, UiSx(170));
            lv_qrcode_update(qr, setup.url.data(), setup.url.size());
            auto* address = lv_label_create(page);
            const auto hash = setup.url.find('#');
            const auto public_url = setup.url.substr(0, hash);
            lv_label_set_text(address, public_url.c_str());
            auto* code = lv_label_create(page);
            lv_obj_set_width(code, lv_pct(100));
            lv_label_set_long_mode(code, LV_LABEL_LONG_WRAP);
            lv_label_set_text_fmt(code, "%s %s", CloudText("手动打开后输入访问码：", "Access code for manual entry:"), setup.url.substr(hash + 1).c_str());
            auto* steps = lv_label_create(page);
            lv_obj_set_width(steps, lv_pct(100));
            lv_label_set_long_mode(steps, LV_LABEL_LONG_WRAP);
            lv_label_set_text(steps, CloudText("同一 Wi-Fi → 复制提示给助理 → 粘贴回复保存。二维码十分钟有效。",
                                               "Same Wi-Fi → send prompt → paste reply and save. QR expires in 10 minutes."));
        } else if (!opening) {
            SettingsCreateSelectableOption(page, CloudText("去网络设置", "Network settings"), OpenWifi, 0);
            SettingsCreateSelectableOption(page, CloudText("再试一次", "Try again"), StartSetupClicked, 0);
        }
        if (valet::muse::HasSdkToken()) {
            bool has_muse = false;
            for (const auto& p : valet::LoadAssistantProfiles().items) {
                if (p.connection.backend == custom_chat::Backend::Muse) { has_muse = true; break; }
            }
            if (!has_muse) {
                SettingsValetButton(page, CloudText("改用 Muse 蓝牙配对添加", "Pair Muse via Bluetooth"), StartMusePairFromSetupClicked);
            }
        }
        SettingsCreateSelectableOption(page, CloudText("返回", "Back"), StopSetupClicked, 0);
        return;
    }
    const auto profiles = valet::LoadAssistantProfiles();
    const auto* small = fontpack_lv_font_get(25, 2);
    if (!small) small = fontpack_lv_font_ui();
    const auto* strong = fontpack_lv_font_get(30, 4);
    if (!strong) strong = fontpack_lv_font_ui();
    if (s_detail >= 0 && BuildAssistantDetail(page, profiles, small, strong)) return;
    const auto muse_state = valet::muse::GetPairState();
    if (muse_state != valet::muse::PairState::kOff) {
        using PS = valet::muse::PairState;
        AssistantText(page, CloudText("Muse 蓝牙配对", "Muse BLE Pairing"), strong);
        char hint[160];
        if (muse_state == PS::kWaiting) {
            std::snprintf(hint, sizeof(hint),
                          CloudText("请在手机 Muse App 中添加设备：%s", "Add device in Muse App: %s"),
                          valet::muse::GetPairDeviceName());
        } else if (muse_state == PS::kConfirm) {
            std::snprintf(hint, sizeof(hint), "%s",
                          CloudText("手机发起了配对请求，请点击下方「确认绑定」", "Confirm pairing request from phone"));
        } else if (muse_state == PS::kSaving) {
            std::snprintf(hint, sizeof(hint), "%s", CloudText("正在保存 Muse 凭据…", "Saving Muse credentials…"));
        } else if (muse_state == PS::kDone) {
            std::snprintf(hint, sizeof(hint), "%s", CloudText("Muse 配对完成，已设为当前助理", "Muse paired and activated"));
        } else {
            std::snprintf(hint, sizeof(hint), "%s", CloudText("配对失败，请确认已写入 mgst_ SDK Token", "Pairing failed; check mgst_ token"));
        }
        AssistantText(page, hint, small);
        if (muse_state == PS::kConfirm) {
            SettingsValetButton(page, CloudText("确认绑定", "Confirm"), ConfirmMusePairClicked, 0, true);
        }
        SettingsValetButton(page, muse_state == PS::kDone ? CloudText("完成", "Done") : CloudText("关闭配对", "Close"),
                            CloseMusePairClicked);
        return;
    }
    const bool official_active = ChatCloudSavedProvider() != ChatCloudProvider::Custom;
    auto build_official_card = [&](bool empty_mode) {
        auto* card = lv_obj_create(page);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card, lv_pct(100), 116);
        lv_obj_set_style_border_width(card, 3, 0);
        lv_obj_set_style_border_color(card, UiColorForeground(), 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE);
        if (official_active) {
            auto* bar = lv_obj_create(card);
            lv_obj_remove_style_all(bar);
            lv_obj_set_size(bar, 9, lv_pct(100));
            lv_obj_set_style_bg_color(bar, UiColorForeground(), 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
            lv_obj_clear_flag(bar, LV_OBJ_FLAG_CLICKABLE);
        }
        const int left = official_active ? 30 : 22;
        const int slant_w = 132;
        const int card_w = 617;
        const char* cells[1] = {official_active ? CloudText("✓ 在用", "✓ In use") : CloudText("使用", "Use")};
        auto* row = ValetSlantCreate(card, slant_w, 50, cells, 1, official_active ? 0b1 : 0, false,
                                     official_active ? nullptr : SwitchToOfficialClicked, nullptr);
        lv_obj_set_pos(row, card_w - slant_w - 18, 16);
        if (official_active) lv_obj_clear_flag(ValetSlantCell(row, 0), LV_OBJ_FLAG_CLICKABLE);

        auto* name = lv_label_create(card);
        lv_label_set_text(name, CloudText("百问", "Baiwen"));
        lv_obj_set_style_text_font(name, strong, 0);
        lv_obj_set_width(name, card_w - left - slant_w - 32);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(name, left, 22);

        auto* sub = lv_label_create(card);
        lv_label_set_text(sub, empty_mode ? CloudText("官方订阅 · 仅提问 · 当前使用", "Official plan · Ask only · In use")
                                          : CloudText("官方订阅 · 仅提问", "Official plan · Ask only"));
        lv_obj_set_style_text_font(sub, small, 0);
        lv_obj_set_width(sub, card_w - left - 20);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(sub, left, 74);
    };

    if (profiles.items.empty()) {
        AssistantText(page, CloudText("添加自建助理", "Add custom assistant"), strong);
        AssistantText(page, CloudText("还没有自建助理。扫码添加 OpenClaw / Hermes，或通过蓝牙配对添加 Muse。",
                                      "No custom assistant yet. Scan to add OpenClaw / Hermes, or pair Muse via Bluetooth."),
                      small);
        SettingsValetButton(page, CloudText("+ 扫码添加 OpenClaw / Hermes", "+ Scan to add OpenClaw / Hermes"), StartSetupClicked, 0, true);
        if (valet::muse::HasSdkToken()) {
            SettingsValetButton(page, CloudText("通过 Muse 蓝牙配对添加", "Pair Muse via Bluetooth"), StartMusePairClicked);
        }
        SettingsValetGap(page, 12);
        AssistantText(page, CloudText("可用助理 · 1", "Assistants · 1"), strong);
        build_official_card(true);
        return;
    }

    // Heading: flat count (official + custom), and compact "+ Add" on the right.
    auto* head = lv_obj_create(page);
    lv_obj_remove_style_all(head);
    lv_obj_set_size(head, lv_pct(100), 68);
    lv_obj_clear_flag(head, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(head, LV_OBJ_FLAG_CLICKABLE);
    auto* title = lv_label_create(head);
    lv_label_set_text_fmt(title, "%s · %u", CloudText("我的助理", "My assistants"),
                          static_cast<unsigned>(1 + profiles.items.size()));
    lv_obj_set_style_text_font(title, strong, 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);
    if (profiles.items.size() < valet::kMaxAssistants) {
        auto* add = SettingsValetButton(head, CloudText("+ 添加", "+ Add"), StartSetupClicked);
        // The default button is 78 px tall; this row is 68 px and clips children, which ate the top and bottom borders.
        lv_obj_set_size(add, 160, 52);
        lv_obj_align(add, LV_ALIGN_RIGHT_MID, 0, 0);
    }

    build_official_card(false);

    for (size_t i = 0; i < profiles.items.size(); ++i) {
        const auto& profile = profiles.items[i];
        const bool current = !official_active && profile.id == profiles.active_id;
        auto* card = lv_obj_create(page);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card, lv_pct(100), 116);
        lv_obj_set_style_border_width(card, 3, 0);
        lv_obj_set_style_border_color(card, UiColorForeground(), 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE);
        if (current) {
            auto* bar = lv_obj_create(card);
            lv_obj_remove_style_all(bar);
            lv_obj_set_size(bar, 9, lv_pct(100));
            lv_obj_set_style_bg_color(bar, UiColorForeground(), 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
            lv_obj_clear_flag(bar, LV_OBJ_FLAG_CLICKABLE);
        }
        const int left = current ? 30 : 22;
        const int slant_w = 248;
        const int card_w = 617;
        const char* cells[2] = {current ? CloudText("✓ 在用", "✓ In use") : CloudText("使用", "Use"),
                                CloudText("配置", "Configure")};
        auto* row = ValetSlantCreate(card, slant_w, 50, cells, 2, current ? 0b01 : 0, false, OnCardAction,
                                     reinterpret_cast<void*>(static_cast<intptr_t>(i)));
        lv_obj_set_pos(row, card_w - slant_w - 18, 16);
        if (current) lv_obj_clear_flag(ValetSlantCell(row, 0), LV_OBJ_FLAG_CLICKABLE);

        auto* name = lv_label_create(card);
        lv_label_set_text(name, profile.name.c_str());
        lv_obj_set_style_text_font(name, strong, 0);
        lv_obj_set_width(name, card_w - left - slant_w - 32);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(name, left, 22);

        auto* state = lv_label_create(card);
        const bool paired = AssistantPaired(profile);
        const bool supports_call = custom_chat::BackendSupportsCall(profile.connection.backend);
        const char* cap = !paired ? CloudText("还没连上", "not connected yet")
                        : !supports_call ? CloudText("仅提问", "Ask only")
                        : profile.live ? CloudText("提问 · 通话", "Ask · Call")
                                       : CloudText("通话未验证", "call not verified");
        lv_label_set_text_fmt(state, "%s · %s", AssistantBackend(profile), cap);
        lv_obj_set_style_text_font(state, small, 0);
        lv_obj_set_width(state, card_w - left - 20);
        lv_label_set_long_mode(state, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(state, left, 74);
    }
}

static void SetStatus(const char* text) {
    if (s_ui.status_lbl != nullptr) {
        lv_label_set_text(s_ui.status_lbl, text != nullptr ? text : "");
        if (text != nullptr && text[0] != '\0') {
            lv_obj_clear_flag(s_ui.status_lbl, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_ui.status_lbl, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void RefreshCloudOptions() {
    const auto saved = ChatCloudSavedProvider();
    if (s_ui.provider_seg) SettingsValetSelect(s_ui.provider_seg, saved == ChatCloudProvider::Custom ? 1 : 0);
    if (s_ui.cloud_status) {
        lv_label_set_text(s_ui.cloud_status, s_cloud_busy.load()
            ? CloudText("正在保存…", "Saving...")
            : saved != ChatCloudActiveProvider()
            ? CloudText("正在切换…", "Switching...")
            : CloudText("正在进行的对话会结束。", "A conversation in progress ends."));
    }
}

static void RefreshOptions() {
    RefreshCloudOptions();
    if (s_ui.book_ask_seg) SettingsValetSelect(s_ui.book_ask_seg, static_cast<int>(ChatCloudBookAskChoice()));
    if (s_ui.speech_seg) SettingsValetSelect(s_ui.speech_seg, !s_ui.known ? -1 : s_ui.enabled ? 0 : 1);
    if (s_ui.toggle) {
        lv_obj_set_state(s_ui.toggle, LV_STATE_CHECKED, s_ui.known && s_ui.enabled);
        lv_obj_set_state(s_ui.toggle, LV_STATE_DISABLED, TtsBusy() || !s_ui.known);
    }
}

static void PollConversationSettings() {
    if (!s_request || !s_request->completed.load(std::memory_order_acquire)) {
        return;
    }
    auto result = std::move(s_request);
    if (result->ok) {
        s_ui.known = true;
        s_ui.enabled = result->enabled;
        SetStatus("");
    } else {
        SetStatus(result->error[0] ? result->error : LangString_SETTINGS_CONV_REQUEST_FAIL);
    }
    RefreshOptions();
}

// Valet's own assistant: the switch is kept on the device and written for every service, so muting holds
// across selection questions, the dictionary and a change of service.
static void SaveLocalSpeech(bool enabled) {
    s_local_busy.store(true);
    RefreshOptions();
    const uint32_t generation = s_ui_generation;
    if (!TaskExecutor::Schedule([enabled, generation]() {
        const bool ok = ConversationController::GetInstance().SetLocalTtsEnabled(enabled);
        struct Result { bool ok; uint32_t generation; };
        auto* result = new Result{ok, generation};
        if (!ScreenLvAsync([](void* context) {
            auto* result = static_cast<Result*>(context);
            s_local_busy.store(false);
            if (s_ui.alive && result->generation == s_ui_generation) {
                s_ui.known = true;
                s_ui.enabled = ChatCloudLocalTtsEnabled();
                SetStatus(result->ok ? "" : LangString_SETTINGS_SCREEN_MARGIN_SAVE_FAILED);
                RefreshOptions();
            }
            delete result;
        }, result)) {
            delete result;
            s_local_busy.store(false);
        }
    }, TaskDomain::Voice)) {
        s_local_busy.store(false);
        SetStatus(LangString_SETTINGS_CONV_BUSY);
        RefreshOptions();
    }
}

static void OnOptionClicked(lv_event_t* event) {
    if (TtsBusy() || s_cloud_busy.load()) {
        return;
    }
    // The Valet segments carry 1 (speak) / 0 (text only); the toggle carries its checked state.
    const bool enabled = s_ui.speech_seg ? reinterpret_cast<intptr_t>(lv_event_get_user_data(event)) != 0
                                         : lv_obj_has_state(lv_event_get_current_target_obj(event), LV_STATE_CHECKED);
    if (s_ui.known && s_ui.enabled == enabled) {
        return;
    }
    SetStatus(enabled ? LangString_SETTINGS_CONV_ENABLING : LangString_SETTINGS_CONV_DISABLING);
    if (ChatCloudIsCustom()) {
        SaveLocalSpeech(enabled);
        return;
    }
    s_request = ConversationSettingsSaveTts(enabled);
    if (!s_request) {
        SetStatus(LangString_SETTINGS_CONV_BUSY);
    }
    RefreshOptions();
}

static std::string ProviderName(ChatCloudProvider provider) {
    switch (provider) {
        case ChatCloudProvider::Custom: return CloudText("自建", "Custom");
        case ChatCloudProvider::Xiaozhi: return CloudText("小智", "Xiaozhi");
        case ChatCloudProvider::Yunxin: return CloudText("网易", "NetEase");
        default: return CloudText("百问", "Baiwen");
    }
}

void SettingsConversationTab_Build(lv_obj_t* page) {
    ++s_ui_generation;
    s_ui = {};
    s_ui.alive = true;
    s_page_obj = page;
    s_page.Bind(page, {PollConversationSettings, nullptr, SettingsConversationTab_Reset, 100}, true);
    lv_obj_set_style_pad_row(page, 0, 0);
    // 显示保存的选择：在书里提问时正在用的可能临时是另一个（见 阅读与字库 → 书里提问）
    const bool custom = ChatCloudSavedProvider() == ChatCloudProvider::Custom;
    const auto profiles = valet::LoadAssistantProfiles();
    const bool focused = s_setup_visible || s_detail >= 0 || valet::muse::GetPairState() != valet::muse::PairState::kOff;

    s_assistants = lv_obj_create(page);
    lv_obj_remove_style_all(s_assistants);
    lv_obj_set_width(s_assistants, lv_pct(100));
    lv_obj_set_height(s_assistants, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_assistants, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_assistants, 14, 0);
    lv_obj_clear_flag(s_assistants, LV_OBJ_FLAG_SCROLLABLE);
    BuildAssistants(s_assistants);
    if (s_setup_poll) lv_timer_delete(s_setup_poll);   // a rebuild of the page replaces the old poll
    s_setup_poll = lv_timer_create([](lv_timer_t*) {
        if (!s_ui.alive) return;
        static uint8_t last_muse = 0;
        const uint8_t cur_muse = static_cast<uint8_t>(valet::muse::GetPairState());
        if (cur_muse != last_muse) {
            last_muse = cur_muse;
            RebuildPage();
            return;
        }
        if (!s_setup_visible || s_setup_starting) return;
        static std::string last;
        const auto setup = valet::GetSetupStatus();
        const auto key = setup.note + (setup.running ? "1" : "0") + (setup.starting ? "s" : "");
        if (key != last) { last = key; RefreshAssistantList(); }
        if (!setup.running && !setup.starting && !setup.url.empty()) valet::CloseSetupSession();
    }, 1000, nullptr);

    if (ChatCloudUsesXiaozhiProtocol() || custom) {
        s_ui.known = true;
        s_ui.enabled = ChatCloudLocalTtsEnabled();
    }
    if (focused || profiles.items.empty()) {
        RefreshOptions();
        return;
    }

    SettingsValetGap(page, 18);
    SettingsValetLabel(page, CloudText("书里提问（选字 / 问这一页）", "In books"));
    const std::string official = ProviderName(kChatCloudDefaultProvider);
    const char* const book_opts[] = {CloudText("跟上面一样", "Follow"), official.c_str(), CloudText("自建", "Custom")};
    static const intptr_t kBookAsk[] = {static_cast<intptr_t>(ChatCloudBookAsk::Follow),
                                        static_cast<intptr_t>(ChatCloudBookAsk::Official),
                                        static_cast<intptr_t>(ChatCloudBookAsk::Custom)};
    s_ui.book_ask_seg = SettingsValetSegments(page, book_opts, 3, OnBookAskClicked, kBookAsk);

    SettingsValetGap(page, 18);
    SettingsValetLabel(page, CloudText("助手回答时", "When the assistant answers"));
    const char* const speech[] = {CloudText("念出来", "Speak"), CloudText("只看字", "Text only")};
    static const intptr_t kSpeech[] = {1, 0};
    s_ui.speech_seg = SettingsValetSegments(page, speech, 2, OnOptionClicked, kSpeech);
    s_ui.status_lbl = SettingsValetNote(page, "");
    lv_obj_add_flag(s_ui.status_lbl, LV_OBJ_FLAG_HIDDEN);
    RefreshOptions();
}

void SettingsConversationTab_Reset() {
    s_page.Unbind();
    s_request.reset();
    CloseRenameSheet();
    s_setup_visible = false;
    s_remove_id.clear();
    s_detail = -1;
    valet::CloseSetupSession();
    if (s_setup_poll) { lv_timer_delete(s_setup_poll); s_setup_poll = nullptr; }
    s_assistants = nullptr;
    s_page_obj = nullptr;
    // 仅拆 UI；在途的保存由各自的结果回调收尾（按代数丢弃）
    ++s_ui_generation;
    s_ui = {};
}

void SettingsConversationTab_OnActivated() {
    if (!s_ui.alive || s_local_busy.load()) {
        return;
    }
    RefreshCloudOptions();
    if (ChatCloudUsesXiaozhiProtocol() || ChatCloudIsCustom()) {
        s_ui.known = true;
        s_ui.enabled = ChatCloudLocalTtsEnabled();
        SetStatus("");
        RefreshOptions();
        return;
    }
    s_request = ConversationSettingsCurrent();
    if (!s_request) {
        s_request = ConversationSettingsQueryTts();
    }
    SetStatus(s_request ? LangString_SETTINGS_CONV_CONNECTING : LangString_SETTINGS_CONV_BUSY);
    RefreshOptions();
}

static const char* CloudText(const char* zh, const char* en) {
    return std::strcmp(LangCode, "zh-CN") == 0 ? zh : en;
}
