#include <cstring>
#include <esp_log.h>
#include <lvgl.h>
#include "infra/storage/valet_nvs.h"
#include "ui/apps/settings/settings_test/settings_test_tab.h"
#include "assets/lang_config.h"
#include "assets/lang_screen.h"
#include "boards/common/storage/sd_access.h"
#include "ui/apps/settings/settings_test/settings_test_battery_screen.h"
#include "ui/apps/settings/settings_test/settings_test_display_screen.h"
#include "ui/apps/settings/settings_test/settings_test_margin_screen.h"
#include "ui/apps/settings/settings_test/settings_test_screens.h"
#include "ui/apps/settings/settings_test/settings_test_touch_screen.h"
#include "sysmgmt/power/policy/power_policy.h"
#include "sysmgmt/system_control.h"
#include "sysmgmt/storage/user_config.h"
#include "sysmgmt/tasks/task_executor.h"
#include "ui/apps/settings/settings_common.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/widgets/storage_error_text.h"

static constexpr const char* TAG = "SettingsTestTab";
static bool s_resetting = false;
static ScreenUiCompletion s_reset_completion;

static void RestoreDefaults(unsigned generation) {
    if (s_resetting) {
        return;
    }
    s_resetting = true;
    s_reset_completion.apply = [](ScreenUiCompletion*) {
        s_resetting = false;
        ScreenShowToast(LangString_SETTINGS_FACTORY_RESET_FAILED);
    };
    ScreenShowToast(LangString_SETTINGS_FACTORY_RESETTING);
    if (!TaskExecutor::Schedule([generation] {
            // Valet: also clear assistants, Muse pairing, proxy and the rest of the Valet partition.
            // ValetNvsRequestScrub first (its flag sits outside every namespace the reset clears): the next
            // start rewrites the shared partition so the erased values are really gone from the chip.
            if (ValetNvsRequestScrub() == ESP_OK && UserConfigRestoreDefaults(generation) && ValetNvsErase() == ESP_OK &&
                SystemRequestReboot()) {
                return;
            }
            ScreenCompleteWork(&s_reset_completion);
        }, TaskDomain::Storage)) {
        ESP_LOGE(TAG, "operation=reset stage=submit result=rejected");
        s_resetting = false;
        ScreenShowToast(LangString_SETTINGS_FACTORY_RESET_FAILED);
    }
}

static void OnFactoryResetClicked(lv_event_t* event) {
    if (s_resetting) {
        return;
    }
    const auto generation = SdAccessMountGeneration();
    const auto status = SdAccessStatus();
    if (status.code == StorageErrorCode::Busy || status.code == StorageErrorCode::UsbOwned) {
        ScreenShowToast(StorageErrorText(status));
        return;
    }
    const char* question = status ? LangString_SETTINGS_FACTORY_RESET_NO_CARD
                                  : LangString_SETTINGS_FACTORY_RESET_QUESTION;
    ScreenDialogAction actions[] = {
        {LangString_COMMON_CONFIRM, [generation] { RestoreDefaults(generation); }},
        {LangString_COMMON_CANCEL, {}}
    };
    if (!ScreenShowChoiceDialog(lv_obj_get_screen(lv_event_get_target_obj(event)), question, actions, 2)) {
        ESP_LOGE(TAG, "operation=reset stage=dialog result=unavailable");
    }
}

static void OnAutoTestClicked(lv_event_t* /*e*/) {
    ESP_LOGI(TAG, "open auto test screen");
    ScreenNavigateTo(SettingsTestAutoScreen::Create);
}

static void OnTouchTestClicked(lv_event_t* /*e*/) {
    ESP_LOGI(TAG, "open touch test screen");
    ScreenNavigateTo(SettingsTestTouchScreen::Create);
}

static void OnBatteryTestClicked(lv_event_t* /*e*/) {
    ESP_LOGI(TAG, "open battery test screen");
    ScreenNavigateTo(SettingsTestBatteryScreen::Create);
}

static void OnAgingTestClicked(lv_event_t* /*e*/) {
    ESP_LOGI(TAG, "open aging test screen");
    ScreenNavigateTo(SettingsTestAgingScreen::Create);
}

void SettingsTestTab_BuildValet(lv_obj_t* page) {
    const bool zh = std::strcmp(LangCurrent(), "zh-CN") == 0;
    SettingsValetLabel(page, zh ? "测试" : "Tests");
    auto* tests = SettingsValetPairs(page);
    struct Entry { const char* name; lv_event_cb_t open; };
    const Entry entries[] = {
        {LangString_SETTINGS_TEST_AUTO, OnAutoTestClicked},
        {LangString_SETTINGS_TEST_TOUCH, OnTouchTestClicked},
        {LangString_SETTINGS_TEST_BATTERY, OnBatteryTestClicked},
        {LangString_SETTINGS_TEST_AGING, OnAgingTestClicked},
        {LangString_SETTINGS_TEST_DISPLAY, [](lv_event_t*) { ScreenNavigateTo(SettingsTestDisplayScreen::Create); }},
        {LangString_SETTINGS_TEST_MARGIN, [](lv_event_t*) { ScreenNavigateTo(SettingsTestMarginScreen::Create); }},
    };
    for (const auto& entry : entries) SettingsValetHalf(SettingsValetButton(tests, entry.name, entry.open));
    SettingsValetGap(page, 30);
    SettingsValetLabel(page, zh ? "设备操作" : "Device");
    auto* actions = SettingsValetPairs(page);
    SettingsValetHalf(SettingsValetButton(actions, LangString_SETTINGS_TEST_POWER_OFF,
        [](lv_event_t*) { PowerPolicy::GetInstance().RequestPowerOff(); }));
    SettingsValetHalf(SettingsValetButton(actions, LangString_COMMON_RESTART,
        [](lv_event_t*) {
            if (!SystemRequestReboot()) {
                ESP_LOGE(TAG, "test page reboot request failed");
            }
        }));
    // 恢复出厂（同官方测试页那一行，走同一套清理 + 清空 Valet 分区）：整行宽，确认后才清
    SettingsValetGap(page, 30);
    SettingsValetLabel(page, zh ? "恢复出厂" : "Factory reset");
    SettingsValetButton(page, LangString_SETTINGS_FACTORY_RESET, OnFactoryResetClicked);
    // 这一页不滚动：说明只放一行，细节在确认框里
    SettingsValetNote(page, zh ? "清掉账号、配对和个人记录，书和壁纸留着。"
                              : "Clears accounts, pairings and personal data; books stay.");
    SettingsValetGap(page);
}

void SettingsTestTab_Build(lv_obj_t* page) {
    auto* tests = SettingsCreateSection(page, LangString_SETTINGS_TEST_MODES);
    auto* group = SettingsCreateListGroup(tests);
    SettingsCreateListRow(group, LangString_SETTINGS_TEST_AUTO, "", OnAutoTestClicked);
    SettingsCreateListRow(group, LangString_SETTINGS_TEST_TOUCH, "", OnTouchTestClicked);
    SettingsCreateListRow(group, LangString_SETTINGS_TEST_BATTERY, "", OnBatteryTestClicked);
    SettingsCreateListRow(group, LangString_SETTINGS_TEST_AGING, "", OnAgingTestClicked);
    SettingsCreateListRow(group, LangString_SETTINGS_TEST_DISPLAY, "",
                          [](lv_event_t*) { ScreenNavigateTo(SettingsTestDisplayScreen::Create); });
    SettingsCreateListRow(group, LangString_SETTINGS_TEST_MARGIN, "",
                          [](lv_event_t*) { ScreenNavigateTo(SettingsTestMarginScreen::Create); });
    auto* operations = SettingsCreateSection(page, LangString_SETTINGS_SYSTEM_ACTIONS);
    auto* actions = SettingsCreateListGroup(operations);
    SettingsCreateListRow(actions, LangString_SETTINGS_TEST_POWER_OFF, "",
                          [](lv_event_t*) { PowerPolicy::GetInstance().RequestPowerOff(); });
    SettingsCreateListRow(actions, LangString_COMMON_RESTART, "", [](lv_event_t*) {
        if (!SystemRequestReboot()) {
            ESP_LOGE(TAG, "test page reboot request failed");
        }
    });
    SettingsCreateListRow(actions, LangString_SETTINGS_FACTORY_RESET, "", OnFactoryResetClicked);
}
