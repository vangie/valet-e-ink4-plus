#include <cstdint>
#include <cstdio>
#include <memory>
#include <new>
#include <string>
#include <esp_log.h>
#include <lvgl.h>
#include "ui/common/widgets/screen_text.h"
#include "sysmgmt/tasks/task_executor.h"
#include "ui/apps/wallpaper/preview/wallpaper_preview.h"
#include "assets/lang_config.h"
#include "assets/lang_wallpaper.h"
#include "business/reader/reader.h"
#include "business/reader/book_reader_prefs.h"
#include "business/wallpaper/wallpaper_active.h"
#include "business/wallpaper/wallpaper_kind.h"
#include "ui/apps/wallpaper/wallpaper_multi.h"
#include "ui/common/runtime/haptic_feedback.h"
#include "ui/common/drawing/rendering/epd_content_policy.h"
#include "ui/apps/wallpaper/preview/wallpaper_adjust.h"
#include "ui/apps/wallpaper/wallpaper_list.h"
#include "ui/apps/wallpaper/wallpaper_ops.h"
#include "ui/home/valet_page.h"
#include "ui/apps/wallpaper/wallpaper_screen_priv.h"
#include "ui/apps/wallpaper/wallpaper_ui_helpers.h"
#include "ui/common/drawing/ui_theme.h"
#include "ui/common/runtime/lvgl/ui_dispatch.h"
#include "ui/common/widgets/screen_common.h"

struct LoadWork : ScreenUiCompletion {
    int index = -1;
    uint32_t epoch = 0;
    uint32_t generation = 0;
    bool ok = false;
    StorageError storage_error; // 文件访问失败的原始原因
    ImageDecodeError error = ImageDecodeError::kFailed;  // 解码或预览准备失败原因
    std::unique_ptr<RasterImage> img;                    // 完成前由工作对象持有解码结果
    char path[SD_FILE_PATH_CAPACITY] = {};
};

static void ShowPreviewDecodeFailure(ImageDecodeError error, const StorageError& storage_error = {}) {
    auto& st = Wallpaper_State();
    st.preview.decode_error = error == ImageDecodeError::kNone ? ImageDecodeError::kFailed : error;
    char message[80] = {};
    Wallpaper_FormatDecodeFailure(message, sizeof(message), st.preview.decode_error, storage_error);
    if (st.ui.preview_status) {
        lv_obj_add_flag(st.ui.preview_status, LV_OBJ_FLAG_HIDDEN);
    }
    ScreenShowToast(message);
    UpdateEnableButtonUi();
    UpdateDeleteButtonUi();
    UpdateAdjustUi();
}

static void ApplyPreviewResult(ScreenUiCompletion* completion) {
    std::unique_ptr<LoadWork> work(static_cast<LoadWork*>(completion));
    auto* msg = work.get();
    Wallpaper_State().workers.load_busy.store(false);
    if (!Wallpaper_State().screen_alive || msg->epoch != Wallpaper_State().epoch) {
        if (Wallpaper_State().screen_alive.load() && !Wallpaper_State().decode_paused.load() &&
            Wallpaper_State().mode == UiMode::kPreview && Wallpaper_State().preview.raster == nullptr) {
            ScheduleLoadPreview(Wallpaper_State().preview.idx);
        }
        return;
    }
    if (Wallpaper_State().decode_paused.load() || msg->generation != Wallpaper_State().decode_generation.load() ||
        Wallpaper_State().mode != UiMode::kPreview || msg->index != Wallpaper_State().preview.idx) {
        if (!Wallpaper_State().decode_paused.load() && Wallpaper_State().mode == UiMode::kPreview &&
            Wallpaper_State().preview.raster == nullptr) {
            ScheduleLoadPreview(Wallpaper_State().preview.idx);
        }
        return;
    }

    ClearPreviewImage();
    if (!msg->ok || msg->img == nullptr || msg->img->empty()) {
        ShowPreviewDecodeFailure(msg->error, msg->storage_error);
        return;
    }

    Wallpaper_State().preview.raster = msg->img.release();
    try {
        TrimRasterLetterbox(*Wallpaper_State().preview.raster);
        Wallpaper_State().preview.raster->BindDsc();
        Wallpaper_State().preview.base = new RasterImage(*Wallpaper_State().preview.raster);
    } catch (const std::bad_alloc&) {
        ESP_LOGE(TAG, "preview preparation failed: no memory");
        ClearPreviewImage();
        ShowPreviewDecodeFailure(ImageDecodeError::kNoMemory);
        return;
    }
    Wallpaper_State().preview.rot_cw = 0;
    Wallpaper_State().preview.mirror_h = false;

    if (Wallpaper_State().ui.preview_img != nullptr) {
        lv_image_set_scale(Wallpaper_State().ui.preview_img, LV_SCALE_NONE);
        lv_image_set_src(Wallpaper_State().ui.preview_img, &Wallpaper_State().preview.raster->dsc);
        EpdSetContentRole(Wallpaper_State().ui.preview_img, EpdContentRole::WallpaperPreview);
        lv_obj_set_size(Wallpaper_State().ui.preview_img, Wallpaper_State().preview.raster->width,
                        Wallpaper_State().preview.raster->height);
        lv_obj_clear_flag(Wallpaper_State().ui.preview_img, LV_OBJ_FLAG_HIDDEN);
        lv_obj_center(Wallpaper_State().ui.preview_img);
        lv_obj_invalidate(Wallpaper_State().ui.preview_img);
        if (Wallpaper_State().ui.preview_img_host != nullptr) {
            lv_obj_invalidate(Wallpaper_State().ui.preview_img_host);
        }
        ESP_LOGI(TAG, "preview L8 %ux%u", Wallpaper_State().preview.raster->width,
                 Wallpaper_State().preview.raster->height);
    }
    if (Wallpaper_State().ui.preview_status != nullptr) {
        lv_obj_add_flag(Wallpaper_State().ui.preview_status, LV_OBJ_FLAG_HIDDEN);
    }
    UpdateEnableButtonUi();
    UpdateDeleteButtonUi();
    UpdateAdjustUi();
}

static void LoadPreviewTask(void* arg) {
    auto* work = static_cast<LoadWork*>(arg);
    auto* msg = work;
    try {
        WallpaperDecodeToken token{msg->epoch, msg->generation};
        msg->img.reset(new (std::nothrow) RasterImage());
        if (msg->img == nullptr) {
            msg->error = ImageDecodeError::kNoMemory;
        } else if (!DecodeImageFileToL8(work->path, FrameInner(kPreviewMaxW, kBorderW),
                                        FrameInner(kPreviewMaxH, kBorderW), *msg->img, Wallpaper_DecodeCancelled,
                                        &token, &msg->error, &msg->storage_error)) {
            msg->img.reset();
        } else {
            msg->ok = true;
            ESP_LOGI(TAG, "preview decoded index=%d size=%ux%u", work->index, msg->img->width, msg->img->height);
        }
    } catch (const std::bad_alloc&) {
        msg->ok = false;
        msg->img.reset();
        msg->error = ImageDecodeError::kNoMemory;
    }
    if (msg->storage_error) {
        LogStorageError(TAG, msg->storage_error);
    } else if (!msg->ok && msg->error != ImageDecodeError::kCancelled) {
        ESP_LOGE(TAG, "preview decode failed: reason=%u", static_cast<unsigned>(msg->error));
    }
    ScreenCompleteWork(work);
}

void ClearPreviewImage() {
    Wallpaper_State().preview.decode_error = ImageDecodeError::kNone;
    if (Wallpaper_State().ui.preview_img != nullptr) {
        lv_image_set_src(Wallpaper_State().ui.preview_img, nullptr);
        lv_obj_add_flag(Wallpaper_State().ui.preview_img, LV_OBJ_FLAG_HIDDEN);
    }
    if (Wallpaper_State().preview.raster != nullptr) {
        delete Wallpaper_State().preview.raster;
        Wallpaper_State().preview.raster = nullptr;
    }
    if (Wallpaper_State().preview.base != nullptr) {
        delete Wallpaper_State().preview.base;
        Wallpaper_State().preview.base = nullptr;
    }
    Wallpaper_State().preview.rot_cw = 0;
    Wallpaper_State().preview.mirror_h = false;
}

void ScheduleLoadPreview(int index) {
    if (Wallpaper_State().decode_paused.load()) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(Wallpaper_State().list.files.size())) {
        ESP_LOGW(TAG, "preview skip: bad index=%d files=%u", index,
                 static_cast<unsigned>(Wallpaper_State().list.files.size()));
        return;
    }
    if (Wallpaper_State().workers.load_busy.exchange(true)) {
        ESP_LOGW(TAG, "preview skip: load busy index=%d", index);
        return;
    }
    auto* work = new (std::nothrow) LoadWork{};
    if (work == nullptr) {
        Wallpaper_State().workers.load_busy.store(false);
        ESP_LOGE(TAG, "preview request allocation failed");
        ShowPreviewDecodeFailure(ImageDecodeError::kNoMemory);
        return;
    }
    work->apply = ApplyPreviewResult;
    Wallpaper_State().preview.decode_error = ImageDecodeError::kNone;
    work->index = index;
    work->epoch = Wallpaper_State().epoch;
    work->generation = Wallpaper_State().decode_generation.load();
    std::snprintf(work->path, sizeof(work->path), "%s", Wallpaper_State().list.files[static_cast<size_t>(index)].path);
    if (!TaskExecutor::Schedule([work] { LoadPreviewTask(work); }, TaskDomain::Image)) {
        delete work;
        Wallpaper_State().workers.load_busy.store(false);
        ShowPreviewDecodeFailure(ImageDecodeError::kFailed, {StorageErrorCode::Rejected, StorageStage::Submit});
    }
}

void OpenPreview(int index) {
    if (index < 0 || index >= static_cast<int>(Wallpaper_State().list.files.size())) {
        return;
    }
    CancelThumbFill();
    Wallpaper_State().decode_generation.fetch_add(1);
    Wallpaper_CloseDialog();
    Wallpaper_State().preview.adjust_open = false;
    Wallpaper_State().preview.peek = false;
    ResetOrientState();
    Wallpaper_State().preview.idx = index;
    ClearPreviewImage();
    ShowMode(UiMode::kPreview);
    const FileEntry& fe = Wallpaper_State().list.files[static_cast<size_t>(index)];
    if (Wallpaper_State().ui.preview_title != nullptr) {
        const char* raw = fe.title[0] != '\0' ? fe.title : fe.name;
        const std::string shown = ScreenLayoutTitleTwoLines(raw, Wallpaper_UiFont(), Wallpaper_ContentWidth());
        lv_label_set_text(Wallpaper_State().ui.preview_title, shown.c_str());
    }
    if (Wallpaper_State().ui.preview_status != nullptr) {
        lv_label_set_text(Wallpaper_State().ui.preview_status, LangString_WALLPAPER_LOADING);
        lv_obj_clear_flag(Wallpaper_State().ui.preview_status, LV_OBJ_FLAG_HIDDEN);
    }
    UpdateEnableButtonUi();
    UpdateDeleteButtonUi();
    UpdateAdjustUi();
    ScheduleLoadPreview(index);
    Wallpaper_RevealAfterWhite();
}

void ClosePreview() {
    Wallpaper_State().decode_generation.fetch_add(1);
    Wallpaper_CloseDialog();
    if (Wallpaper_OperationPending(WallpaperOperation::Save)) {
        Wallpaper_CancelRequest();
    }
    Wallpaper_State().preview.adjust_open = false;
    ResetOrientState();
    Wallpaper_State().preview.idx = -1;
    ClearPreviewImage();
    ShowMode(UiMode::kList);
    CollectWallpapers();
    RebuildListPage();
    Wallpaper_RevealAfterWhite();
}

void BuildPreviewBody(lv_obj_t* scr, lv_coord_t status_h) {
    // ---- 设置页：大预览 + 标题/标签 + 双列开关 + 删除 ----
    lv_obj_t* preview_body = lv_obj_create(scr);
    lv_obj_remove_style_all(preview_body);
    lv_obj_set_size(preview_body, LV_HOR_RES, Wallpaper_State().list.body_h);
    lv_obj_align(preview_body, LV_ALIGN_TOP_MID, 0, status_h);
    lv_obj_set_style_bg_opa(preview_body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_hor(preview_body, kValetPageSide, 0);
    lv_obj_set_style_pad_top(preview_body, 8, 0);
    lv_obj_set_style_pad_bottom(preview_body, 12, 0);
    lv_obj_set_flex_flow(preview_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(preview_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(preview_body, kPreviewGap, 0);
    Wallpaper_DisableScroll(preview_body);
    lv_obj_add_flag(preview_body, LV_OBJ_FLAG_HIDDEN);
    Wallpaper_State().ui.preview_body = preview_body;

    lv_obj_t* img_host = lv_obj_create(preview_body);
    lv_obj_remove_style_all(img_host);
    lv_obj_set_width(img_host, Wallpaper_ContentWidth());
    lv_obj_set_flex_grow(img_host, 1);
    lv_obj_set_style_bg_color(img_host, UiColorBackground(), 0);
    lv_obj_set_style_bg_opa(img_host, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(img_host, kBorderW, 0);
    lv_obj_set_style_border_color(img_host, UiColorForeground(), 0);
    lv_obj_set_style_pad_all(img_host, kBorderW, 0);
    lv_obj_set_style_radius(img_host, 0, 0);
    lv_obj_set_style_clip_corner(img_host, true, 0);
    Wallpaper_DisableScroll(img_host);
    Wallpaper_State().ui.preview_img_host = img_host;

    lv_obj_t* img = lv_image_create(img_host);
    lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);
    Wallpaper_State().ui.preview_img = img;

    lv_obj_t* preview_status = lv_label_create(img_host);
    lv_obj_set_style_text_font(preview_status, Wallpaper_UiFont(), 0);
    lv_obj_set_style_text_color(preview_status, UiColorForeground(), 0);
    lv_obj_set_style_text_align(preview_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(preview_status, "");
    lv_obj_align(preview_status, LV_ALIGN_CENTER, 0, 0);
    Wallpaper_State().ui.preview_status = preview_status;

    lv_obj_t* preview_title = lv_label_create(preview_body);
    lv_obj_set_width(preview_title, Wallpaper_ContentWidth());
    {
        const lv_font_t* f = Wallpaper_UiFont();
        const lv_coord_t lh = (f != nullptr && f->line_height > 0) ? f->line_height : 29;
        lv_obj_set_height(preview_title, lh * 2);
    }
    lv_obj_set_style_text_font(preview_title, Wallpaper_UiFont(), 0);
    lv_obj_set_style_text_color(preview_title, UiColorForeground(), 0);
    lv_obj_set_style_text_align(preview_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_all(preview_title, 0, 0);
    // 文案已按像素拆成最多两行；CLIP 避免再走 LVGL 整词换行
    lv_label_set_long_mode(preview_title, LV_LABEL_LONG_CLIP);
    lv_label_set_text(preview_title, "");
    lv_obj_add_flag(preview_title, LV_OBJ_FLAG_HIDDEN);  // 名字在页头（同模拟器 v2Wall）
    Wallpaper_State().ui.preview_title = preview_title;

    lv_obj_t* preview_meta = lv_obj_create(preview_body);
    lv_obj_remove_style_all(preview_meta);
    lv_obj_set_width(preview_meta, Wallpaper_ContentWidth());
    lv_obj_set_height(preview_meta, kPreviewMetaH);
    lv_obj_set_flex_flow(preview_meta, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(preview_meta, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(preview_meta, 8, 0);
    lv_obj_clear_flag(preview_meta, LV_OBJ_FLAG_CLICKABLE);
    Wallpaper_DisableScroll(preview_meta);
    Wallpaper_State().ui.preview_meta = preview_meta;

    // 底下两排斜切按钮拼成一块（同模拟器 v2Wall）；哪一套由 Wallpaper_RefreshActions 按类型 / 调整态建
    lv_obj_t* actions = lv_obj_create(preview_body);
    lv_obj_remove_style_all(actions);
    lv_obj_set_size(actions, Wallpaper_ContentWidth(), kActionH * 2 - kValetSlantBorder);
    lv_obj_clear_flag(actions, LV_OBJ_FLAG_CLICKABLE);
    Wallpaper_DisableScroll(actions);
    Wallpaper_State().ui.actions_row = actions;

    // 「看看效果」：大图上叠一段正文，看字压在这张背景上清不清楚
    // 和大图同级、建在它后面（压在图上）；位置和大小在 Wallpaper_RefreshActions 里跟着图走
    lv_obj_t* peek = lv_label_create(img_host);
    lv_obj_set_style_pad_hor(peek, 24, 0);
    lv_obj_set_style_pad_ver(peek, 32, 0);
    lv_obj_set_style_text_font(peek, Wallpaper_UiFont(), 0);
    lv_obj_set_style_text_color(peek, UiColorForeground(), 0);
    lv_obj_set_style_text_line_space(peek, 14, 0);
    lv_label_set_long_mode(peek, LV_LABEL_LONG_WRAP);
    lv_label_set_text(peek, LangString_WALLPAPER_PEEK_TEXT);
    lv_obj_clear_flag(peek, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(peek, LV_OBJ_FLAG_HIDDEN);
    Wallpaper_State().ui.peek = peek;
}

// ── 预览下面的按钮块 ─────────────────────────────────────────────────────────
// 三套，每套两排，第二排斜线反过来、和上一排共用一条线（同模拟器 v2Wall）：
//   壁纸：设为关机 / 设为待机 / 调整 + 改成阅读背景 / 删除壁纸
//   阅读背景：设为阅读背景 / 调整 / 改成壁纸 + 看看效果 / 删除
//   调整中：左转 / 右转 / 镜像 + 取消 / 保存
// 黑白相间；正在用的那一格前面打 ✓。
namespace {
enum class WpAct : uint8_t { Shutdown, Standby, Adjust, ToReading, Delete, Reading, ToWallpaper, Peek, RotL, RotR, Mirror, Cancel, Save };
struct WpRow {
    WpAct acts[3];
    int count;
    uint32_t fill;
};
constexpr WpRow kWpLayouts[3][2] = {
    {{{WpAct::Shutdown, WpAct::Standby, WpAct::Adjust}, 3, 0b010}, {{WpAct::ToReading, WpAct::Delete}, 2, 0b01}},
    {{{WpAct::Reading, WpAct::Adjust, WpAct::ToWallpaper}, 3, 0b010}, {{WpAct::Peek, WpAct::Delete}, 2, 0b01}},
    {{{WpAct::RotL, WpAct::RotR, WpAct::Mirror}, 3, 0b010}, {{WpAct::Cancel, WpAct::Save}, 2, 0b10}},
};

bool PreviewIndexOk() {
    const auto& st = Wallpaper_State();
    return st.preview.idx >= 0 && st.preview.idx < static_cast<int>(st.list.files.size());
}

const char* PreviewName() {
    return PreviewIndexOk() ? Wallpaper_State().list.files[static_cast<size_t>(Wallpaper_State().preview.idx)].name : "";
}

bool ReadingInUse(const char* name) {
    bool on = false;
    try {
        on = name[0] && BookReaderPrefsBackground() == 3 && Wallpaper_GetReadingFilename() == name;
    } catch (const std::bad_alloc&) {
        ESP_LOGW(TAG, "reading wallpaper selection lookup failed: no memory");
    }
    return on;
}

bool PreviewBusy() {
    const auto& st = Wallpaper_State();
    return Wallpaper_OperationPending(WallpaperOperation::Select) || Wallpaper_OperationPending(WallpaperOperation::Delete) ||
           st.workers.load_busy.load() || Wallpaper_OperationPending(WallpaperOperation::Save);
}

void OnKindClicked() {
    auto& st = Wallpaper_State();
    if (!PreviewIndexOk() || st.preview.adjust_open || PreviewBusy() || st.ui.dialog_mask) {
        return;
    }
    const char* name = PreviewName();
    const bool reading = WallpaperIsReadingKind(name);
    // 正在用的图不改类型：先在原来那一类里换一张（不悄悄把关机 / 待机 / 阅读背景清掉）
    const bool in_use = reading ? ReadingInUse(name) : (st.shutdown_name == name || st.standby_name == name);
    if (in_use) {
        ScreenShowToast(LangString_WALLPAPER_KIND_IN_USE);
        return;
    }
    if (!WallpaperSetReadingKind(name, !reading)) {
        ScreenShowToast(LangString_WALLPAPER_SAVE_FAIL);
        return;
    }
    auto& totals = st.list.kind_total;
    if (totals[reading ? 1 : 0] > 0) --totals[reading ? 1 : 0];
    if (totals[reading ? 0 : 1] >= 0) ++totals[reading ? 0 : 1];
    st.list.reading = !reading;  // 回到网格时看它现在所在的那一类
    st.preview.peek = false;
    ScreenShowToast(reading ? LangString_WALLPAPER_NOW_WALLPAPER : LangString_WALLPAPER_NOW_READING);
    Wallpaper_RefreshActions();
    RefreshWpFooterMode();
}

void OnPeekClicked() {
    auto& st = Wallpaper_State();
    st.preview.peek = !st.preview.peek;
    Wallpaper_RefreshActions();
}

void OnWpAction(lv_event_t* e) {
    const auto* row = static_cast<const WpRow*>(lv_event_get_user_data(e));
    const int i = ValetSlantIndex(e);
    if (row == nullptr || i < 0 || i >= row->count) {
        return;
    }
    switch (row->acts[i]) {
        case WpAct::Shutdown: OnEnableShutdownClicked(e); break;
        case WpAct::Standby: OnEnableStandbyClicked(e); break;
        case WpAct::Reading: OnEnableReadingClicked(e); break;
        case WpAct::Adjust: OnAdjustClicked(e); break;
        case WpAct::Delete: Wallpaper_OnDeleteClicked(e); break;
        case WpAct::ToReading:
        case WpAct::ToWallpaper: OnKindClicked(); break;
        case WpAct::Peek: OnPeekClicked(); break;
        case WpAct::RotL: OnRotateLeftClicked(e); break;
        case WpAct::RotR: OnRotateRightClicked(e); break;
        case WpAct::Mirror: OnMirrorHClicked(e); break;
        case WpAct::Cancel: OnAdjustCancelClicked(e); break;
        case WpAct::Save: OnSaveClicked(e); break;
    }
}

const char* ActText(WpAct act, bool on, char* buf, size_t cap) {
    const char* text = "";
    const auto& st = Wallpaper_State();
    switch (act) {
        case WpAct::Shutdown: text = LangString_WALLPAPER_SET_SHUTDOWN; break;
        case WpAct::Standby: text = LangString_WALLPAPER_SET_STANDBY; break;
        case WpAct::Reading: text = LangString_WALLPAPER_SET_READING; break;
        case WpAct::Adjust: text = LangString_WALLPAPER_ADJUST; break;
        case WpAct::ToReading: text = LangString_WALLPAPER_TO_READING; break;
        case WpAct::ToWallpaper: text = LangString_WALLPAPER_TO_WALLPAPER; break;
        case WpAct::Delete: text = st.ui.actions_layout == 1 ? LangString_WALLPAPER_DELETE_SHORT : LangString_WALLPAPER_DELETE_BTN; break;
        case WpAct::Peek: text = st.preview.peek ? LangString_WALLPAPER_PEEK_OFF : LangString_WALLPAPER_PEEK; break;
        case WpAct::RotL: text = LangString_WALLPAPER_ROTATE_LEFT; break;
        case WpAct::RotR: text = LangString_WALLPAPER_ROTATE_RIGHT; break;
        case WpAct::Mirror: text = LangString_WALLPAPER_MIRROR_H; break;
        case WpAct::Cancel: text = LangString_COMMON_CANCEL; break;
        case WpAct::Save: text = LangString_WALLPAPER_SAVE; break;
    }
    if (!on) {
        return text;
    }
    std::snprintf(buf, cap, "✓ %s", text);
    return buf;
}
}  // namespace

void Wallpaper_RefreshActions() {
    auto& st = Wallpaper_State();
    if (!st.screen_alive || st.ui.actions_row == nullptr) {
        return;
    }
    const char* name = PreviewName();
    const int layout = st.preview.adjust_open ? 2 : WallpaperIsReadingKind(name) ? 1 : 0;
    if (layout != 1) {
        st.preview.peek = false;
    }
    if (layout != st.ui.actions_layout) {
        lv_obj_clean(st.ui.actions_row);
        const lv_coord_t w = Wallpaper_ContentWidth();
        for (int r = 0; r < 2; ++r) {
            const WpRow& row = kWpLayouts[layout][r];
            const char* labels[3] = {"", "", ""};
            st.ui.action_rows[r] = ValetSlantCreate(st.ui.actions_row, w, kActionH, labels, row.count, row.fill, r == 1,
                                                    OnWpAction, const_cast<WpRow*>(&row));
        }
        ValetSlantStack(st.ui.action_rows, 2, 0, 0);
        st.ui.actions_layout = layout;
    }
    const bool ok = PreviewIndexOk();
    const bool busy = PreviewBusy();
    const bool has_image = st.preview.base != nullptr && !st.preview.base->empty();
    const bool save_busy = Wallpaper_OperationPending(WallpaperOperation::Save);
    char buf[64];
    for (int r = 0; r < 2; ++r) {
        const WpRow& row = kWpLayouts[layout][r];
        for (int i = 0; i < row.count; ++i) {
            const WpAct act = row.acts[i];
            bool on = false;
            bool enabled = ok && !busy;
            switch (act) {
                case WpAct::Shutdown: on = ok && st.shutdown_name == name; break;
                case WpAct::Standby: on = ok && st.standby_name == name; break;
                case WpAct::Reading: on = ok && ReadingInUse(name); break;
                case WpAct::Adjust: enabled = enabled && has_image; break;
                case WpAct::Peek: enabled = ok; break;
                case WpAct::RotL:
                case WpAct::RotR:
                case WpAct::Mirror:
                case WpAct::Cancel:
                case WpAct::Save: enabled = st.preview.adjust_open && !save_busy; break;
                default: break;
            }
            ValetSlantSetText(st.ui.action_rows[r], i, ActText(act, on, buf, sizeof(buf)));
            if (lv_obj_t* cell = ValetSlantCell(st.ui.action_rows[r], i)) {
                if (enabled) lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
                else lv_obj_clear_flag(cell, LV_OBJ_FLAG_CLICKABLE);
            }
        }
    }
    if (st.ui.peek != nullptr) {
        if (st.preview.peek && layout == 1 && st.ui.preview_img != nullptr) {
            lv_obj_update_layout(st.ui.preview_img_host);
            lv_obj_set_size(st.ui.peek, lv_obj_get_width(st.ui.preview_img), lv_obj_get_height(st.ui.preview_img));
            lv_obj_align_to(st.ui.peek, st.ui.preview_img, LV_ALIGN_TOP_LEFT, 0, 0);
            lv_obj_clear_flag(st.ui.peek, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(st.ui.peek, LV_OBJ_FLAG_HIDDEN);
        }
    }
}
