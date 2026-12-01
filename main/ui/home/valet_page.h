#pragma once
#include <lvgl.h>

// Valet 页面统一语言（2026-12-01，和「全部应用」一屏一样；模拟器 sim/ 新设计里的 v2Head / v2Foot）：
//  - 页头：大标题（40 px 半粗）贴左边线，后面一行灰色小字，右边放操作；没有横线。
//    提问页底下是「按住说话 / 通话」，放不下页脚，标题前留一个返回箭头。
//  - 页脚：左边页码，右边「‹ 上一层的名字」，和「全部应用」底下的「‹ 今天」同一个样子。
//  - 左右边线 33 px：标题、列表、网格、按钮两端都对齐这两条线。

constexpr int kValetPageSide = 33;   // 左右边线
constexpr int kValetPageHeadH = 100; // 页头高（同「全部应用」标题区）
constexpr int kValetPageFootH = 76;  // 页脚高（同首页页脚）

struct ValetPageHead {
    lv_obj_t* box = nullptr;    // 整个页头
    lv_obj_t* title = nullptr;  // 大标题
    lv_obj_t* sub = nullptr;    // 灰色小字（可能为空串）
    lv_obj_t* right = nullptr;  // 右边放操作的容器（从右往左排）
};

/**
 * @brief 在 parent 顶上画统一页头。
 * @param back 非空时标题前画返回箭头，点了调用它（只给没有页脚的页用，比如提问页）。
 */
ValetPageHead ValetPageHeadCreate(lv_obj_t* parent, const char* title, const char* sub = nullptr,
                                  lv_event_cb_t back = nullptr);

/** @brief 换页头文字（标题过长时以「…」收尾，小字放不下就省略）。 */
void ValetPageHeadSet(const ValetPageHead& head, const char* title, const char* sub);

/**
 * @brief 在 parent 底部画统一页脚：左边 page（可空），右边「‹ back_name」，点了调用 back。
 * @return 页码标签，之后可以 lv_label_set_text 更新；page 为空时也会创建（空串）。
 */
lv_obj_t* ValetPageFootCreate(lv_obj_t* parent, const char* page, const char* back_name, lv_event_cb_t back);

/** @brief 改页脚的返回名字（箭头跟着名字挪）；label 是 ValetPageFootBackLabel 拿到的那个。 */
void ValetPageFootSetBack(lv_obj_t* label, const char* back_name);
/** @brief 页脚里的返回名字标签（ValetPageFootCreate 返回的是页码标签，从它找到同一页脚的返回名字）。 */
lv_obj_t* ValetPageFootBackLabel(lv_obj_t* page_label);

/** @brief 首页当前是哪一屏（0「今天」，1 起「全部应用」）：首页建屏时写，页脚的返回名字用。 */
extern int g_valet_home_page;

/** @brief 按返回会回到的那一屏叫什么（「今天」「全部应用」「阅读」「我的书架」「设置」……）。 */
const char* ValetBackName();

/** @brief 斜切按钮组外框和分隔线的粗细；叠排时上下两排共用这一条线 */
constexpr lv_coord_t kValetSlantBorder = 3;

// ── 斜切按钮组（同模拟器 v2Slant）：一个外框，格子之间用斜线分开，填黑的格子边也是斜的。
//  - 选东西（页签、分类、设置里的切换）：只填黑选中的那格。
//  - 做事的按钮块：多排时排与排不留缝（ValetSlantStack），每隔一排斜线反过来，黑白相间。
//  点格子时回调 cb；用 ValetSlantIndex(e) 取被点的是第几格。
//  cell_user 不为空时，第 i 格回调的 user_data 是 cell_user[i]（否则都是 cb_user）。
lv_obj_t* ValetSlantCreate(lv_obj_t* parent, lv_coord_t w, lv_coord_t h, const char* const* labels, int count,
                           uint32_t fill_mask, bool flip, lv_event_cb_t cb, void* cb_user = nullptr,
                           const intptr_t* cell_user = nullptr);
/** @brief 是不是 ValetSlantCreate 建的斜切组 */
bool ValetIsSlant(lv_obj_t* obj);
/** @brief 换填黑的格子（第 i 位 = 第 i 格），字色跟着换 */
void ValetSlantSetFill(lv_obj_t* slant, uint32_t fill_mask);
/** @brief 换某一格的字 */
void ValetSlantSetText(lv_obj_t* slant, int index, const char* text);
/** @brief 某一格（隐藏、改触摸用） */
lv_obj_t* ValetSlantCell(lv_obj_t* slant, int index);
/** @brief 回调里：被点的是第几格 */
int ValetSlantIndex(lv_event_t* e);
/** @brief 把几排叠成一块：下一排顶边压在上一排底边上，共用一条线。返回总高度。 */
lv_coord_t ValetSlantStack(lv_obj_t* const* rows, int count, lv_coord_t x, lv_coord_t y);
