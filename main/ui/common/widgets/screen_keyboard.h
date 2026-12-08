#pragma once
#include <lvgl.h>

enum class ScreenKeyboardEvent {
    kInsert,     // 插入字符。
    kBackspace,  // 删除末尾字符。
    kClear,      // 清空输入。
    kConfirm,    // 勾选确认。
    kLayout,     // 键盘尺寸更新。
};
using ScreenKeyboardCallback = void (*)(ScreenKeyboardEvent, const char*, void*);  // 输入事件回调。

/** @brief 按当前屏幕高度比例获取四行键盘的首选高度（不含中文候选栏）。 */
lv_coord_t ScreenKeyboardPreferredHeight();

/** @brief 创建与 Wi-Fi 输入一致的墨水屏键盘，失败返回空指针 */
lv_obj_t* ScreenKeyboardCreate(lv_obj_t* parent, ScreenKeyboardCallback callback, void* context = nullptr, bool embedded = false);

lv_coord_t ScreenKeyboardCardPreferredHeight();
lv_obj_t* ScreenKeyboardCardCreate(lv_obj_t* parent);

/** @brief 恢复英文小写布局并重建按键 */
void ScreenKeyboardReset(lv_obj_t* keyboard);

/**
 * @brief 启用中/英切换并默认进入中文拼音输入模式（用于搜书等中文输入场景）
 * @note 候选优先查 SD 卡 fonts_ime/zh-CN 词库；词库缺失或损坏时用内置字表。
 */
void ScreenKeyboardEnableChinese(lv_obj_t* keyboard, bool default_zh = true);
/** @brief 启用/关闭 URL 专用英文连续提示模式（未输入时提示 https://、http://、books. 等，输入时提示域名与后缀） */
void ScreenKeyboardSetUrlHintMode(lv_obj_t* keyboard, bool url_mode);
/** @brief 同步当前输入框中的文本给键盘，以便更新英文连续补全候选词（在调用方收到 kInsert/kBackspace 后调用） */
void ScreenKeyboardSetContextText(lv_obj_t* keyboard, const char* current_text);
/** @brief 当前键盘是否处于候选栏展开状态（中文或英文连续提示） */
bool ScreenKeyboardHasCandidateBar(lv_obj_t* keyboard);

/** @brief 停止输入反馈并取消待处理确认，保留键盘对象 */
void ScreenKeyboardPause(lv_obj_t* keyboard);

/** @brief 切到数字符号布局并重建按键（输入地址、端口时用） */
void ScreenKeyboardShowSymbols(lv_obj_t* keyboard);

/** @brief 将大小写键替换为语言切换键，按键布局及反馈沿用原键盘 */
void ScreenKeyboardSetLanguageKey(lv_obj_t* keyboard, const char* label, bool uppercase,
                                  void (*switch_language)(void*));
