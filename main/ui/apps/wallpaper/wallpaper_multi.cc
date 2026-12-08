#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <new>
#include <string>
#include <esp_log.h>
#include <esp_timer.h>
#include <lvgl.h>
#include "business/wallpaper/wallpaper_kind.h"
#include "assets/lang_wallpaper.h"
#include "ui/apps/wallpaper/wallpaper_multi.h"
#include "assets/lang_config.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/apps/wallpaper/preview/wallpaper_preview.h"
#include "ui/apps/wallpaper/wallpaper_list.h"
#include "ui/apps/wallpaper/wallpaper_screen_priv.h"
#include "ui/apps/wallpaper/wallpaper_ui_helpers.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/common/widgets/screen_common.h"
#include "ui/common/runtime/screen_common_nav.h"
#include "ui/home/valet_page.h"

lv_obj_t* FindWpCell(int index) {
    if (Wallpaper_State().ui.list_host == nullptr || !lv_obj_is_valid(Wallpaper_State().ui.list_host)) {
        return nullptr;
    }
    const uint32_t n = lv_obj_get_child_count(Wallpaper_State().ui.list_host);
    for (uint32_t i = 0; i < n; ++i) {
        lv_obj_t* slot = lv_obj_get_child(Wallpaper_State().ui.list_host, i);
        if (slot != nullptr && static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(slot))) == index) {
            return lv_obj_get_child(slot, 0);  // 封面框
        }
    }
    return nullptr;
}

lv_obj_t* FindWpCheckBox(lv_obj_t* cell) {
    if (cell == nullptr) {
        return nullptr;
    }
    const uint32_t n = lv_obj_get_child_count(cell);
    for (uint32_t i = 0; i < n; ++i) {
        lv_obj_t* c = lv_obj_get_child(cell, i);
        if (c != nullptr && lv_obj_get_width(c) == kWpCheckSize && lv_obj_get_height(c) == kWpCheckSize) {
            return c;
        }
    }
    return nullptr;
}

void PatchWpRowCheckMark(int index) {
    if (!Wallpaper_State().list.multi) {
        return;
    }
    lv_obj_t* check = FindWpCheckBox(FindWpCell(index));
    if (check == nullptr) {
        RequestWallpaperListRebuild();
        return;
    }
    lv_obj_clean(check);
    if (!WpItemSelected(index)) {
        return;
    }
    lv_obj_t* mark = lv_label_create(check);
    lv_label_set_text(mark, "√");
    lv_obj_set_style_text_font(mark, Wallpaper_UiFont(), 0);
    lv_obj_set_style_text_color(mark, UiColorForeground(), 0);
    lv_obj_center(mark);
    lv_obj_clear_flag(mark, LV_OBJ_FLAG_CLICKABLE);
}

static void ApplyBatchDeleteResult(const WallpaperResult& result) {
    if (!Wallpaper_RequestCurrent()) {
        return;
    }
    if (result.failed) {
        ScreenShowToast(LangString_WALLPAPER_DELETE_FAIL);
    }
    DetachRasterUsers();
    RefreshActiveName();
    CollectWallpapers();
    Wallpaper_ClampListPage();
    ExitWpMultiMode(false);
    RebuildListPage();
}

int WpSelectedCount() {
    return static_cast<int>(Wallpaper_State().list.selected.size());
}

bool WpItemSelected(int idx) {
    const auto& list = Wallpaper_State().list;
    if (idx < 0 || idx >= static_cast<int>(list.files.size())) {
        return false;
    }
    return std::find(list.selected.begin(), list.selected.end(), list.files[idx].name) != list.selected.end();
}

void ToggleWpItemSelected(int idx) try {
    auto& list = Wallpaper_State().list;
    if (list.loading || idx < 0 || idx >= static_cast<int>(list.files.size())) {
        return;
    }
    const auto found = std::find(list.selected.begin(), list.selected.end(), list.files[idx].name);
    if (found == list.selected.end()) {
        list.selected.emplace_back(list.files[idx].name);
    } else {
        list.selected.erase(found);
    }
} catch (const std::bad_alloc&) {
    ESP_LOGW(TAG, "wallpaper selection allocation failed; selection unchanged");
}

// 页脚：平时是统一页脚（页码 · ‹ 上一层），多选时换成「取消 · 全选 · 移除」；页头小字跟着变
void RefreshWpFooterMode() {
    auto& ui = Wallpaper_State().ui;
    const bool list = Wallpaper_State().mode == UiMode::kList;
    const bool multi = list && Wallpaper_State().list.multi;
    if (ui.multi_bar != nullptr) {
        if (multi) lv_obj_clear_flag(ui.multi_bar, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(ui.multi_bar, LV_OBJ_FLAG_HIDDEN);
    }
    if (ui.page_foot != nullptr) {
        if (multi) lv_obj_add_flag(ui.page_foot, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_clear_flag(ui.page_foot, LV_OBJ_FLAG_HIDDEN);
    }
    if (ui.page_lbl != nullptr) {
        if (list) lv_obj_clear_flag(ui.page_lbl, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(ui.page_lbl, LV_OBJ_FLAG_HIDDEN);
    }
    if (ui.page_foot != nullptr) {
        // 预览里返回的是壁纸网格；网格里返回上一屏
        ValetPageFootSetBack(ValetPageFootBackLabel(ui.page_lbl), list ? ValetBackName() : LangString_HOME_APP_WALLPAPER);
    }
    if (ui.status_label == nullptr || !lv_obj_is_valid(ui.status_label)) {
        return;
    }
    ValetPageHead head{nullptr, ui.status_label, ui.head_sub, nullptr};
    char buf[32];
    if (!list) {
        // 预览：页头是壁纸名和大小
        const int idx = Wallpaper_State().preview.idx;
        const auto& files = Wallpaper_State().list.files;
        if (idx >= 0 && idx < static_cast<int>(files.size())) {
            const auto& file = files[static_cast<size_t>(idx)];
            const double kb = file.size_bytes / 1024.0;
            const char* kind = WallpaperIsReadingKind(file.name) ? LangString_WALLPAPER_KIND_READING
                                                                 : LangString_WALLPAPER_KIND_WALLPAPER;
            char sub[64];
            if (kb >= 1024) std::snprintf(buf, sizeof(buf), "%.1f MB", kb / 1024);
            else std::snprintf(buf, sizeof(buf), "%.0f KB", kb);
            // 「壁纸 · 47 KB」/「阅读背景 · 47 KB」（同模拟器 v2Wall）
            if (file.size_bytes) std::snprintf(sub, sizeof(sub), "%s · %s", kind, buf);
            else std::snprintf(sub, sizeof(sub), "%s", kind);
            ValetPageHeadSet(head, Wallpaper_DisplayName(file.title, file.name).c_str(), sub);
        }
        return;
    }
    if (multi) {
        std::snprintf(buf, sizeof(buf), LangString_WALLPAPER_SELECTED_FMT, WpSelectedCount());
    } else {
        Wallpaper_FormatCount(buf, sizeof(buf));
    }
    ValetPageHeadSet(head, LangString_HOME_APP_WALLPAPER, buf);
}

void ExitWpMultiMode(bool rebuild) {
    Wallpaper_State().list.multi = false;
    Wallpaper_State().list.suppress_click_until_us = 0;
    Wallpaper_State().list.suppress_click_idx = -1;
    Wallpaper_State().list.selected.clear();
    RefreshWpFooterMode();
    if (rebuild) {
        RequestWallpaperListRebuild();
    }
}

void EnterWpMultiModeSelect(int idx) {
    Wallpaper_State().list.multi = true;
    Wallpaper_State().list.selected.clear();
    ToggleWpItemSelected(idx);
    RefreshWpFooterMode();
    RequestWallpaperListRebuild();
}

void PatchWpVisibleCheckMarks() {
    if (!Wallpaper_State().list.multi || Wallpaper_State().ui.list_host == nullptr ||
        !lv_obj_is_valid(Wallpaper_State().ui.list_host)) {
        return;
    }
    const uint32_t n = lv_obj_get_child_count(Wallpaper_State().ui.list_host);
    for (uint32_t i = 0; i < n; ++i) {
        lv_obj_t* cell = lv_obj_get_child(Wallpaper_State().ui.list_host, i);
        if (cell == nullptr) {
            continue;
        }
        PatchWpRowCheckMark(static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(cell))));
    }
    if (Wallpaper_State().ui.head_sub != nullptr && lv_obj_is_valid(Wallpaper_State().ui.head_sub)) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), LangString_WALLPAPER_SELECTED_FMT, WpSelectedCount());
        lv_label_set_text(Wallpaper_State().ui.head_sub, buf);
    }
}

void RequestWpCheckMarksPaint() {
    if (Wallpaper_State().wp_check_paint.paint == nullptr) {
        Wallpaper_State().wp_check_paint.paint = PatchWpVisibleCheckMarks;
    }
    ScreenPaintCoalesceRequestDebounced(&Wallpaper_State().wp_check_paint, kWpCheckPaintDebounceUs);
}

void OnWpMultiCancel(lv_event_t* /*e*/) {
    Wallpaper_CancelRequest();
    ExitWpMultiMode(true);
}

void OnWpMultiSelectAll(lv_event_t* /*e*/) {
    if (!Wallpaper_State().list.multi || Wallpaper_State().list.files.empty() ||
        Wallpaper_OperationPending(WallpaperOperation::Delete)) {
        return;
    }

    if (Wallpaper_State().list.loading) {
        return;
    }
    const int n = static_cast<int>(Wallpaper_State().list.files.size());
    bool clear = n > 0;
    for (int i = 0; i < n; ++i) {
        clear = clear && WpItemSelected(i);
    }
    for (int i = 0; i < n; ++i) {
        if (WpItemSelected(i) == clear) {
            ToggleWpItemSelected(i);
        }
    }
    RequestWpCheckMarksPaint();
}

static void DeleteSelectedWallpapers() {
    auto& state = Wallpaper_State();
    if (!state.list.multi || state.list.selected.empty() || state.workers.load_busy.load() ||
        WallpaperIsBusy() || state.request) {
        return;
    }
    bool accepted = false;
    try {
        accepted = Wallpaper_TrackRequest(WallpaperDelete(state.list.selected, true), ApplyBatchDeleteResult);
    } catch (const std::bad_alloc&) {
        ESP_LOGE(TAG, "operation=delete_batch stage=allocate result=no_memory");
    }
    if (!accepted) {
        ScreenShowToast(LangString_WALLPAPER_DELETE_START_FAIL);
    }
}

void OnWpMultiRemove(lv_event_t* /*e*/) {
    auto& state = Wallpaper_State();
    if (state.list.multi && !state.list.selected.empty() && !WallpaperIsBusy() && !state.request) {
        ScreenConfirmDelete(state.ui.screen, DeleteSelectedWallpapers);
    }
}

void Wallpaper_OnBlankLongPressed(lv_event_t* /*e*/) {
    if (Wallpaper_State().list.loading || Wallpaper_State().list.files.empty()) {
        return;
    }
    if (Wallpaper_State().mode != UiMode::kList || Wallpaper_OperationPending(WallpaperOperation::Delete)) {
        return;
    }
    if (Wallpaper_State().list.multi) {
        return;
    }
    EnterWpMultiModeSelect(-1);
}

void Wallpaper_OnRowLongPressed(lv_event_t* e) {
    if (Wallpaper_State().list.loading) {
        return;
    }
    if (Wallpaper_State().mode != UiMode::kList || Wallpaper_OperationPending(WallpaperOperation::Delete)) {
        return;
    }
    const int index = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (index < 0 || index >= static_cast<int>(Wallpaper_State().list.files.size())) {
        return;
    }
    if (!Wallpaper_State().list.multi) {
        Wallpaper_State().list.suppress_click_idx = index;
        Wallpaper_State().list.suppress_click_until_us = esp_timer_get_time() + kWpSuppressRowClickUs;
        EnterWpMultiModeSelect(index);
        return;
    }
    ToggleWpItemSelected(index);
    RequestWpCheckMarksPaint();
}

void Wallpaper_OnRowClicked(lv_event_t* e) {
    if (Wallpaper_State().list.loading) {
        return;
    }
    const int index = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (index == Wallpaper_State().list.suppress_click_idx &&
        esp_timer_get_time() < Wallpaper_State().list.suppress_click_until_us) {
        return;
    }
    if (Wallpaper_State().list.multi) {
        ToggleWpItemSelected(index);
        RequestWpCheckMarksPaint();
        return;
    }
    OpenPreview(index);
}

// 返回：预览里回网格，网格里回上一屏（和盖板返回键同一条路）
static void OnFootBack(lv_event_t*) {
    ScreenLvAsync([](void*) {
        if (!Wallpaper_OnVkKey("vk_home")) {
            ScreenNavigateBack();
        }
    });
}

void BuildFooter(lv_obj_t* scr) {
    // 统一页脚（同模拟器 v2Foot）；多选时同一位置换成批量操作
    lv_obj_t* foot = lv_obj_create(scr);
    lv_obj_remove_style_all(foot);
    lv_obj_set_size(foot, LV_HOR_RES, kValetPageFootH);
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, 0);
    Wallpaper_DisableScroll(foot);
    lv_obj_clear_flag(foot, LV_OBJ_FLAG_CLICKABLE);
    Wallpaper_State().ui.page_lbl = ValetPageFootCreate(foot, "1 / 1", ValetBackName(), OnFootBack);
    Wallpaper_State().ui.page_foot = lv_obj_get_parent(Wallpaper_State().ui.page_lbl);

    Wallpaper_State().ui.multi_bar = lv_obj_create(foot);
    lv_obj_remove_style_all(Wallpaper_State().ui.multi_bar);
    lv_obj_set_width(Wallpaper_State().ui.multi_bar, lv_pct(100));
    lv_obj_set_height(Wallpaper_State().ui.multi_bar, kValetPageFootH);
    lv_obj_set_style_border_side(Wallpaper_State().ui.multi_bar, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(Wallpaper_State().ui.multi_bar, 2, 0);
    lv_obj_set_style_border_color(Wallpaper_State().ui.multi_bar, UiColorForeground(), 0);
    lv_obj_set_style_bg_opa(Wallpaper_State().ui.multi_bar, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(Wallpaper_State().ui.multi_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(Wallpaper_State().ui.multi_bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(Wallpaper_State().ui.multi_bar, 10, 0);
    lv_obj_align(Wallpaper_State().ui.multi_bar, LV_ALIGN_CENTER, 0, 0);
    Wallpaper_DisableScroll(Wallpaper_State().ui.multi_bar);
    lv_obj_clear_flag(Wallpaper_State().ui.multi_bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(Wallpaper_State().ui.multi_bar, LV_OBJ_FLAG_HIDDEN);

    auto make_multi_action = [](lv_obj_t* parent, const char* text, lv_event_cb_t cb) {
        lv_obj_t* btn = lv_obj_create(parent);
        lv_obj_remove_style_all(btn);
        lv_obj_set_height(btn, kWpMultiBtnH);
        lv_obj_set_width(btn, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_hor(btn, 4, 0);
        lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        Wallpaper_DisableScroll(btn);
        lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        HapticAttachClick(btn);
        lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, nullptr);

        lv_obj_t* text_wrap = lv_obj_create(btn);
        lv_obj_remove_style_all(text_wrap);
        lv_obj_set_size(text_wrap, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_border_side(text_wrap, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_width(text_wrap, kWpUnderlineH, 0);
        lv_obj_set_style_border_color(text_wrap, UiColorForeground(), 0);
        lv_obj_set_style_pad_bottom(text_wrap, 2, 0);
        lv_obj_set_style_pad_hor(text_wrap, kWpUnderlinePadHor, 0);
        lv_obj_set_style_bg_opa(text_wrap, LV_OPA_TRANSP, 0);
        Wallpaper_DisableScroll(text_wrap);
        lv_obj_clear_flag(text_wrap, LV_OBJ_FLAG_CLICKABLE);

        lv_obj_t* lbl = lv_label_create(text_wrap);
        lv_label_set_text(lbl, text);
        lv_obj_set_style_text_font(lbl, Wallpaper_UiFont(), 0);
        lv_obj_set_style_text_color(lbl, UiColorForeground(), 0);
        lv_obj_clear_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
        return btn;
    };
    auto make_multi_dot = [](lv_obj_t* parent) {
        lv_obj_t* dot = lv_obj_create(parent);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, kWpMultiDotSize, kWpMultiDotSize);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, UiColorForeground(), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        Wallpaper_DisableScroll(dot);
        lv_obj_clear_flag(dot, LV_OBJ_FLAG_CLICKABLE);
        return dot;
    };
    make_multi_action(Wallpaper_State().ui.multi_bar, LangString_COMMON_CANCEL, OnWpMultiCancel);
    make_multi_dot(Wallpaper_State().ui.multi_bar);
    make_multi_action(Wallpaper_State().ui.multi_bar, LangString_COMMON_SELECT_ALL, OnWpMultiSelectAll);
    make_multi_dot(Wallpaper_State().ui.multi_bar);
    make_multi_action(Wallpaper_State().ui.multi_bar, LangString_COMMON_REMOVE, OnWpMultiRemove);
}
