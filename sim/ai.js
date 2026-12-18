// 百问页和设置页。
function stateWord() {
  if (state.listening) return "聆听中...";
  if (state.speaking) return "回答中...";
  return "待命";
}

function chip() {
  if (state.fromPage === null) return "";
  return `<div class="chip dim">官方百问拿不到正在读的这一页</div>`;
}

const FEATURES = [
  ["记录待办", "帮我把重要的事项整理成待办"],
  ["旅游助手", "攻略、美食、天气、交通，一键规划"],
  ["探索世界", "解答各种疑问，探索未知"],
  ["陪伴聊天", "放松交流、分享心情、打发时间"],
];

function welcome() {
  const name = PROVIDERS[officialProvider()] + "AI";
  const rows = FEATURES
    .filter((_, i) => officialProvider() === "baiwen" || i > 0)
    .map(([title, detail]) => `<div class="feat"><i></i><span><b>${title}</b><em>${detail}</em></span></div>`).join("");
  return `<div class="welcome">
    <h2>${name}</h2>
    <p class="hello">你好，<br>我是你的智能助手</p>
    <p class="ask">有什么可以帮你？</p>
    <div class="talk">长<br>按<br>对<br>话</div>
    <div class="feats">${rows}</div>
  </div>`;
}

// 助理那行写它的名字（「杜春庭：」），没有名字才写「AI：」；自己那行写「我：」（固件 Assistant_AiPrefix，用户 2026-12-09）
function aiRole() {
  const name = state.provider === "agent" ? state.assistants?.find((item) => item.id === state.activeAssistant)?.name : PROVIDERS[state.provider];
  return name ? name + L("：", ": ") : t("aiRole");
}

function askBody() {
  if (state.listening) return `<div class="big">${state.lang === "en" ? "Listening..." : "聆听中..."}</div>`;
  if (state.answered) {
    const list = answerFor();
    const shot = state.photo ? `<p class="shot">▣</p>` : "";
    return `<div class="qa">${shot}<p><b>${t("user")}</b>${esc(questionFor())}</p><p><b>${esc(aiRole())}</b>${glyphs(esc(list[state.answerPage]))}</p></div>`;
  }
  return welcome();
}

function pageCount() {
  return state.answered ? `${state.answerPage + 1} / ${answerFor().length}` : "";
}

function aiFoot() {
  const pages = state.answered ? `<div class="pager">${pageCount()}</div>` : "";
  const viewer = state.photoOpen ? `<div class="mask"><div class="dialog"><div class="shot big"></div><button data-photo-close>${t("close")}</button></div></div>` : "";
  const right = state.photo
    ? `<button class="send" data-photo-send>${state.lang === "en" ? "Send" : "发送"}</button>`
    : `<i class="paw"></i>`;
  const thumb = state.photo ? `<button class="thumb" data-photo-open>▣<i data-photo-del>×</i></button>` : "";
  const cam = officialProvider() === "baiwen" ? `<button class="cam" data-photo title="拍照"></button>` : `<i></i>`;
  return `${viewer}${thumb}${pages}<div class="holdbar">${cam}<span data-hold>${t("holdTalk")}</span>${right}</div>`;
}

function ai() {
  return `${bar(stateWord())}<div class="ai">${chip()}<div class="ai-main">${askBody()}</div>${aiFoot()}</div>`;
}

function opts(items, current, attr) {
  return `<div class="choices">${items.map(([id, name]) =>
    `<button class="choice${current === id ? " on" : ""}" ${attr}="${id}">${name}</button>`).join("")}</div>`;
}
function cur(text) {
  return `<p class="cur">${t("now")}: ${text}</p>`;
}

// ── 设置（官方设计，官方 2.0.85）──────────────────────────────────────────
// 照 ui/apps/settings/settings_screen.cc：分组首页（连接 / 显示 / 使用偏好 / 系统），
// 点一行进那一项，标题居中、左上角返回。内容超出一屏时整屏翻（SettingsScrollPage，翻 9/10 屏），
// 滚动条只在翻动后出现一会儿（2.0.84「滚动条静止时自动隐藏」）。
// 控件照 settings_common.cc：圆角分组、行右边是当前值和箭头，单选行右边是圆圈实心点，开关是方框滑块。
const U_ICON = {
  wifi: '<path d="M2 6.5a9 9 0 0 1 12 0M4.3 9a5.6 5.6 0 0 1 7.4 0M6.6 11.4a2.3 2.3 0 0 1 2.8 0"/><circle cx="8" cy="13.4" r=".6"/>',
  bt: '<path d="M4.5 5l7 6-3.5 3V2l3.5 3-7 6"/>',
  pager: '<rect x="2" y="5" width="12" height="7" rx="3"/><path d="M5 7.2v2.6M3.7 8.5h2.6"/><circle cx="10.5" cy="7.7" r=".5"/><circle cx="11.8" cy="9.3" r=".5"/>',
  theme: '<rect x="2" y="3" width="12" height="10" rx="1"/><path d="M2 11l4-4 3 3 2-2 3 3"/><circle cx="10.5" cy="6" r="1"/>',
  light: '<circle cx="8" cy="8" r="2.6"/><path d="M8 1.5v2M8 12.5v2M1.5 8h2M12.5 8h2M3.4 3.4l1.4 1.4M11.2 11.2l1.4 1.4M3.4 12.6l1.4-1.4M11.2 4.8l1.4-1.4"/>',
  screen: '<path d="M13 6.5A5 5 0 0 0 3.6 5M3 9.5A5 5 0 0 0 12.4 11"/><path d="M13 2.8v3.7H9.3M3 13.2V9.5h3.7"/>',
  haptic: '<path d="M8 2.5a3.5 3.5 0 0 0-3.5 3.5v3L3 11h10l-1.5-2V6A3.5 3.5 0 0 0 8 2.5zM6.6 12.8a1.5 1.5 0 0 0 2.8 0"/>',
  keys: '<path d="M6 13.5l-2.6-3.3c-.4-.6.4-1.3.9-.8L6 11V4.2c0-.8 1.3-.8 1.3 0V8l.1-1.6c0-.8 1.3-.8 1.3 0V8.2l.1-1.3c0-.8 1.3-.8 1.3 0v1.6l.1-.8c0-.8 1.3-.8 1.3 0v2.4l-1 3.4z"/><path d="M4.4 4.6a2.4 2.4 0 0 1 4.2 0M3 4a4 4 0 0 1 7 0"/>',
  talk: '<path d="M2.5 3.5h11v7.5H7l-3 2.5V11H2.5z"/>',
  power: '<path d="M8 2v6M4.7 4.2a5 5 0 1 0 6.6 0"/>',
  lang: '<circle cx="8" cy="8" r="6"/><path d="M2 8h12M8 2c-2.4 2.6-2.4 9.4 0 12M8 2c2.4 2.6 2.4 9.4 0 12"/>',
  test: '<rect x="4" y="4" width="8" height="8" rx="1"/><path d="M6 1.8V4M10 1.8V4M6 12v2.2M10 12v2.2M1.8 6H4M1.8 10H4M12 6h2.2M12 10h2.2"/>',
  log: '<path d="M10.5 2.5l3 3-7 7H3.5v-3z"/><path d="M2.5 14h11"/>',
  incoming: '<path d="M4.6 2.3l1.9-.4 1.2 3-1.5 1.1a7 7 0 0 0 3.8 3.8l1.1-1.5 3 1.2-.4 1.9c-.2.9-1 1.5-1.9 1.4A10.6 10.6 0 0 1 3.2 4.2c-.1-.9.5-1.7 1.4-1.9z"/>',
  datetime: '<circle cx="8" cy="8" r="6"/><path d="M8 4.5V8l2.3 1.4"/>',
  about: '<circle cx="8" cy="8" r="6"/><path d="M8 7v4.2"/><circle cx="8" cy="4.9" r=".6"/>',
};
function uIcon(id) {
  if (id === "font") return '<b class="u-ic u-ic-t">T</b>';
  return `<svg class="u-ic" viewBox="0 0 16 16" aria-hidden="true">${U_ICON[id] || U_ICON.about}</svg>`;
}
// 一行：标题、右侧值、箭头。attrs 为空就是只显示的一行（没有箭头）。
function uRow(title, value = "", attrs = "", icon = "") {
  const tag = attrs ? "button" : "div";
  return `<${tag} class="u-row${attrs ? "" : " still"}" ${attrs}>${icon}<span class="u-t">${title}</span>${value !== "" ? `<span class="u-v">${value}</span>` : ""}${attrs ? '<i class="u-chev"></i>' : ""}</${tag}>`;
}
function uRadio(title, on, attrs) {
  return `<button class="u-row u-radio${on ? " on" : ""}" ${attrs} aria-pressed="${on}"><span class="u-t">${title}</span><i class="u-dot"></i></button>`;
}
function uToggle(title, on, attrs) {
  return `<button class="u-row u-toggle${on ? " on" : ""}" ${attrs} role="switch" aria-checked="${on}"><span class="u-t">${title}</span><i class="u-sw"></i></button>`;
}
function uGroup(rows) { return `<div class="u-group">${rows}</div>`; }
function uSec(title, body, hint = "") {
  return `<section class="u-sec">${title ? `<h4>${title}</h4>` : ""}${body}${hint ? `<p class="u-hint">${hint}</p>` : ""}</section>`;
}
function uRadios(items, current, attr) {
  return uGroup(items.map(([id, name]) => uRadio(name, String(current) === String(id), `${attr}="${id}"`)).join(""));
}

const SYSTEM_FONTS = [["", "默认字体", "Default font", '"PingFang SC", "Avenir Next", sans-serif'],
  ["LXGWWenKai.ttf", "LXGWWenKai", "LXGWWenKai", '"Kaiti SC", "STKaiti", "KaiTi", serif'],
  ["SourceHanSerifSC.ttf", "SourceHanSerifSC", "SourceHanSerifSC", '"Songti SC", "Source Han Serif SC", serif'],
  ["Inter-Regular.ttf", "Inter-Regular", "Inter-Regular", '"Helvetica Neue", Inter, Arial, sans-serif']];
function systemFontFamily() { return (SYSTEM_FONTS.find((f) => f[0] === state.systemFont) || SYSTEM_FONTS[0])[3]; }
function systemFontName(file) { const f = SYSTEM_FONTS.find((x) => x[0] === file) || SYSTEM_FONTS[0]; return L(f[1], f[2]); }

// 设置首页每一项：[标题, 图标, 首页右侧摘要]。顺序和分组照 ShowHome()。
function uTabs() {
  const onOff = (on) => (on ? L("开启", "On") : L("关闭", "Off"));
  const bt = { 1: L("本机音频", "Local audio"), 2: L("蓝牙发送", "Bluetooth transmit"), 3: L("蓝牙接收", "Bluetooth receive"), 5: L("蓝牙键盘与语音", "Bluetooth keyboard & voice") };
  const themes = { white: L("纯白背景", "White background"), gray: L("网点灰底", "Dotted gray"), border: L("黑色描边", "Black border"), slash: L("斜切棋盘", "Slash grid"), pixel: L("像素视界", "Pixel Vision") };
  const refresh = { clear: L("清晰", "Clear"), balanced: L("均衡", "Balanced"), fast: L("快速", "Fast") };
  return {
    wifi: ["Wi-Fi", "wifi", state.link === "wifi" ? "Metalio-Home" : L("未连接", "Not connected")],
    // 2.0.93：4G 关闭与未连接的图标/文案有区分（cellOn === false = 已关闭，否则 = 未连接）
    cell: [L("蜂窝网络", "Cellular network"), "wifi", state.link === "4G" ? "4G" : (state.cellOn === false ? L("已关闭", "Off") : L("未连接", "Not connected"))],
    bt: [L("蓝牙", "Bluetooth"), "bt", bt[state.btMode] || L("未知", "Unknown")],
    pager: [L("翻页器", "Page turner"), "pager", state.pagerOn ? "PageTurner-A" : L("未连接", "Not connected")],
    theme: [L("主题", "Theme"), "theme", themes[state.theme] || ""],
    font: [L("系统字体", "System font"), "font", state.systemFont || L("默认字体", "Default font")],
    light: [L("前光", "Frontlight"), "light", state.light === "off" ? L("关闭", "Off") : `${state.brightness}%`],
    screen: [L("屏幕", "Screen"), "screen", refresh[state.refresh] || ""],
    haptic: [L("震动", "Haptic"), "haptic", onOff(state.haptic === "on")],
    incoming: [L("来电与通知", "Calls & notifications"), "incoming", ringName(state.ringtone)],
    keys: [L("按键与手势", "Keys & gestures"), "keys", ""],
    talk: [L("对话", "Chat"), "talk", ""],
    power: [L("电源", "Power"), "power", ""],
    // 2.0.93：「语言与城市」→「语言」；settings_screen.cc 里摘要仍然拼上城市
    lang: [L("语言", "Language"), "lang", state.lang === "zh" ? "简体中文" : "English"],
    datetime: [L("日期与时间", "Date & Time"), "datetime", ""],
    test: [L("测试", "Test"), "test", ""],
    log: [L("日志", "Logs"), "log", onOff(state.logOn)],
    about: [L("关于", "About"), "about", ""],
    net: [L("网络设置", "Network settings"), "wifi", ""],
  };
}
const U_GROUPS = [["连接", "Connections", ["wifi", "bt", "cell", "pager"]], ["显示", "Display", ["theme", "font", "light", "screen"]],
  ["使用偏好", "Preferences", ["haptic", "incoming", "keys", "talk", "power", "lang"]], ["系统", "System", ["datetime", "test", "log", "about"]]];
// 2.0.90：使用偏好里加「来电」（国内 4G 通话版才有），系统里加「日期与时间」。两页的内容在 upstream.js。
// 测试与 v2 共用 settingsTab；首页用 "home"。
function settingsTabs() { return Object.keys(uTabs()).filter((id) => id !== "net"); }

function settingsHome() {
  const tabs = uTabs();
  return U_GROUPS.map(([zh, en, ids]) => `<h4 class="u-cap">${L(zh, en)}</h4>${uGroup(ids.map((id) =>
    uRow(tabs[id][0], esc(tabs[id][2]), `data-u-tab="${id}"`, uIcon(id))).join(""))}`).join("");
}

function settingsPane() {
  const id = state.settingsTab;
  const zh = state.lang !== "en";
  if (id === "home" || !uTabs()[id]) return settingsHome();
  if (id === "wifi") {
    const top = uGroup(uToggle("Wi-Fi", state.link === "wifi" && state.wifiOn !== false, "data-u-wifi"));
    if (state.link !== "wifi") return top;
    if (state.wifiOn === false) return `${top}<p class="u-hint">${L("Wi-Fi 已关闭", "Wi-Fi is off.")}</p>`;
    const saved = WIFI.filter((w) => w.saved), fresh = WIFI.filter((w) => !w.saved);
    const head = (text, btn) => `<div class="u-listhead"><span>${text}</span>${btn || ""}</div>`;
    return `${top}${head(L(`已保存（${saved.length}）`, `Saved (${saved.length})`), `<button class="u-mini" data-wscan>${L("刷新", "Refresh")}</button>`)}
      ${uGroup(saved.map((w, i) => `<div class="u-row still"><span class="u-t">${i === 0 ? L(`${w.ssid}（默认）`, `${w.ssid} (default)`) : w.ssid}</span><button class="u-mini">${L("置顶", "Default")}</button><button class="u-mini" data-wdel="${w.ssid}">${L("删除", "Delete")}</button></div>`).join(""))}
      ${head(L(`未保存（${fresh.length}）`, `Unsaved (${fresh.length})`))}${uGroup(fresh.map((w) => uRow(w.ssid, "", `data-wjoin="${w.ssid}"`)).join(""))}`;
  }
  if (id === "cell") {
    // 2.0.93：切卡不需要重启，后台异步切换，toast 反馈；关闭 / 未连接网络图标有区分
    const active = state.link === "4G" && state.cellOn !== false;
    return uGroup(uToggle(L("蜂窝网络", "Cellular network"), active, "data-u-cell"))
      + (active ? uSec(L("SIM 卡", "SIM"), uRadios([["ext", L("外置卡", "External SIM")], ["int", L("内置卡", "Internal SIM")]], state.sim, "data-sim"),
          L("切换 SIM 卡无需重启，设备在后台重新注册网络。", "Switching SIM cards does not require a restart; the device re-registers in the background.")) : "");
  }
  if (id === "net") {
    // 从 Wi-Fi 页进来的「网络设置」，返回回到 Wi-Fi 页（OpenNetworkMode / return_to_wifi）。
    const sim = state.link === "4G" ? uSec(L("SIM 卡", "SIM"), uRadios([["ext", L("外置卡", "External SIM")], ["int", L("内置卡", "Internal SIM")]], state.sim, "data-sim")) : "";
    return uSec(L("连接方式", "Connection mode"), uRadios([["wifi", L("WiFi 上网", "Wi-Fi")], ["4G", L("4G 上网", "Cellular")]], state.link, "data-link"), L("切换 Wi-Fi / 4G 后，设备重新连接网络，无需重启。", "Switching between Wi-Fi and 4G reconnects without a restart."))
      + sim + uSec(L("网络信息", "Network information"), uGroup(uRow(L("网络信号", "Signal"), state.link === "wifi" ? "WiFi -52 dBm" : "4G CSQ 23") + uRow("ICCID：", "8986 0000 0000 0000 0000")));
  }
  if (id === "bt") {
    const desc = { 1: L("使用本机麦克风和扬声器", "Use the built-in microphone and speaker"), 2: L("连接蓝牙音箱或耳机播放声音", "Play audio through a Bluetooth speaker or headset"),
      3: L("接收手机等设备播放的声音", "Receive audio played by a phone or other device"), 5: L("向连接设备发送按键和语音", "Send keystrokes and voice to the connected device") }[state.btMode];
    const modes = [["1", L("本机音频", "Local audio")], ["2", L("蓝牙发送", "Bluetooth transmit")], ["3", L("蓝牙接收", "Bluetooth receive")], ["5", L("蓝牙键盘与语音", "Bluetooth keyboard & voice")]];
    return uGroup(uRow(L("蓝牙名称", "Bluetooth name"), esc(state.btName)) + uRow(L("蓝牙复位", "Bluetooth reset"), L("点击复位蓝牙芯片", "Tap to reset Bluetooth chip"), "data-btreset") + uRow(L("当前模式", "Current mode"), modes.find(([m]) => m === state.btMode)[1]))
      + uSec(L("模式切换", "Mode selection"), uRadios(modes, state.btMode, "data-btmode"), desc)
      + (state.btMode === "2" ? `<button class="u-btn" data-btdevices>${L("蓝牙设备管理", "Bluetooth device manager")}</button>${state.btDevices ? `<div class="u-group"><p class="u-hint">${t("noDevice")}</p><button class="u-mini" data-btscan>${t("scanDev")}</button></div>` : ""}` : "");
  }
  if (id === "pager") {
    return uSec(L("翻页器设置", "Page turner settings"), uGroup(uToggle(L("自动连接翻页器", "Auto-connect page turner"), state.pagerAuto, "data-u-pagerauto")), L("自动寻找附近翻页器，未找到时自动关闭", "Searches for nearby page turners and turns off if none is found."))
      + uGroup(uRow(L("当前连接", "Current connection"), state.pagerOn ? "PageTurner-A" : L("未连接", "Not connected")) + uRow(L("设备管理", "Devices"), "", 'data-go="pager"'));
  }
  if (id === "theme") {
    return uSec(L("首页样式", "Home style"), uRadios([["white", L("纯白背景", "White background")], ["gray", L("网点灰底", "Dotted gray")], ["border", L("黑色描边", "Black border")], ["slash", L("斜切棋盘", "Slash grid")], ["pixel", L("像素视界", "Pixel Vision")]], state.theme, "data-theme"));
  }
  if (id === "font") {
    // settings_font_tab.cc：「可用字体」= 默认字体 + SD 卡 fonts_ttf 里的 TTF；点一项先预览，「应用」才换。
    if (state.fontPreview !== undefined && state.fontPreview !== null) {
      const fam = (SYSTEM_FONTS.find((f) => f[0] === state.fontPreview) || SYSTEM_FONTS[0])[3];
      return `<div class="u-pv"><div class="u-preview"><p style='font-family:${fam}'>${L("山川湖海，万物有声。<br>阅读，让每一刻更从容。<br>0123456789&nbsp;&nbsp;ABCDEFG<br>设置 · 首页 · 返回", "The world is full of stories.<br>Make time for a little reading.<br>0123456789&nbsp;&nbsp;ABCDEFG<br>Settings · Home · Back")}</p></div>
        <button class="u-btn on" data-u-font-apply>${L("应用", "Apply")}</button></div>`;
    }
    return uSec(L("可用字体", "Available fonts"), uGroup(SYSTEM_FONTS.map(([file]) => `<button class="u-row u-radio${state.systemFont === file ? " on" : ""}" data-u-font="${file}"><span class="u-t">${esc(systemFontName(file))}</span><i class="u-dot"></i><i class="u-chev"></i></button>`).join("")))
      // 2.0.90：缺字时怎么补字库的说明入口
      + uSec(L("补全官方字体说明", "Official font guide"), uGroup(uRow(L("操作说明", "Instructions"), "", "data-u-fontguide")));
  }
  if (id === "light") {
    return uSec(L("前光", "Frontlight"), uRadios([["cool", L("冷光", "Cool")], ["warm", L("暖光", "Warm")], ["both", L("双色", "Dual")], ["off", L("关闭", "Off")]], state.light, "data-light"))
      + `<section class="u-sec"><p class="u-body">${L(`亮度：${state.brightness}`, `Brightness: ${state.brightness}`)}</p><div class="u-slider"><button data-bright="-">-</button><i><b style="width:${state.brightness}%"></b><em style="left:${state.brightness}%"></em></i><button data-bright="+">+</button></div></section>`;
  }
  if (id === "screen") {
    const hint = { clear: L("细节更清晰，残影更少。", "Sharper detail, less ghosting."), balanced: L("兼顾画质与速度，可能加重残影。", "Balances quality and speed; may add ghosting."), fast: L("保留灰阶，响应更快；可能加重残影。", "Keeps gray levels and responds faster; may add ghosting.") }[state.refresh];
    const depth = state.vcomRead
      ? uSec(L("黑色深度", "Black depth"), uGroup(uRow("VCOM", `${state.vcom} mV`)))
      : uSec(L("黑色深度", "Black depth"), uRadios([["standard", L("默认", "Default")], ["medium", L("中", "Medium")], ["deep", L("强", "Strong")]], state.blackDepth, "data-black-depth"),
        L("提高黑色深度可能影响屏幕寿命，并增加底色变化风险，建议优先使用默认档。", "Higher black depth may shorten panel life and shift the background tone. Prefer Default."));
    return uSec(L("刷新模式", "Refresh mode"), uRadios([["clear", L("清晰", "Clear")], ["balanced", L("均衡", "Balanced")], ["fast", L("快速", "Fast")]], state.refresh, "data-refresh"), hint)
      + uSec(L("全刷间隔", "Full refresh interval"), uRadios([10, 15, 20].map(n => [n, L(`${n} 次`, `${n} updates`)]), state.refreshCount, "data-refresh-count"))
      + uSec(L("切换界面", "Screen transition"), uRadios([["direct", L("直接刷新", "Direct refresh")], ["wipe", L("推白翻页", "White wipe")]], state.screenEffect, "data-screen-effect")) + depth;
  }
  if (id === "haptic") {
    return uSec(L("震动开关", "Haptic switch"), uGroup(uToggle(L("震动反馈", "Haptic feedback"), state.haptic === "on", "data-u-haptic")))
      + uSec(L("震动强度", "Intensity"), uRadios([["low", L("弱", "Weak")], ["mid", L("中", "Medium")], ["high", L("强", "Strong")]], state.hapticLevel, "data-hlevel"));
  }
  if (id === "keys") {
    // settings_keys.cc SettingsKeysBuild：手势开关、功能说明、七个键、恢复默认。
    return uSec(L("手势开关", "Gesture switch"), uGroup(uToggle(L("手势识别", "Gesture recognition"), state.gestures, "data-u-gesture")))
      + uSec(L("功能自定义说明", "Customization guide"), uGroup(uRow(L("功能说明", "Function help"), "", "data-u-keyhelp")), L("一些按键自定义功能时需要注意的事项", "Notes on customizing key functions."))
      + uSec(L("自定义功能", "Custom functions"), uGroup(KEY_ORDER.map((k) => uRow(L(KEY_NAMES[k][0], KEY_NAMES[k][1]), "", `data-u-keyedit="${k}"`)).join("")))
      + uSec(L("恢复默认设置", "Restore defaults"), uGroup(uRow(L("重置按键功能", "Reset key functions"), "", "data-u-keyreset")));
  }
  if (id === "talk") {
    // settings_conversation_tab.cc：语音设置（语音播报开关）+ 云服务（只显示当前那一家，不能选）。2.0.90 起没有小智。
    // 自建、网关、配对码、问答 / 通话只在新设计里。
    const cloud = { baiwen: L("百问AI", "Baiwen AI"), yunxin: L("网易AI", "NetEase AI") }[officialProvider()];
    return uSec(L("语音设置", "Speech settings"), uGroup(uToggle(L("语音播报", "Voice playback"), state.tts, "data-u-tts")))
      + uSec(L("云服务", "Cloud service"), uGroup(uRow(cloud)));
  }
  if (id === "power") {
    // settings_power_tab.cc：空闲 CPU 频率、空闲保网、待机自动关机（2.0.83 四档）、充电电流、浅睡待机（只显示）。
    return uSec(L("CPU 模式", "CPU mode"), uRadios([["saving", L("省电模式", "Power saving")], ["normal", L("正常模式", "Normal")], ["performance", L("性能模式", "Performance")]], state.cpuMode, "data-cpu-mode"))
      + uSec(L("空闲保网", "Keep network when idle"), uRadios([["30", L("30 秒", "30 s")], ["60", L("60 秒", "60 s")], ["120", L("120 秒", "120 s")], ["0", L("永不", "Never")]], state.netGrace, "data-grace"), L("无联网需求后继续保持联网的时间", "Time to stay online after network access is no longer needed"))
      + uSec(L("待机自动关机", "Power off in standby"), uRadios([["1800", L("30 分钟", "30 min")], ["3600", L("1 小时", "1 hour")], ["10800", L("3 小时", "3 hours")], ["86400", L("24 小时", "24 hours")]], state.standbyOff, "data-u-standbyoff"), L("待机累计达到时长后自动关机", "Powers off after the total time in standby"))
      + uSec(L("充电电流", "Charge current"), uRadios([["500", "500 mA"], ["1000", "1000 mA"], ["1500", "1500 mA"]], state.chargeMa, "data-charge"))
      + uSec(L("浅睡待机", "Light sleep"), uGroup(uRow(L("5 分钟", "5 min"))), L("无操作 5 分钟 后进入浅睡待机", "Enters light sleep after 5 min of inactivity"));
  }
  if (id === "lang") {
    // 2.0.93：「语言与城市」→「语言」，城市设置在固件里移到了语言页内但设置首页摘要里仍然拼城市
    return uSec(L("系统语言", "System language"), uRadios([["zh", "简体中文"], ["en", "English"]], state.lang, "data-lang"));
  }
  if (id === "incoming") return incomingPane();
  if (id === "datetime") return dateTimePane();
  if (id === "test") return diagnosticPane();
  if (id === "log") {
    return uSec(L("日志设置", "Log settings"), uGroup(uToggle(L("采集运行日志", "Collect logs"), state.logOn, "data-u-log") + uRow(L("本地日志", "Local logs"), state.logOn ? "1" : "—") + uRow(L("最近更新时间", "Last updated"), state.logOn ? "10:48" : "—")))
      + uSec(L("日志操作", "Log actions"), uGroup(uRow(L("上传日志", "Upload logs"), "", "data-u-logup") + uRow(L("清除日志", "Clear logs"), "", "data-u-logclear")));
  }
  // 关于：设备信息，点固件版本检测更新。
  return uSec(L("设备信息", "Device information"), uGroup([
    uRow(L("设备型号", "Device model"), "metalio-e-ink4-plus"), uRow(L("芯片型号", "Chip"), "ESP32-S31"), uRow(L("CPU 核心", "CPU cores"), L("2 核", "2 cores")),
    uRow(L("固件版本", "Firmware version"), `v${UPSTREAM.prototypeVersion}`, "data-u-ota"), uRow(L("编译时间", "Build time"), "Nov 27 2026 20:31:05"),
    uRow(L("MAC 地址", "MAC"), "00:00:00:00:00:00"), uRow(L("Flash 容量", "Flash"), "16 MB"), uRow(L("PSRAM 总大小", "PSRAM"), "16 MB")].join("")), `<span class="u-proto">${prototypeVersionLabel()}</span>`);
}

function uDialog(text, buttons) {
  return `<div class="u-mask"><div class="u-dialog"><p>${text}</p><div>${buttons}</div></div></div>`;
}
function settings() {
  const tabs = uTabs();
  const home = state.settingsTab === "home" || !tabs[state.settingsTab];
  let title = home ? L("设置", "Settings") : tabs[state.settingsTab][0];
  if (state.settingsTab === "font" && state.fontPreview !== undefined && state.fontPreview !== null) title = esc(systemFontName(state.fontPreview));
  if (state.settingsTab === "test" && state.diagnostic) title = tabs.test[0];
  if (officialLeafTitle()) title = officialLeafTitle();
  const dialog = state.uDialog === "keyreset" ? uDialog(L("恢复默认设置", "Restore default settings"), `<button data-u-dialog="cancel">${L("取消", "Cancel")}</button><button data-u-dialog="keyreset">${L("恢复默认", "Restore defaults")}</button>`) : state.uDialog === "net-switch" ? uDialog(L("切换联网方式，设备将重新连接网络。", "Changing the connection mode will reconnect the network."), `<button data-u-dialog="cancel">${L("取消", "Cancel")}</button><button data-u-dialog="net-switch">${L("确定", "Confirm")}</button>`) : "";
  const help = state.uKeyHelp ? keyHelpOverlay() : state.uFontGuide ? fontGuideOverlay() : "";
  return `${bar()}<div class="u-set" style='font-family:${systemFontFamily()}'><header class="u-head">${home ? "" : '<button class="u-back" data-u-back aria-label="返回"><i></i></button>'}<b>${title}</b></header>
    <div class="u-pane" data-u-pane>${settingsPane()}</div><i class="u-sbar" hidden></i>${dialog}${help}</div>`;
}

// 功能说明：整屏白底上的圆角卡片，分页看，右上角 × 关闭（settings_keys.cc Help）。
function keyHelpOverlay() {
  const list = (local) => KEY_ACTIONS.filter(([a]) => ((kbit(a) & KA_LOCAL) !== 0) === local)
    .map(([, zh, en, dzh, den], i) => `<div class="u-help-item"><b>${i + 1}. ${L(zh, en)}</b><span>${L(dzh, den)}</span></div>`).join("");
  return `<div class="u-help"><div class="u-help-card"><div class="u-help-head"><b>${L("功能说明", "Function help")}</b><button data-u-keyhelp-close aria-label="关闭">×</button></div>
    <div class="u-help-body" data-u-helpbody><div><p class="u-help-title">${L("注意", "Note")}</p><p class="u-help-note">${keyNotes().replace(/\n/g, "<br>")}</p>
    <p class="u-help-sec">${L("全局功能", "Global functions")}</p>${list(false)}<p class="u-help-sec">${L("局部功能", "Page functions")}</p>${list(true)}</div></div></div></div>`;
}

// 按键编辑页：独立一屏（SettingsKeysCreate），返回回到「按键与手势」。
function keyedit() {
  const key = state.keyEdit || "boot";
  const long = Boolean(state.keyEditLong);
  const mask = keyGet(key, long);
  const opt = (a) => {
    const selected = a === KA.None ? mask === 0 : keyHas(mask, a);
    const ok = keyCanBind(key, long, keyCandidate(mask, a));
    return `<button class="u-opt${selected ? " on" : ""}${ok ? "" : " off"}" data-u-act="${a}"${ok ? "" : " aria-disabled=\"true\""}>${keyActionName(a)}</button>`;
  };
  const group = (local) => `<div class="u-card"><p>${local ? L("局部功能", "Page functions") : L("全局功能", "Global functions")}</p><div class="u-grid2">${KEY_ACTIONS.filter(([a]) => ((kbit(a) & KA_LOCAL) !== 0) === local).map(([a]) => opt(a)).join("")}</div></div>`;
  const dialog = state.uDialog === "share" ? uDialog(L("功能已被其他按键使用，是否共用？", "This function is already assigned. Share it?"), `<button data-u-dialog="cancel">${L("取消", "Cancel")}</button><button data-u-dialog="share">${L("仍然设置", "Assign anyway")}</button>`) : "";
  return `${bar()}<div class="u-keyedit"><button class="u-kehead" data-u-back><i></i><b>${L(KEY_NAMES[key][0], KEY_NAMES[key][1])}</b></button>
    <div class="u-card u-grid2 u-press"><button class="u-opt${long ? "" : " on"}" data-u-press="short">${L("短按", "Short press")}</button><button class="u-opt${long ? " on" : ""}" data-u-press="long">${L("长按", "Long press")}</button></div>
    ${group(false)}${group(true)}${dialog}</div>`;
}

function classicSettingsBack() {
  if (state.uDialog) { state.uDialog = ""; render(); return true; }
  if (state.uKeyHelp) { state.uKeyHelp = false; render(); return true; }
  if (state.uFontGuide) { state.uFontGuide = false; render(); return true; }
  if (state.settingsTab === "font" && state.fontPreview !== undefined && state.fontPreview !== null) { state.fontPreview = null; render(); return true; }
  if (state.settingsTab === "net") { state.settingsTab = "wifi"; state.uScroll = 0; flash(); render(); return true; }
  if (officialLeafBack()) return true;
  if (state.settingsTab !== "home") { state.settingsTab = "home"; state.uScroll = state.uHomeScroll || 0; flash(); render(); return true; }
  return false;
}
// 底部上页 / 下页：先整屏翻；已经在顶再按上页才返回（OnSettingsKey）。
function classicSettingsChin(dir) {
  if (state.uKeyHelp || state.uFontGuide) return void uHelpPage(dir);
  if (uPage(dir)) return;
  if (dir < 0) { if (!classicSettingsBack()) back(); return; }
  log("已经到这一页的底。");
}
function uPaneEl() { return panel.querySelector("[data-u-pane]"); }
function uPageTarget(el, from, dir) {
  const step = el.matches("[data-u-helpbody]") ? el.clientHeight : Math.round(el.clientHeight * 0.9);
  return Math.max(0, Math.min(el.scrollHeight - el.clientHeight, from + dir * step));
}
function uPage(dir) {
  const el = uPaneEl();
  if (!el) return false;
  const next = uPageTarget(el, el.scrollTop, dir);
  if (Math.abs(next - el.scrollTop) < 1) return false;
  el.scrollTop = next;
  state.uScroll = next;
  uShowBar(el);
  return true;
}
function uShowBar(el) {
  const sbar = panel.querySelector(".u-sbar");
  if (!sbar || !el) return;
  const track = el.clientHeight - 6, max = el.scrollHeight - el.clientHeight;
  const len = Math.max(14, track * track / (track + max));
  sbar.style.top = `${el.offsetTop + 3 + (track - len) * (max ? el.scrollTop / max : 0)}px`;
  sbar.style.height = `${len}px`;
  sbar.hidden = false;
  clearTimeout(uShowBar.timer);
  uShowBar.timer = setTimeout(() => { sbar.hidden = true; }, 1200);
}
function uHelpPage(dir) {
  const el = panel.querySelector("[data-u-helpbody]");
  if (!el) return;
  el.scrollTop = uPageTarget(el, el.scrollTop, dir);
  state.uHelpScroll = el.scrollTop;
}
// render() 之后恢复翻到的位置（每次重画 innerHTML 都会丢）。
function classicAfterRender() {
  const el = uPaneEl();
  if (el) el.scrollTop = state.uScroll || 0;
  const help = panel.querySelector("[data-u-helpbody]");
  if (help) help.scrollTop = state.uHelpScroll || 0;
}

function openUTab(id) {
  if (state.settingsTab === "home") state.uHomeScroll = uPaneEl()?.scrollTop || 0;
  state.settingsTab = id;
  state.uScroll = 0;
  state.diagnostic = "";
  state.fontPreview = null;
  officialLeafReset();
  flash();
  render();
}

// 官方设计设置页里新加的点按。touch.js 之前注册，处理到了就不再往下传。
panel.addEventListener("click", (e) => {
  if (isV2() || state.off || state.booting || state.standby) return;
  const t = e.target;
  const hit = (sel) => t.closest(sel);
  const done = () => { e.stopImmediatePropagation(); render(); };
  let el;
  if ((el = hit("[data-u-tab]"))) { e.stopImmediatePropagation(); return openUTab(el.dataset.uTab); }
  if (hit("[data-u-back]")) { e.stopImmediatePropagation(); return state.screen === "keyedit" ? back() : (classicSettingsBack() || back()); }
  if (hit("[data-u-wifi]")) {
    if (state.link === "4G") { state.pendingClassicLink = "wifi"; state.uDialog = "net-switch"; }
    else state.wifiOn = state.wifiOn === false;
    return done();
  }
  if (hit("[data-u-cell]")) {
    if (state.link === "wifi") { state.pendingClassicLink = "4G"; state.uDialog = "net-switch"; }
    else state.cellOn = state.cellOn === false;
    return done();
  }
  if (hit("[data-u-pagerauto]")) { state.pagerAuto = !state.pagerAuto; return done(); }
  if (hit("[data-u-haptic]")) { state.haptic = state.haptic === "on" ? "off" : "on"; return done(); }
  if (hit("[data-u-tts]")) { state.tts = !state.tts; return done(); }
  if (hit("[data-u-log]")) { state.logOn = !state.logOn; return done(); }
  if (hit("[data-u-logup]")) { e.stopImmediatePropagation(); return toast(state.logOn ? L("日志上传成功", "Logs uploaded") : L("没有可上传的日志", "No logs to upload")); }
  if (hit("[data-u-logclear]")) { e.stopImmediatePropagation(); return toast(L("日志已清除", "Logs cleared")); }
  if (hit("[data-u-ota]")) { e.stopImmediatePropagation(); return toast(L("当前已是最新版本", "Firmware is up to date")); }
  if ((el = hit("[data-u-standbyoff]"))) { state.standbyOff = Number(el.dataset.uStandbyoff); log(`待机自动关机改成 ${el.textContent.trim()}。`); return done(); }
  if (hit("[data-u-gesture]")) { state.gestures = !state.gestures; log(state.gestures ? "手势识别开：左右滑动翻页、返回。" : "手势识别关：左右滑动不再翻页。"); return done(); }
  if (hit("[data-u-keyhelp]")) { state.uKeyHelp = true; state.uHelpScroll = 0; return done(); }
  if (hit("[data-u-keyhelp-close]")) { state.uKeyHelp = false; return done(); }
  if (hit("[data-u-keyreset]")) { state.uDialog = "keyreset"; return done(); }
  if ((el = hit("[data-u-keyedit]"))) { e.stopImmediatePropagation(); state.keyEdit = el.dataset.uKeyedit; state.keyEditLong = false; return go("keyedit"); }
  if ((el = hit("[data-u-press]"))) { state.keyEditLong = el.dataset.uPress === "long"; return done(); }
  if ((el = hit("[data-u-act]"))) { e.stopImmediatePropagation(); return chooseKeyAction(Number(el.dataset.uAct)); }
  if ((el = hit("[data-u-dialog]"))) {
    const what = el.dataset.uDialog;
    if (what === "net-switch") { state.link = state.pendingClassicLink; state.cellOn = true; state.wifiOn = true; state.uDialog = ""; e.stopImmediatePropagation(); log(`切换到 ${state.link === "4G" ? "4G" : "Wi-Fi"}，设备后台重新注册网络（2.0.93 切联网方式不再重启）。`); return render(); }
    if (what === "keyreset") { keyReset(); toast(L("已恢复默认", "Defaults restored")); log("按键功能恢复默认（手势开关不变）。"); }
    if (what === "share" && state.uPending) { keySet(state.keyEdit, state.keyEditLong, state.uPending); log(`共用：${keyActionName(state.uPendingAction)}。`); }
    state.uDialog = ""; state.uPending = 0;
    return done();
  }
  if ((el = hit("[data-u-font]"))) { state.fontPreview = el.dataset.uFont; return done(); }
  if (hit("[data-u-font-apply]")) {
    state.systemFont = state.fontPreview || "";
    state.fontPreview = null;
    log(`系统字体换成「${systemFontName(state.systemFont)}」，整个界面跟着换。`);
    e.stopImmediatePropagation();
    return toast(L("已应用", "Applied"));
  }
});
// 选一个功能（settings_keys.cc Choose）：不能设的说明原因，别的键也在用就先问要不要共用。
function chooseKeyAction(a) {
  const key = state.keyEdit, long = Boolean(state.keyEditLong);
  const mask = keyGet(key, long);
  const next = keyCandidate(mask, a);
  if (next === mask) return;
  if (!keyCanSet(key, long, next)) {
    if (keyCanBind(key, long, next)) {
      const removesWake = keyHas(mask, KA.Wake) && !keyHas(next, KA.Wake);
      toast(removesWake ? L("请先将退出待机绑定到其它实体按键", "Assign exit standby to another physical key first.") : L("请先将关机绑定到其它按键", "Assign power off to another key first."));
    }
    return;
  }
  if (!keyHas(mask, a) && a !== KA.None && keyUsedElsewhere(key, long, a)) {
    state.uDialog = "share"; state.uPending = next; state.uPendingAction = a;
    return render();
  }
  keySet(key, long, next);
  log(`${L(KEY_NAMES[key][0], KEY_NAMES[key][1])}${long ? "长按" : "短按"}：${next ? KEY_ACTIONS.filter(([x]) => keyHas(next, x)).map(([x]) => keyActionName(x)).join(" + ") : "不执行操作"}。`);
  render();
}

// 纵滑由设置列表处理，横滑才受全局「手势识别」开关控制（screen_gesture.cc）。
let uSwipe = null;
let uSwipeEat = false;
panel.addEventListener("pointerdown", (e) => {
  if (!e.isPrimary || isV2() || blocked() || e.button) return;
  uSwipe = null;
  if (e.target.closest("input, select, textarea, [data-ime], .uk-root, .u-slider")) return;
  const pane = !state.uDialog && e.target.closest("[data-u-pane], [data-u-helpbody]");
  if (!pane && !state.gestures) return;
  uSwipe = { id: e.pointerId, x: e.clientX, y: e.clientY, pane, axis: null };
});
function uSwipePaneActive(s) {
  return s.pane && panel.contains(s.pane) && !isV2() && !blocked() && !state.uDialog;
}
panel.addEventListener("pointermove", (e) => {
  const s = uSwipe;
  if (!s || e.pointerId !== s.id || !uSwipePaneActive(s) || s.axis === "x") return;
  const dx = Math.abs(e.clientX - s.x), dy = e.clientY - s.y;
  const el = s.pane;
  if (!s.axis) {
    if (dx >= 6 && dx > Math.abs(dy) * 1.2) { s.axis = "x"; return; }
    if (Math.abs(dy) < 5 || Math.abs(dy) <= dx * 1.2) return;
    s.axis = "y";
    s.top = el.scrollTop;
    // Pointer positions are in viewport pixels; scrollTop is in unscaled device pixels.
    s.scale = el.getBoundingClientRect().height / el.offsetHeight || 1;
    panel.setPointerCapture(e.pointerId);
  }
  el.scrollTop = Math.max(uPageTarget(el, s.top, -1), Math.min(uPageTarget(el, s.top, 1), s.top - dy / s.scale));
});
function uSettleSwipe(s, dir) {
  const el = s.pane;
  const target = uPageTarget(el, s.top, dir);
  const behavior = matchMedia("(prefers-reduced-motion: reduce)").matches ? "instant" : "smooth";
  el.scrollTo({ top: target, behavior });
  if (el.matches("[data-u-helpbody]")) state.uHelpScroll = target;
  else state.uScroll = target;
}
panel.addEventListener("scroll", (e) => {
  if (e.target.matches?.("[data-u-pane]") && e.target.scrollHeight > e.target.clientHeight) uShowBar(e.target);
}, true);
panel.addEventListener("pointerup", (e) => {
  const s = uSwipe;
  if (!s || e.pointerId !== s.id) return;
  uSwipe = null;
  if (isV2() || blocked()) return;
  const dx = e.clientX - s.x, dy = e.clientY - s.y;
  const vertical = s.axis === "y" && uSwipePaneActive(s);
  const horizontal = s.axis !== "y" && state.gestures && Math.abs(dx) >= 31 && Math.abs(dx) >= Math.abs(dy) * 1.2;
  if (!vertical && !horizontal) return;
  uSwipeEat = true;
  setTimeout(() => { uSwipeEat = false; }, 0);
  if (vertical) {
    // 小幅拖动松手回到原页；滑到边缘也不会退出设置。
    uSettleSwipe(s, Math.abs(dy) < 24 ? 0 : (dy < 0 ? 1 : -1));
    return;
  }
  log(dx < 0 ? "左滑：下一页。" : "右滑：上一页 / 返回。");
  chin(dx < 0 ? 1 : -1);
});
function uCancelSwipe(e) {
  const s = uSwipe;
  if (!s || s.id !== e.pointerId) return;
  uSwipe = null;
  if (s.axis === "y" && uSwipePaneActive(s)) uSettleSwipe(s, 0);
}
panel.addEventListener("pointercancel", uCancelSwipe);
panel.addEventListener("lostpointercapture", (e) => { if (e.target === panel) uCancelSwipe(e); });
panel.addEventListener("click", (e) => {
  if (!uSwipeEat) return;
  uSwipeEat = false;
  e.stopImmediatePropagation();
  e.preventDefault();
}, true);
