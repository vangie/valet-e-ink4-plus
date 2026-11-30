#pragma once
#include <string>

/**
 * @brief Valet：别处（书库 / 微信读书）读到的位置拉回来后，在正在读这本书时跳过去并提示。
 * @param spine 文档章节序号（见 BookSession::SourceChapterIndex），<0 表示按进度跳
 * @param x10 千分比进度，<0 表示没有
 * @note 须在 LVGL 上下文调用；不在读这本书（或正打开菜单）时什么也不做。
 */
void BookReaderApplySyncedPosition(const std::string& path, int x10, int spine, bool from_weread);
