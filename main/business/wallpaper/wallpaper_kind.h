#pragma once
#include <string>
#include <vector>

// 壁纸和阅读背景放在同一个文件夹（SD_PATH_WALLPAPER），用途不同，分开列。
// 哪些图是阅读背景记在 SD_PATH_WALLPAPER_KINDS（一行一个名字），没记的都算壁纸。
// 列表筛选在后台线程逐个名字查，所以只查内存里的这张表，不去打开图片旁边的文件。

/** @brief 这张图（壁纸目录里的文件名）是不是阅读背景；线程安全 */
bool WallpaperIsReadingKind(const char* name);

/** @brief 改类型：内存立即生效，文件在存储线程里写；名字不合法时返回 false */
bool WallpaperSetReadingKind(const char* name, bool reading);

/** @brief 记成阅读背景的名字（可能含已删掉的文件） */
std::vector<std::string> WallpaperReadingKindNames();

/** @brief 存储线程调用：先把表读进内存；从没记过类型时，把正在用的阅读背景记进去 */
bool WallpaperKindsPrepare(const std::string& current_reading);
