# Metalio 2.0.90 同步记录

- 官方源码：`6ef40d7c06bffb79fd2571eb8b856accc6781ba4`（GitHub 与 Gitee `main` 相同，2026-12-11）
- 源码版本：`2.0.90`
- 官方发布目录（2026-12-14 核对）：`2.0.92`。`2.0.91`（12-11）和 `2.0.92`（12-14）只有固件包，没有源码，未合入
- 同步策略：完整合并官方变更，再叠加 Valet

## 合入的官方变化

日期与时间设置、来电响应与来电设置（铃声、震动、拒接后保持唤醒、按键「拒接来电」）、阅读进度上传（手动 + 开机自动）、应用商店更新与问题反馈、缺字提示与补全官方字体说明、ELF 中英文键盘与键盘回车、书架返回按钮，以及交互响应、插图加载、ELF 大小限制与音频、USB 传输状态与卡容量、4G 检测等待等底层优化和修复。逐项状态见 [coverage.json](../tools/upstream/coverage.json)。

## Valet 一侧的处理

- 保留 Valet 的阅读首页、书架、阅读设置面板、设置分组、下拉栏、键盘、拨号页和壁纸页。
- 新设置页的入口：「日期与时间」在 设置 → 设备，「来电」在 设置 → 声音与蓝牙。页面内容直接用官方那份代码，还是官方的圆角分组和开关，没有改成 Valet 的斜切控件。
- 电话：来电用官方整屏通话页，去电保留 Valet 拨号页；Valet 的拨号修正（Wi-Fi → 4G 借用、等待 IMS、SIM 状态确认）与官方来电流程并在一起。
- 云服务：官方去掉小智，`ChatCloudProvider` 为 百问 / 网易 / 自建。
- 没有接上的两处：
  - 阅读首页的「上传进度」手动按钮（Valet 首页结构不同；开机自动上传已接上）。
  - 状态栏图标高度自适应 `ScreenStatusFitIcon`：它在绘制过程中改样式，和 Valet 状态栏一起会让开机停在 LVGL 断言里。Valet 状态栏用自己的固定比例图标。

## 体积

合并后应用超出 5 MiB 分区（release 超 8.7 KB，devtest 超 35 KB）。没有删功能，也没有改分区表：把五套官方字体（Awesome 30、MiSans 160、像素时钟、像素计数、Montserrat 14）的字模位图从应用里拆出来，打包成 `main/assets/device/split_fonts.vbmp` 放进 `resources` 分区，开机时绑定（`tools/assets/split_font_bitmaps.py`、`main/ui/common/drawing/font/split_fonts.*`）。

| 构建 | 结果 |
| --- | --- |
| release（`build-valet`） | 应用分区余量 30,864 字节，通过 24 KiB OTA 余量检查 |
| devtest（`build-devtest`） | 应用 5,238,944 字节，余量约 3.9 KB |
| `resources` 分区 | 400,643 / 409,600 字节 |

devtest 余量很小：再加调试代码前要先腾空间。带电话诊断的构建目前放不下。

## 验证

- `python3 tools/upstream/validate.py`
- `python3 -m unittest discover -s tools/tests -p test_upstream_sync.py`
- `node tools/tests/sim_upstream.cjs`、`node tools/tests/sim_pdf.cjs`
- 主机回归：助理档案、代理、书内搜索、配对、阅读上下文、分区表通过。`settings.h` 新用到 `esp_err_t`，测试桩补了这个类型。
- `tools/tests/run_valet_wire_test.sh` 在这台机器上没有跑成：它要一份带适配器的 Passport 源码（`PASSPORT_SOURCE`），本机那份不符合；合并前的检出同样跑不了，本轮没有改 `valet_wire` 和网关子模块。
- `tools/tests/test_lifecycle_fixes.py` 需要 Windows 的 `cl.exe`，未运行。
- ESP-IDF v6.1：devtest 与 release 构建通过，依赖边界检查通过，`split_font_bitmaps.py check` 通过。

## 真机（Metalio E-Ink4 Plus，devtest 构建）

- 2026-12-11 刷入后开机、首页、电话页正常。
- 2026-12-14 看过：设置 → 设备 → 日期与时间（主页、时区列表、逐级返回）；设置 → 声音与蓝牙 → 来电（两个开关、铃声列表）。
- 外呼：2026-12-11 实测仍失败——对方响铃并接起后没有声音，随后 4G 模组无响应、`AT+CPIN?` 报 `+CME ERROR: 13`。2.0.90 没有修好这个问题，已补充到 [CloudZao#7](https://github.com/CloudZao/Metalio-E-INK4-Plus/issues/7)。
- 没有验证：真实来电（接听、拒接、铃声、震动）、阅读进度上传、应用商店更新与反馈、缺字提示、手动改时间后断电保留、ELF 应用内键盘。

## 官方 2.0.91、2.0.92（只有固件包）

只按更新说明登记在 `coverage.json` 的 `awaitingSource`，没有画原型，也不算底层已修复。

- **2.0.91**：短信应用（收发短信，设置「来电」改为「来电与通知」，可自定义来信震动）；键盘增加输入框部件；蓝牙芯片固件可放进 SD 卡升级；统一输入区域的光标与占位提示，键盘显示时返回先收起键盘；Plus 开机自适应屏幕电源芯片和电量计芯片；自动测试固定连测试 Wi-Fi；字库下载说明加二维码；优化固件体积；修复 E-Ink4 设置滚动和再次进入待机的问题。
- **2.0.92**：阅读应用听书（77 种音色、语速、定时播放）；文件管理应用；适配 E-Ink4 Lite；书架路径导航可点击逐级返回；电量显示优化；修复自动翻页不翻页、自定义按键退出待机失败。

两版的说明里都没有提到外呼通话的问题。

该版本为本地 merge commit，尚未推送远端，也未发布。
