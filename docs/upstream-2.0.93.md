# 上游同步记录：2.0.91 → 2.0.93

合并基础：`72f5531fdd5e9a30fecb3559c438a1bcbcf5b03d`（2.0.93 源码首次公开）

> 注：2.0.91 / 2.0.92 仅有二进制发布，无源码；本次为首次完整同步。

---

## 新增功能

### 短信（SMS）
- 首页新增短信入口（`app_home_sms.png`）
- 短信线程列表，支持未读角标

### 文件管理
- 首页新增文件管理入口（`app_home_files.png`）
- 文件 / 文件夹列表，支持长按操作

### 听书（Audiobook）
- 阅读面板新增「听书」标签（index 2）；原「书签」右移至 index 3，「阅读设置」右移至 index 4
- 支持播放 / 暂停切换、倍速（±0.1）、发音人选择（6 个示例声音）、定时关闭

### 阅读主题
- 新增深色、护眼等主题色可选（`data-rs-theme`）

### 快捷面板余额栏
- 快捷面板显示设备套餐余额进度条（`q-balance`）：不是话费，也不是 4G 流量，是官方账户里的额度。接口 `plan/balance` 返回 `quotaAmount` / `remainingAmount` / `remainingPercent`（本机 2026-12-20：25.0 / 24.35 / 97.4%），屏上只显示百分比；余额为 0 时提示「请到手机应用及时充值」。Wi-Fi 和 4G 下都显示

### SIM 卡免重启切换
- 切换 SIM / 4G 后无需重启设备；介绍页面说明已同步更新

### 传呼机型号列表
- 设置中新增支持的传呼机型号列表（`data-pager-support`）

### 其他调整
- 「来电设置」重命名为「来电与通知」（`SETTINGS_TAB_INCOMING_CALLS`）
- 「语言与城市」标签简化为「语言」（`SETTINGS_TAB_LANGUAGE`）
- 删除确认弹窗新增二次确认流程
- 灰阶深度微调

---

## Valet 侧改动

| 文件 | 改动 |
|------|------|
| `sim/upstream.js` | UPSTREAM 更新至 2.0.93；新增 `planBalance`、`audiobookOn/Speed/Voice/VoicePicker/Timer`、`pagerSupport` 状态 |
| `sim/screens.js` | 阅读面板加入听书 tab，书签/设置右移；听书控件事件处理；原版 Tab 补官方短信列表（搜索框+新建/全部·未读·已读筛选+会话行）和文件管理（面包屑+搜索+目录行+容量栏） |
| `sim/design.js` | 快捷面板余额栏；短信列表；文件管理；`来电与通知` 重命名；SIM 切换无需重启提示 |
| `sim/sim.js` | 跳转列表加 `sms` / `files`；阅读设置面包屑条件 `sheetTab===3→4` |
| `sim/keys2.js` | `menuClick` 阅读设置返回条件 `sheetTab===3→4` |
| `sim/state.js` | `smsQuery`、`filesPath` 新状态 |
| `sim/nav.js` | sms / files 离开清理 |
| `sim/design.css` | 余额栏样式、短信未读角标样式 |
| `sim/index.html` / `play.html` | 版本号更新至 `20261218-metalio-2093` |
| `sim/ai.js` | SIM 切换说明、`来电与通知` / `语言` 标签名、听书 tab 入口、传呼机型号列表 |
| `tools/upstream/baseline.json` | 更新至 2.0.93@72f5531f |
| `tools/upstream/coverage.json` | 加入 13 条 2.0.91–2.0.93 覆盖项 |
| `tools/tests/sim_upstream.cjs` | UPSTREAM 断言更新；听书 tab / SMS / 文件管理 / 余额栏断言 |

## 固件合并与体积

- 合并后 app 一度超出 5 MiB OTA 槽 145,120 字节（2.0.93 官方镜像本身也几乎占满）。
- `main` 组件改为统一 `-fno-exceptions`：配置阶段由 `tools/firmware/strip_exceptions.py` 在 `build/.../noexc/` 生成去掉 try/catch/throw 的源码副本（头文件用符号链接镜像，保证 `#pragma once` 同一文件身份），仓库里的上游源码保持原样，后续合并冲突最小。
- 上游头文件里用 `throw` 表达错误的地方改为 `VALET_THROW`（`main/infra/platform/valet_exceptions.h`）：保留异常的源文件照旧 `throw`，其余展开为 `__builtin_trap()`。
- `VALET_EXCEPTION_OK_SOURCES` 目前只有 `infra/protocols/mcp/mcp_server.cc`（MCP 工具参数校验靠异常返回错误，不保留会直接把坏参数变成设备崩溃）。
- 结果：`Metalio-E-Ink4-Plus.bin` 0x4b98d0 字节，`OTA headroom` 288,560 字节（ota_0 / ota_1），满足 ≥ 24 KiB 检查。其余路径内存不足时从上游的「提示并恢复」变为中止重启，与 Valet 自己的文件原有行为一致。
- 内核：上游 2.0.93 仍未修复 4G 去电断线（CloudZao#7），该问题与本轮合入无关，待单独排查。

---

## 验证

```
node tools/tests/sim_upstream.cjs   → PASS
python3 tools/upstream/validate.py  → Baseline 2.0.93@72f5531f, release 2.0.93, both simulator tabs and 73 release items consistent
```
