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
static bool s_setup_rename = false;   // 配置页是为了改名打开的（设备键盘打不了中文，名字在手机或电脑上改）
static std::string s_remove_id;
static int s_detail = -1;             // 「管理」打开的是第几个助理（同模拟器 assistantDetail）；-1 = 列表
static void RefreshAssistantList() {
    if (!s_ui.alive || !s_assistants) return;
    lv_obj_clean(s_assistants);
    BuildAssistants(s_assistants);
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
static void StopSetupClicked(lv_event_t*) {
    s_setup_visible = false;
    valet::CloseSetupSession();
    // The button being tapped is inside the page; rebuild after this event returns.
    lv_async_call([](void*) { RebuildPage(); }, nullptr);
}
static void StartSetup(bool rename);
static void StartSetupClicked(lv_event_t*) { StartSetup(false); }
static void StartRenameClicked(lv_event_t*) { StartSetup(true); }
static void StartSetup(bool rename) {
    if (s_setup_starting) return;
    s_setup_rename = rename;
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
        const bool changed = action >= 0 ? latest.Select(id) : latest.Remove(id);
        const bool ok = changed && valet::SaveAssistantProfiles(latest);
        s_cloud_busy.store(false);
        struct Result { bool ok; uint32_t generation; };
        auto* result = new Result{ok, generation};
        if (!ScreenLvAsync([](void* context) {
            auto* result = static_cast<Result*>(context);
            if (s_ui.alive && s_ui_generation == result->generation) {
                if (result->ok && s_assistants) {
                    lv_obj_clean(s_assistants);
                    BuildAssistants(s_assistants);
                }
                RefreshCloudOptions();
                if (s_ui.cloud_status) lv_label_set_text(s_ui.cloud_status, result->ok
                    ? CloudText("已保存。重新进入对话后使用所选助理。", "Saved. Reopen the conversation to use this assistant.")
                    : CloudText("保存失败，请重试", "Could not save. Try again."));
            }
            delete result;
        }, result)) delete result;
    }, TaskDomain::Storage)) {
        s_cloud_busy.store(false);
        RefreshCloudOptions();
    }
}
// 点的按钮就在要重画的列表里：等这次点击处理完再重画
static void RefreshAssistantListLater() {
    lv_async_call([](void*) { RefreshAssistantList(); }, nullptr);
}
// 列表里每张卡底下一排斜切：使用（在用的是「✓ 正在使用」，点不了）/ 管理
static void OnCardAction(lv_event_t* event) {
    if (ValetSlantIndex(event) == 0) {
        ApplyProfileChange(event);
        return;
    }
    s_detail = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(event)));
    RefreshAssistantListLater();
}
static void CloseDetail(lv_event_t*) {
    s_detail = -1;
    s_remove_id.clear();
    RefreshAssistantListLater();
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
    // 没连上时用列表底下那句（同一段字，不另占空间）
    AssistantText(page, !paired ? CloudText("添加时设备会马上去连助理；助理那边要求批准的话，请在十分钟内批准。", "The device connects as soon as you add an assistant. If it asks for approval, approve within ten minutes.")
                        : profile.live ? CloudText("能提问、通话，带上正在读的页。", "Ask, call, and share the page you read.")
                                       : CloudText("能提问；通话还没配好。", "Ask works; calls are not set up yet."),
                  small);
    AssistantText(page, profile.connection.url.c_str(), small);
    if (!current) SettingsValetButton(page, CloudText("使用这个助理", "Use this assistant"), ApplyProfileChange, static_cast<intptr_t>(i), true);
    SettingsValetButton(page, CloudText("改名", "Rename"), StartRenameClicked);
    SettingsValetButton(page, CloudText("移除此助理", "Remove assistant"), AskRemove, static_cast<intptr_t>(i));
    return true;
}
static void BuildAssistants(lv_obj_t* page) {
    if (s_setup_visible) {
        const auto setup = valet::GetSetupStatus();
        auto* title = lv_label_create(page);
        lv_label_set_text(title, s_setup_rename ? CloudText("在手机或电脑上改名", "Rename on a phone or computer")
                                                : CloudText("在手机或电脑上添加助理", "Add on a phone or computer"));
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
            lv_label_set_text(steps, s_setup_rename
                ? CloudText("同一 Wi-Fi 扫码打开 → 在「已保存的助理」里点「改名」。二维码十分钟有效。", "Same Wi-Fi, scan → in Saved assistants choose Rename. QR expires in 10 minutes.")
                : CloudText("同一 Wi-Fi → 复制提示给助理 → 粘贴回复保存。二维码十分钟有效。", "Same Wi-Fi → send prompt → paste reply and save. QR expires in 10 minutes."));
        } else if (!opening) {
            SettingsCreateSelectableOption(page, CloudText("去网络设置", "Network settings"), OpenWifi, 0);
            SettingsCreateSelectableOption(page, CloudText("再试一次", "Try again"), StartSetupClicked, 0);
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
    // Heading: how many, and the way to add one.
    auto* head = lv_obj_create(page);
    lv_obj_remove_style_all(head);
    lv_obj_set_size(head, lv_pct(100), 78);
    lv_obj_clear_flag(head, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(head, LV_OBJ_FLAG_CLICKABLE);
    auto* title = lv_label_create(head);
    lv_label_set_text_fmt(title, "%s · %u", CloudText("我的助理", "My assistants"), static_cast<unsigned>(profiles.items.size()));
    lv_obj_set_style_text_font(title, strong, 0);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);
    if (profiles.items.size() < valet::kMaxAssistants) {
        auto* add = SettingsValetButton(head, CloudText("+ 添加助理", "+ Add"), StartSetupClicked);
        lv_obj_set_width(add, 210);
        lv_obj_align(add, LV_ALIGN_RIGHT_MID, 0, 0);
    }
    auto* tip = lv_label_create(page);
    lv_obj_set_width(tip, lv_pct(100));
    lv_label_set_long_mode(tip, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(tip, small, 0);
    lv_obj_set_style_text_line_space(tip, 6, 0);
    lv_label_set_text(tip, profiles.items.empty()
        ? CloudText("还没有助理。点「添加助理」，用手机或电脑连。", "No assistants yet. Add one using your phone or computer.")
        : CloudText("点「使用」切换。提问和通话都会用选中的助理，各自的对话记录分开保存。", "Choose Use to switch. Ask and Call both use the selected assistant; histories stay separate."));
    for (size_t i = 0; i < profiles.items.size(); ++i) {
        const auto& profile = profiles.items[i];
        const bool current = profile.id == profiles.active_id;
        auto* card = lv_obj_create(page);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card, lv_pct(100), 238);
        lv_obj_set_style_border_width(card, 3, 0);
        lv_obj_set_style_border_color(card, lv_color_black(), 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE);
        if (current) {
            // The one in use carries a thick bar on its left edge.
            auto* bar = lv_obj_create(card);
            lv_obj_remove_style_all(bar);
            lv_obj_set_size(bar, 9, lv_pct(100));
            lv_obj_set_style_bg_color(bar, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
            lv_obj_clear_flag(bar, LV_OBJ_FLAG_CLICKABLE);
        }
        const int left = current ? 36 : 27;
        auto* name = lv_label_create(card);
        lv_label_set_text(name, profile.name.c_str());
        lv_obj_set_style_text_font(name, strong, 0);
        lv_obj_set_width(name, 540);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_pos(name, left, 26);
        auto* state = lv_label_create(card);
        // Capabilities are recorded by a real handshake; say so when the call was not verified.
        // 有长期凭据才算连上过；没有就是还在等批准，或配对码已经过期。
        const bool paired = AssistantPaired(profile);
        lv_label_set_text_fmt(state, "%s · %s%s", AssistantBackend(profile),
            current ? CloudText("当前使用", "In use") : CloudText("已保存", "Saved"),
            !paired ? CloudText(" · 还没连上", " · not connected yet")
                    : profile.live ? "" : CloudText(" · 通话未验证", " · call not verified"));
        lv_obj_set_style_text_font(state, small, 0);
        lv_obj_set_pos(state, left, 80);
        // 一排斜切两格（同模拟器）：在用的「✓ 正在使用」填黑 / 管理；别的「使用」/ 管理
        const char* cells[2] = {current ? CloudText("✓ 正在使用", "✓ In use") : CloudText("使用", "Use"),
                                CloudText("管理", "Manage")};
        auto* row = ValetSlantCreate(card, 617 - 6 - left - 27, 76, cells, 2, current ? 0b01 : 0, false, OnCardAction,
                                     reinterpret_cast<void*>(static_cast<intptr_t>(i)));
        lv_obj_set_pos(row, left, 132);
        if (current) lv_obj_clear_flag(ValetSlantCell(row, 0), LV_OBJ_FLAG_CLICKABLE);
    }
    if (!profiles.items.empty()) {
        auto* note = lv_label_create(page);
        lv_label_set_text(note, CloudText("添加时设备会马上去连助理；助理那边要求批准的话，请在十分钟内批准。", "The device connects as soon as you add an assistant. If it asks for approval, approve within ten minutes."));
        lv_obj_set_width(note, lv_pct(100));
        lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(note, small, 0);
        lv_obj_set_style_text_line_space(note, 6, 0);
    }
    if (valet::muse::HasSdkToken()) {
        SettingsValetButton(page, CloudText("Muse 蓝牙配对", "Muse BLE Pairing"), StartMusePairClicked);
    }
}

static const char* CloudText(const char* zh, const char* en) {
    return std::strcmp(LangCode, "zh-CN") == 0 ? zh : en;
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
            : CloudText("换一个马上生效，不用重启。正在进行的对话会结束。", "Takes effect at once, no restart. A conversation in progress ends."));
    }
}

// 谁来回答：保存、拆旧通道、换新云服务都在语音任务上做（内部 RAM 栈，写 NVS 安全；与对话会话串行）。不重启。
static void OnCloudClicked(lv_event_t* e) {
    const auto provider = static_cast<ChatCloudProvider>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (provider == ChatCloudSavedProvider() || s_cloud_busy.exchange(true)) {
        return;
    }
    ++s_ui_generation;
    ESP_LOGI(TAG, "operation=switch_provider provider=%d", static_cast<int>(provider));
    RefreshCloudOptions();
    if (!TaskExecutor::Schedule([provider]() {
        const bool ok = ChatCloudSaveProvider(provider) && ConversationController::GetInstance().SwitchToSavedProvider();
        auto* result = new bool(ok);
        if (!ScreenLvAsync([](void* context) {
            const bool ok = *static_cast<bool*>(context);
            delete static_cast<bool*>(context);
            s_cloud_busy.store(false);
            if (s_ui.alive && s_page_obj && lv_obj_is_valid(s_page_obj)) {
                // 官方和自建这一页的内容不同：整页重画
                lv_obj_clean(s_page_obj);
                SettingsConversationTab_Build(s_page_obj);
                SettingsConversationTab_OnActivated();
            }
            ScreenShowToast(ok ? CloudText("已切换，不用重启", "Switched, no restart")
                               : CloudText("保存失败，请重试", "Could not save. Try again."));
        }, result)) {
            delete result;
            s_cloud_busy.store(false);
        }
    }, TaskDomain::Voice)) {
        s_cloud_busy.store(false);
        RefreshCloudOptions();
    }
}

static void RefreshOptions() {
    RefreshCloudOptions();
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
    // While an assistant is being added the page does that one thing.
    const bool adding = custom && s_setup_visible;

    // Who is answering right now.
    if (!adding) {
        const auto profiles = valet::LoadAssistantProfiles();
        const auto* active = profiles.Active();
        std::string title = ProviderName(ChatCloudSavedProvider()), detail;
        bool ok = true;
        if (!custom) detail = CloudText("官方订阅，正在用", "Official plan, in use");
        else if (active) {
            title = active->name + " · " + custom_chat::BackendLabel(active->connection.backend);
            ok = AssistantPaired(*active);
            detail = ok ? CloudText("已连接过，正在用", "Connected, in use")
                        : CloudText("还没连上。请在助理那边批准这台设备，或重新添加", "Not connected yet. Approve this device, or add it again");
        } else { detail = CloudText("还没有助理", "No assistant yet"); ok = false; }
        SettingsValetCard(page, title.c_str(), detail.c_str(), ok);
        SettingsValetGap(page, 30);
        // 谁来回答 = 这一版的官方云服务（百问 / 网易）+ 自建；没有小智。
        SettingsValetLabel(page, CloudText("谁来回答", "Who answers"));
        const std::string official = ProviderName(kChatCloudDefaultProvider);
        const char* const names[] = {official.c_str(), CloudText("自建", "Custom")};
        static const intptr_t kValues[] = {static_cast<intptr_t>(kChatCloudDefaultProvider),
                                           static_cast<intptr_t>(ChatCloudProvider::Custom)};
        s_ui.provider_seg = SettingsValetSegments(page, names, 2, OnCloudClicked, kValues);
        s_ui.cloud_status = SettingsValetNote(page, "");
        if (!custom) {
            const std::string plan = official + CloudText("用的是随机送的订阅。只有按住说话，没有通话。",
                                                         " uses the bundled plan: hold to talk, no calls.");
            // Its own paragraph: the line above is about switching, this one about the current service.
            lv_obj_set_style_margin_top(SettingsValetNote(page, plan.c_str()), 14, 0);
        }
        // 书里提问单独设了：说一声，免得在书里发现不是同一个助理；点进去改
        if (ChatCloudBookAskChoice() != ChatCloudBookAsk::Follow) {
            const std::string book = std::string(CloudText("书里提问另外设了：", "In books you use: ")) +
                ProviderName(ChatCloudBookProvider());
            SettingsValetGap(page, 14);
            SettingsValetRow(page, book.c_str(), CloudText("选字和问这一页走它 · 去阅读与字库改", "Selection and page questions · change in Reading"),
                             [](lv_event_t*) { lv_async_call([](void*) { SettingsScreen_OpenReading(); }, nullptr); }, 0, true);
        }
        SettingsValetGap(page, 30);
    } else {
        s_ui.cloud_status = SettingsValetNote(page, "");
        lv_obj_add_flag(s_ui.cloud_status, LV_OBJ_FLAG_HIDDEN);
    }
    RefreshCloudOptions();

    if (custom) {
        s_assistants = lv_obj_create(page);
        lv_obj_remove_style_all(s_assistants);
        lv_obj_set_width(s_assistants, lv_pct(100));
        lv_obj_set_height(s_assistants, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(s_assistants, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(s_assistants, 20, 0);
        lv_obj_clear_flag(s_assistants, LV_OBJ_FLAG_SCROLLABLE);
        BuildAssistants(s_assistants);
        if (s_setup_poll) lv_timer_delete(s_setup_poll);   // a rebuild of the page replaces the old poll
        s_setup_poll = lv_timer_create([](lv_timer_t*) {
            if (!s_ui.alive) return;
            static uint8_t last_muse = 0;
            const uint8_t cur_muse = static_cast<uint8_t>(valet::muse::GetPairState());
            if (cur_muse != last_muse) {
                last_muse = cur_muse;
                RefreshAssistantList();
            }
            if (!s_setup_visible || s_setup_starting) return;
            static std::string last;
            const auto setup = valet::GetSetupStatus();
            const auto key = setup.note + (setup.running ? "1" : "0") + (setup.starting ? "s" : "");
            if (key != last) { last = key; RefreshAssistantList(); }
            // 只在配置页开过又过期时收尾；还在启动（叫醒 Wi-Fi、开服务）时不能关，
            // 否则服务刚起来就被这里关掉。
            if (!setup.running && !setup.starting && !setup.url.empty()) valet::CloseSetupSession();
        }, 1000, nullptr);
        if (!adding) SettingsValetGap(page, 30);
    }
    // Local switch (NetEase / Xiaozhi protocol, own assistant): known at once; the official server is asked.
    if (ChatCloudUsesXiaozhiProtocol() || custom) {
        s_ui.known = true;
        s_ui.enabled = ChatCloudLocalTtsEnabled();
    }
    if (adding) { RefreshOptions(); return; }

    // Whether replies are spoken. For the official service this is a server-side preference
    // (ConversationSettingsQueryTts / SaveTts); for the others it is kept on the device, for all services.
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
