#include <cstdio>
#include <cstring>
#include <esp_log.h>
#include <lvgl.h>
#include "assets/lang_screen.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/apps/standby/standby_classic_todos.h"
#include "assets/lang_config.h"
#include "business/checklist/checklist_cache.h"
#include "ui/apps/standby/standby_classic_priv.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/apps/standby/standby_screen.h"
#include "ui/application_ui.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"

void StandbyClassic_OnTodoItemClicked(lv_event_t* /*e*/) {
    ESP_LOGI(TAG, "todo item -> task screen");
    if (!ScreenLvAsyncUrgent(StandbyClassic_OpenChecklistScreenAsync)) {
        ESP_LOGW(TAG, "operation=open_task stage=enqueue result=full");
        ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
    }
}

void StandbyClassic_OpenChecklistScreenAsync(void* /*arg*/) {
    UiOpenApp(UiAppId::Checklist);
}

void StandbyClassic_SetTodoHint(const char* text) {
    if (!StandbyClassic_alive || StandbyClassic_State().todo_host == nullptr) {
        return;
    }
    lv_obj_clean(StandbyClassic_State().todo_host);
    lv_obj_t* hint = lv_label_create(StandbyClassic_State().todo_host);
    lv_label_set_text(hint, text != nullptr ? text : "");
    lv_obj_set_style_text_font(hint, StandbyClassic_TodoFont(), 0);
    lv_obj_set_style_text_color(hint, UiColorForeground(), 0);
    lv_obj_set_width(hint, LV_HOR_RES - 2 * 33);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_clear_flag(hint, LV_OBJ_FLAG_CLICKABLE);
}

void StandbyClassic_RebuildTodoList() {
    if (!StandbyClassic_alive || StandbyClassic_State().todo_host == nullptr) {
        return;
    }
    lv_obj_clean(StandbyClassic_State().todo_host);
    // Valet 待机页：每条前面一个空心方框，一行一条，最多三条；没有就一行「没有待办」
    const lv_font_t* font = StandbyClassic_TodoFont();
    const lv_coord_t width = LV_HOR_RES - 2 * 36;
    const bool zh = std::strcmp(LangCurrent(), "zh-CN") == 0;
    if (StandbyClassic_todos.empty()) {
        lv_obj_t* empty = lv_label_create(StandbyClassic_State().todo_host);
        lv_label_set_text(empty, zh ? "没有待办" : "Nothing to do");
        lv_obj_set_style_text_font(empty, font, 0);
        lv_obj_set_style_text_color(empty, UiColorForeground(), 0);
        lv_obj_clear_flag(empty, LV_OBJ_FLAG_CLICKABLE);
        return;
    }
    const int n = static_cast<int>(StandbyClassic_todos.size()) < kMaxTodos ? static_cast<int>(StandbyClassic_todos.size())
                                                                            : kMaxTodos;
    for (int i = 0; i < n; ++i) {
        const TodoItem& item = StandbyClassic_todos[static_cast<size_t>(i)];
        lv_obj_t* row = lv_obj_create(StandbyClassic_State().todo_host);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, width, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_ver(row, 6, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 18, 0);
        lv_obj_clear_flag(row, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
        lv_obj_t* box = lv_obj_create(row);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, 22, 22);
        lv_obj_set_style_border_color(box, UiColorForeground(), 0);
        lv_obj_set_style_border_width(box, 3, 0);
        lv_obj_clear_flag(box, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
        lv_obj_t* name = lv_label_create(row);
        lv_label_set_text(name, item.title);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_width(name, width - 22 - 18);
        lv_obj_set_style_text_font(name, font, 0);
        lv_obj_set_style_text_color(name, UiColorForeground(), 0);
        lv_obj_clear_flag(name, LV_OBJ_FLAG_CLICKABLE);
    }
}

void StandbyClassic_OnHomeBtnClicked(lv_event_t* /*e*/) {
    ESP_LOGI(TAG, "home btn -> home");
    if (!ScreenLvAsyncUrgent(
            [](void*) {
                if (StandbyClassic_alive && StandbyClassic_as_overlay) {
                    StandbyPresentation::Dismiss();
                    return;
                }
                ESP_LOGI(TAG, "return home");
                ScreenGoHome();
            },
            nullptr)) {
        ESP_LOGW(TAG, "operation=home stage=enqueue result=full");
        ScreenShowToast(LangString_COMMON_MEMORY_RETRY);
    }
}

void StandbyClassic_FormatTodoPlanMeta(char* out, size_t out_sz, const TodoItem& item) {
    if (out == nullptr || out_sz == 0) {
        return;
    }
    char time_buf[8] = {};
    if (item.plan_time[0] != '\0') {
        std::snprintf(time_buf, sizeof(time_buf), "%.5s", item.plan_time);
    }
    if (item.plan_date[0] != '\0' && time_buf[0] != '\0') {
        std::snprintf(out, out_sz, "%s %s", item.plan_date, time_buf);
    } else if (item.plan_date[0] != '\0') {
        std::snprintf(out, out_sz, "%s", item.plan_date);
    } else if (time_buf[0] != '\0') {
        std::snprintf(out, out_sz, "%s", time_buf);
    } else {
        out[0] = '\0';
    }
}

void StandbyClassic_ApplyTodosFromCache() {
    StandbyClassic_todos.clear();
    if (!checklist_cache_ready()) {
        StandbyClassic_SetTodoHint(LangString_STANDBY_NO_TODO_CACHE);
        return;
    }
    checklist_cache_item_t buf[kMaxTodos];
    const size_t n = checklist_cache_copy_pending(buf, kMaxTodos);
    for (size_t i = 0; i < n; ++i) {
        TodoItem item;
        strlcpy(item.title, buf[i].title, sizeof(item.title));
        strlcpy(item.status, buf[i].status, sizeof(item.status));
        strlcpy(item.plan_date, buf[i].plan_date, sizeof(item.plan_date));
        strlcpy(item.plan_time, buf[i].plan_time, sizeof(item.plan_time));
        StandbyClassic_todos.push_back(item);
    }
    StandbyClassic_RebuildTodoList();
}
