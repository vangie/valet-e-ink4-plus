// Generated baseline identity is checked by tools/upstream/validate.py.
const UPSTREAM = Object.freeze({
  sourceVersion: "2.0.85",
  sourceCommit: "f9c15614146ff6258459992c47219f8f34b96c50",
  releaseVersion: "2.0.85",
  prototypeVersion: "2.0.85",
  prototypeBasis: "source-verified",
});
// 官方设计里的云服务：官方固件只有官方那一家（百问 / 网易，看版本），没有自建。
// 新设计里选了自建再切回官方设计，按百问画。
function officialProvider() {
  return state.provider === "agent" ? "baiwen" : state.provider;
}
function providerChoices() {
  return Object.entries(PROVIDERS).filter(([id]) => id === "baiwen" || id === "agent");
}
function prototypeVersionLabel() {
  return L(`原型 ${UPSTREAM.prototypeVersion} · 源码 ${UPSTREAM.sourceVersion}`,
    `Prototype ${UPSTREAM.prototypeVersion} · source ${UPSTREAM.sourceVersion}`);
}
function shakeSettings(options, field) {
  return field(L("晃动翻页", "Shake to turn"), options(
    [["off", L("关", "Off")], ["on", L("开", "On")]], state.shakeTurn ? "on" : "off", "data-shake-turn")) +
    field(L("晃动灵敏度", "Shake sensitivity"), options(
      ["1", "2", "3", "4", "5"].map(level => [level, level]), String(state.shakeLevel), "data-shake-level"));
}
function calibrationControls() {
  // 新设计：和别的切换一样用斜切框（选中的填黑）；官方设计照官方画
  if (typeof isV2 === "function" && isV2() && !state.vcomRead) {
    return v2Fld(L("黑色深度", "Black depth"), v2Seg([["light", L("浅", "Light")], ["standard", L("标准", "Standard")], ["deep", L("深", "Deep")]], state.blackDepth, "data-black-depth"),
      L("没读到屏幕的 VCOM，用黑色深度档位。", "No VCOM read from the panel; using the black depth level."));
  }
  if (state.vcomRead) return `<section class="calibration"><h3>VCOM</h3><p class="note">${L("已读取屏幕校准值", "Panel calibration loaded")} · ${state.vcom} mV</p></section>`;
  return `<section class="calibration"><h3>${L("黑色深度", "Black depth")}</h3>${opts([["light", L("浅", "Light")], ["standard", L("标准", "Standard")], ["deep", L("深", "Deep")]], state.blackDepth, "data-black-depth")}<p class="note">${L("未读取到 VCOM，使用黑色深度档位。", "VCOM unavailable; choose a black depth preset.")}</p></section>`;
}

// 设置 → 测试（官方设计）。2.0.85 settings_test_tab.cc：「测试模式」六项、「系统操作」关机和重启。
// 网络信号挪到了 Wi-Fi → 网络设置 → 网络信息。
const DIAGNOSTICS = [["auto", "自动测试", "Auto test"], ["touch", "触摸测试", "Touch test"], ["battery", "电池测试", "Battery test"],
  ["aging", "老化测试", "Aging test"], ["display", "显示测试", "Display test"], ["margin", "UI调节", "UI adjustment"]];
function diagnosticPane() {
  const name = (id) => { const d = DIAGNOSTICS.find(([x]) => x === id); return d ? L(d[1], d[2]) : L("UI 测试", "UI test"); };
  const wifi = state.wifiTest ? `<div class="mask"><div class="dialog"><b>Wi-Fi ${L("测试", "test")}</b><p>Metalio-Home · ${L("连接成功（模拟）", "Connected (demo)")}</p><button data-wifi-test-close>${L("关闭并返回测试", "Close and return")}</button></div></div>` : "";
  if (state.diagnostic) {
    const auto = state.diagnostic === "auto";
    return `<section class="u-sec"><h4>${esc(name(state.diagnostic))}</h4><div class="u-group">
      ${auto ? `${uRow("VCOM", state.vcomRead ? state.vcom + " mV" : L("未读取", "Unavailable"))}${uRow(L("蓝牙芯片版本", "Bluetooth firmware"), "BH1098 " + state.bluetoothVersion)}${uRow("SD", "12.4 / 29.1 GB")}
        ${uRow(L("查询 VCOM（模拟）", "Query VCOM (demo)"), "", "data-vcom-query")}${uRow(L("UI 测试", "UI test"), "", 'data-diagnostic="ui"')}${uRow(L("Wi-Fi 测试", "Wi-Fi test"), "", "data-wifi-test")}`
        : uRow(L("模拟数据，不执行硬件测试", "Simulated values; no hardware test runs"), "")}
      ${uRow(L("返回测试列表", "Back to tests"), "", "data-diagnostic-close")}</div>
      <p class="u-hint">${L("使用屏幕与机身按键检查布局，返回后保留设置。", "Check the layout and device keys. Settings remain on return.")}</p></section>${wifi}`;
  }
  return `<section class="u-sec"><h4>${L("测试模式", "Test modes")}</h4><div class="u-group">${DIAGNOSTICS.map(([id]) => uRow(name(id), "", `data-diagnostic="${id}"`)).join("")}</div></section>
    <section class="u-sec"><h4>${L("系统操作", "System actions")}</h4><div class="u-group">${uRow(L("关机", "Power off"), "", "data-device-off")}${uRow(L("重启", "Restart"), "", "data-device-restart")}</div></section>${wifi}`;
}
function closeDiagnosticOverlay() {
  if (state.wifiTest) { state.wifiTest = false; render(); return true; }
  if (state.diagnostic && state.screen === "settings") { state.diagnostic = ""; render(); return true; }
  return false;
}

// ── 按键自定义（2.0.84 起，2.0.85 可同时设全局和局部功能）──────────────────
// 照 infra/storage/key_bindings.{h,cc} 和 ui/apps/settings/settings_keys.cc。
// 动作编号就是固件的 BindingAction，掩码位 = 1 << 编号；None 没有位。
const KA = { None: 0, FullRefresh: 1, Back: 2, Home: 3, VolumeUp: 4, VolumeDown: 5, VolumeMax: 6, VolumeMin: 7,
  LightUp: 8, LightDown: 9, Standby: 10, Wake: 11, Mute: 12, Light: 13, OpenAi: 14, Record: 15,
  ReaderSettings: 16, Interrupt: 17, Previous: 18, Next: 19, Shutdown: 20 };
const KA_COUNT = 21;
const kbit = (a) => (a === KA.None ? 0 : 1 << a);
const KA_LOCAL = kbit(KA.OpenAi) | kbit(KA.Record) | kbit(KA.ReaderSettings) | kbit(KA.Interrupt) | kbit(KA.Previous) | kbit(KA.Next);
const KA_ALL = ((1 << KA_COUNT) >>> 0) - 2;
// settings_keys.cc kActions 的顺序和文案（名称、功能说明）。
const KEY_ACTIONS = [
  [KA.None, "不执行操作", "No action", "不执行操作。", "Do nothing."],
  [KA.FullRefresh, "全刷", "Full refresh", "全屏刷新一次，清除残影。", "Refresh the screen to clear ghosting."],
  [KA.Back, "返回", "Back", "返回上一层或关闭当前弹窗。", "Go back one level or close the dialog."],
  [KA.Home, "回到首页", "Go to Home", "回到系统首页。", "Return to Home."],
  [KA.VolumeUp, "音量＋", "Volume up", "增加媒体音量。", "Increase media volume."],
  [KA.VolumeDown, "音量－", "Volume down", "降低媒体音量。", "Decrease media volume."],
  [KA.VolumeMax, "最大音量", "Maximum volume", "设为最大音量。", "Set media volume to maximum."],
  [KA.VolumeMin, "最小音量", "Minimum volume", "设为最小音量。", "Set media volume to minimum."],
  [KA.LightUp, "前光调亮", "Brighter", "提高前光亮度。", "Increase frontlight brightness."],
  [KA.LightDown, "前光调暗", "Dimmer", "降低前光亮度。", "Decrease frontlight brightness."],
  [KA.Standby, "进入待机", "Enter standby", "让设备进入待机。", "Put the device into standby."],
  [KA.Wake, "退出待机", "Exit standby", "退出待机，恢复使用。", "Wake the device from standby."],
  [KA.Mute, "静音开关", "Toggle mute", "切换静音，关闭静音时恢复原音量。", "Mute or restore the previous volume."],
  [KA.Light, "前光开关", "Toggle frontlight", "切换前光，开启时恢复原亮度。", "Turn the frontlight off or restore its brightness."],
  [KA.Shutdown, "关机", "Power off", "关闭设备；再次开机使用电源键。", "Power off; turn on with the power key."],
  [KA.Previous, "上一页", "Previous page", "查看上一页，按住可连续翻页。", "Go to the previous page; hold to repeat."],
  [KA.Next, "下一页", "Next page", "查看下一页，按住可连续翻页。", "Go to the next page; hold to repeat."],
  [KA.OpenAi, "快捷进入AI应用", "Open AI app", "从首页或阅读页打开 AI 应用。", "Open AI from Home or reading."],
  [KA.Record, "按住录音", "Hold to record", "在 AI 页面按住说话，松开结束。", "Hold to speak on an AI page; release to finish."],
  [KA.ReaderSettings, "阅读设置", "Reading settings", "在正文中展开或收起阅读设置。", "Show or hide settings while reading a book."],
  [KA.Interrupt, "打断播报", "Stop speaking", "停止助手当前播报，回到待命。", "Stop assistant speech and return to idle."],
];
// BindingKey 的编号、设置页列表顺序（kKeyOrder）、按键名（kKeyNames），以及模拟器里对应的键。
const BKEY = { boot: 0, power: 1, volUp: 2, volDown: 3, prev: 4, next: 5, home: 6 };
const KEY_ORDER = ["volUp", "volDown", "boot", "power", "prev", "next", "home"];
const KEY_NAMES = { boot: ["BOOT键", "BOOT key"], power: ["电源键", "Power key"], volUp: ["音量加键", "Volume up key"],
  volDown: ["音量减键", "Volume down key"], prev: ["底部上页键", "Bottom previous key"], next: ["底部下页键", "Bottom next key"], home: ["Home键", "Home key"] };
const SIM_KEY_TO_BINDING = { ai: "boot", power: "power", "vol-up": "volUp", "vol-down": "volDown", prev: "prev", next: "next", menu: "home" };
const KEY_DEFAULTS = {
  boot: [kbit(KA.ReaderSettings) | kbit(KA.Interrupt), kbit(KA.OpenAi) | kbit(KA.Record)],
  power: [kbit(KA.Standby) | kbit(KA.Wake), kbit(KA.Shutdown)],
  volUp: [kbit(KA.VolumeUp), kbit(KA.VolumeMax)],
  volDown: [kbit(KA.VolumeDown), kbit(KA.VolumeMin)],
  prev: [kbit(KA.Back) | kbit(KA.Previous), 0],
  next: [kbit(KA.Next), 0],
  home: [kbit(KA.Back), kbit(KA.Home)],
};
function keyNotes() { return L("退出待机仅支持实体键短按，底部按键和长按不可设置。\n退出待机和关机须保留按键绑定。\n按住录音仅支持非电源键长按。\n更换必留功能前，先绑定其他按键。\n全局与局部功能可同时设置，适用页面优先执行局部功能，其他页面执行全局功能。\n再次选择可取消该功能，“不执行操作”清空当前短按或长按绑定。",
  "Exit standby requires a physical key's short press; bottom keys and long presses are unavailable.\nKeep bindings for exit standby and power off.\nHold to record requires a non-power key's long press.\nAssign a replacement before removing a required binding.\nGlobal and page functions can coexist. Page functions take priority on supported pages; other pages use the global function.\nSelect again to remove a function; No action clears this press assignment."); }

function keyConfig() {
  if (!state.keyBindings) state.keyBindings = JSON.parse(JSON.stringify(KEY_DEFAULTS));
  return state.keyBindings;
}
function keyGet(key, long) { return (state.keyBindings || KEY_DEFAULTS)[key][long ? 1 : 0]; }
function keyIsDefault(key, long) { return keyGet(key, long) === KEY_DEFAULTS[key][long ? 1 : 0]; }
function keyHas(mask, a) { return (mask & kbit(a)) !== 0; }
// ConflictingActions：同一作用范围（全局 / 局部）里互斥，成对的（待机+退出待机、进 AI+录音、阅读设置+打断）可以共存。
function keyConflicts(a) {
  const bit = kbit(a);
  let compatible = bit;
  for (const pair of [kbit(KA.Standby) | kbit(KA.Wake), kbit(KA.OpenAi) | kbit(KA.Record), kbit(KA.ReaderSettings) | kbit(KA.Interrupt)]) {
    if (pair & bit) compatible |= pair;
  }
  const group = (bit & KA_LOCAL) ? KA_LOCAL : (KA_ALL & ~KA_LOCAL);
  return group & ~compatible;
}
function keyCandidate(current, a) {
  if (a === KA.None) return 0;
  const bit = kbit(a);
  return (current & bit) ? current & ~bit : ((current & ~keyConflicts(a)) | bit) >>> 0;
}
// ValidateBinding：录音只能非电源键长按；退出待机只能实体键（BOOT、电源、音量）短按。
function keyCanBind(key, long, mask) {
  for (let a = 1; a < KA_COUNT; a++) if ((mask & kbit(a)) && (mask & keyConflicts(a))) return false;
  if (keyHas(mask, KA.Record) && (!long || key === "power")) return false;
  return !keyHas(mask, KA.Wake) || (!long && BKEY[key] < BKEY.prev);
}
// Validate：整套配置里必须还有退出待机和关机。
function keyCanSet(key, long, mask) {
  let wake = false, shutdown = false;
  for (const k of KEY_ORDER) for (const l of [false, true]) {
    const m = k === key && l === long ? mask : keyGet(k, l);
    if (!keyCanBind(k, l, m)) return false;
    wake ||= keyHas(m, KA.Wake);
    shutdown ||= keyHas(m, KA.Shutdown);
  }
  return wake && shutdown;
}
function keyUsedElsewhere(key, long, a) {
  return KEY_ORDER.some((k) => [false, true].some((l) => !(k === key && l === long) && keyHas(keyGet(k, l), a)));
}
function keySet(key, long, mask) { keyConfig()[key][long ? 1 : 0] = mask; }
function keyReset() { state.keyBindings = null; }
function keyActionName(a) { const x = KEY_ACTIONS.find((r) => r[0] === a); return x ? L(x[1], x[2]) : ""; }

// 实体键改了绑定以后才走这里；默认绑定照旧走 keys.js / keys2.js 里原来的处理。
// 照 binding_dispatch.cc 的 Execute：局部功能只在适用的页面生效，其余落到全局功能。
function bindingCustom(simKey, long) {
  if (isV2() || !state.keyBindings) return false;
  const key = SIM_KEY_TO_BINDING[simKey];
  return key ? !keyIsDefault(key, long) : false;
}
function bindingDispatch(simKey, long) {
  const key = SIM_KEY_TO_BINDING[simKey];
  let mask = keyGet(key, long);
  if (long && mask === 0) mask = keyGet(key, false) & (kbit(KA.Previous) | kbit(KA.Next));
  const name = L(KEY_NAMES[key][0], KEY_NAMES[key][1]);
  if (state.standby) {
    if (keyHas(mask, KA.Shutdown)) return powerLong();
    if (!long && keyHas(mask, KA.Wake)) return powerClick();
    return log(`${name}${long ? "长按" : "短按"}：待机时这个键没有退出待机。`);
  }
  const ai = state.screen === "ai";
  log(`${name}${long ? "长按" : "短按"}：按自定义绑定执行。`);
  if (keyHas(mask, KA.Record) && ai) return startListening();
  if (keyHas(mask, KA.OpenAi) && !ai && ["home", "detail", "shelf", "book", "reader"].includes(state.screen)) {
    go("ai");
    if (keyHas(mask, KA.Record) && held(simKey)) startListening();
    return;
  }
  if (keyHas(mask, KA.ReaderSettings) && state.screen === "reader") { state.sheet = !state.sheet; if (typeof state.sheetTab !== "number") state.sheetTab = 3; return render(); }
  if (keyHas(mask, KA.Interrupt) && ai) return state.live ? interruptLive() : abortSpeaking();
  if (keyHas(mask, KA.Back) && keyHas(mask, KA.Previous)) return long ? chinLong(-1) : chin(-1);
  if (keyHas(mask, KA.Previous) || keyHas(mask, KA.Next)) {
    const dir = keyHas(mask, KA.Previous) ? -1 : 1;
    if (readingActive() || state.screen === "settings" || state.screen === "home") return long ? chinLong(dir) : chin(dir);
  }
  if (keyHas(mask, KA.Back)) return menuClick();
  if (keyHas(mask, KA.Home)) return goHome();
  if (keyHas(mask, KA.Shutdown)) return powerLong();
  if (keyHas(mask, KA.Standby)) return powerClick();
  if (keyHas(mask, KA.FullRefresh)) { flash(); return toast(L("全刷", "Full refresh")); }
  if (keyHas(mask, KA.Light)) { state.light = state.light === "off" ? "both" : "off"; return toast(state.light === "off" ? L("前光关闭", "Light off") : L("前光开启", "Light on")); }
  if (keyHas(mask, KA.LightUp) || keyHas(mask, KA.LightDown)) {
    state.brightness = Math.max(0, Math.min(100, state.brightness + (keyHas(mask, KA.LightUp) ? 10 : -10)));
    return toast(L(`亮度 ${state.brightness}`, `Brightness ${state.brightness}`));
  }
  let v = state.volume;
  if (keyHas(mask, KA.VolumeMax)) v = 100;
  if (keyHas(mask, KA.VolumeMin)) v = 0;
  if (keyHas(mask, KA.VolumeUp)) v = Math.min(100, v + 10);
  if (keyHas(mask, KA.VolumeDown)) v = Math.max(0, v - 10);
  if (keyHas(mask, KA.Mute)) {
    if (v > 0) { state.unmuted = v; v = 0; } else v = state.unmuted || 50;
    state.volume = v;
    return render();
  }
  if (v !== state.volume) { state.volume = v; return toast(`音量 ${v}`); }
  if (!mask) log(`${name}：不执行操作。`);
}
