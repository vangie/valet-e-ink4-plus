#pragma once

#include <lvgl.h>
#include <string>

/** @brief 设置 → 阅读与字库 → 书架设定（展现形式 + 书架来源管理 + 添加书架来源） */
void SettingsShelfPage_Build(lv_obj_t* page);
void SettingsShelfPage_Reset();
/** @brief 若当前处于「添加书架来源」或软键盘/扫码弹窗中，按返回键先退回「书架设定」列表 */
bool SettingsShelfPage_NavigateUp();
/** @brief 阅读与字库页「书架设定」一行的副标题摘要（如「封面视图 · 来源：微信读书、我的书库」） */
std::string SettingsShelfPage_Summary();
/** @brief 当前在哪个子层，用于顶部标题栏（"书架设定" 或 "添加书架来源"） */
const char* SettingsShelfPage_Title();
/** @brief 设置标题变更回调（进入/退出「添加书架来源」时刷新顶部标题） */
void SettingsShelfPage_SetHeadingLabel(lv_obj_t* heading);
