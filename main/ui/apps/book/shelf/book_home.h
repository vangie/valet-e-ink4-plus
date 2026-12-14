#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <lvgl.h>
#include "business/reader/reader.h"
#include "business/reader/book_home_snapshot.h"
#include "ui/common/drawing/ui_scale.h"

// 源值对齐 397 book_screen；经 UiSx/UiSy 同比例到 470
constexpr lv_coord_t kHomeShelfBtnH = UiSy(78);  // 「我的书架」按钮
constexpr lv_coord_t kHomeBottomPad = UiSy(2);

struct HomeStats {
    int continue_index = -1;  // 继续阅读书目下标；-1 无
    int continue_progress_x10 = -1;
    uint32_t total_seconds = 0;
    int continue_chapter = 0;
    int continue_page = 0;
    int finished_count = 0;
    int recent_indices[kBookHomeSnapshotRecentMax] = {};
    size_t recent_count = 0;
};

/** @brief 最近阅读最上面那本要的封面尺寸（首页排版时记下，后台按这个尺寸读封面） */
void ReadingHome_TopCoverSize(int& width, int& height);
/** @brief 后台读完最上面那本的原书封面后交给首页；has=false 表示这本书没有封面 */
void ReadingHome_SetTopCover(const std::string& path, RasterImage&& image, bool has);
/** @brief 作者的短写法：去掉开头括起来的国别，几位只取第一位，跳过丛书名；超过 6 个字返回空（阅读首页、待机页共用） */
std::string ReadingHome_ShortAuthor(const std::string& author);
/** @brief 渲染阅读应用首页 */
void RenderReadingHome();

/**
 * @brief 从内存进度缓存更新首页进度（2.0.90 接口）
 * @note Valet 的阅读首页没有官方那种可原地更新的进度条和徽标，返回 false，由下次进入首页时重画。
 */
bool RefreshReadingHomeProgress();

/**
 * @brief 汇总首页统计（继续阅读/时长/已看完/最近）
 * @note 时长和已看完数量从单书内存缓存汇总；最近/继续走 book_home_snapshot MRU
 */
HomeStats CollectHomeStats(const std::vector<BookInfo>& books);

/** @brief 首页时长短文案（如 12m / 1h） */
void FormatHomeDurationShort(char* out, size_t out_sz, uint32_t seconds);

/** @brief 「继续阅读」点击 */
void OnContinueReadingClicked(lv_event_t* e);

/** @brief 「我的书架」点击 */
void OnOpenShelfClicked(lv_event_t* e);

/** @brief 在阅读首页启动可取消的进度同步（2.0.90，实现在 book_shelf_sync.cc；Valet 首页暂未放入口） */
void OnReadingSyncClicked(lv_event_t* event);

/** @brief 异步回到阅读首页 */
void BackToReadingHomeAsync(void* user_data);

/** @brief 异步回到书架/书库 */
void BackToLibraryAsync(void* user_data);
