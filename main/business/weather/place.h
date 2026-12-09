#pragma once
#include <string>

// 所在城市（用户 2026-12-09）：设置里「自动定位」或「手动设定」，首页天气前写城市，提问时带给助理。
//  - 自动定位：联网后不走代理查一次本机出口 IP 在哪个城市（http://myip.ipip.net，国内服务，4G 卡也连得上）。
//  - 手动设定：用户自己写的城市名，优先于自动定位。
// 记在 Valet 分区的 valet_place 里。取值的函数不碰网络，第一次调用时读一次 NVS。

/** @brief 现在用的城市：手动设定的，否则自动定位到的；都没有时为空 */
std::string PlaceCity();

/** @brief 最近一次自动定位到的城市（没定位到过为空） */
std::string PlaceAutoCity();

/** @brief 手动设定的城市；空 = 自动定位 */
std::string PlaceManualCity();

/** @brief 设成手动城市（空字符串回到自动定位）；内存马上生效，NVS 在存储任务里写 */
void PlaceSetManual(const std::string& city);

/** @brief 首页天气前写不写城市（默认写） */
bool PlaceShowOnHome();
void PlaceSetShowOnHome(bool show);

/**
 * @brief 自动定位一次（阻塞，后台任务里调；要先联网）。
 * @param force false 时距上次成功不到 6 小时就不查。
 * @return 定位成功（城市可能没变）
 */
bool PlaceRefreshAuto(bool force = false);

/** @brief 该自动定位了：还没定位到过、上次成功超过 6 小时（失败后 10 分钟内不再试） */
bool PlaceRefreshDue();

/** @brief 在后台任务里自动定位一次（设置页点「自动定位」用），完成后调 done（后台线程） */
bool PlaceRequestRefresh(void (*done)());
