// Generated baseline identity is checked by tools/upstream/validate.py.
const UPSTREAM = Object.freeze({
  sourceVersion: "2.0.93",
  sourceCommit: "72f5531fdd5e9a30fecb3559c438a1bcbcf5b03d",
  releaseVersion: "2.0.93",
  prototypeVersion: "2.0.93",
  prototypeBasis: "source-verified",
  // 2.0.91–2.0.93 合入同一个源码提交（72f5531f）；awaitingSource 现在为空。
  awaitingSource: Object.freeze([]),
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
  ReaderSettings: 16, Interrupt: 17, Previous: 18, Next: 19, Shutdown: 20, RejectCall: 21 };
const KA_COUNT = 22;
const kbit = (a) => (a === KA.None ? 0 : 1 << a);
const KA_LOCAL = kbit(KA.OpenAi) | kbit(KA.Record) | kbit(KA.ReaderSettings) | kbit(KA.Interrupt) | kbit(KA.Previous) | kbit(KA.Next) | kbit(KA.RejectCall);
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
  // 2.0.90：只有国内 4G 通话版有这一项（KeyBindingsActionSupported）；默认绑在电源键短按上。
  [KA.RejectCall, "拒接来电", "Decline incoming call", "振铃时拒接来电。来电设置中的「拒接后保持唤醒」默认开启；关闭后拒接并进入待机。其他状态执行同键的全局功能。",
    "Decline a ringing call. Stay awake after rejecting is enabled by default in Incoming call settings; turn it off to enter standby after rejecting. Outside ringing, use the same key's global action."],
];
// BindingKey 的编号、设置页列表顺序（kKeyOrder）、按键名（kKeyNames），以及模拟器里对应的键。
const BKEY = { boot: 0, power: 1, volUp: 2, volDown: 3, prev: 4, next: 5, home: 6 };
const KEY_ORDER = ["volUp", "volDown", "boot", "power", "prev", "next", "home"];
const KEY_NAMES = { boot: ["BOOT键", "BOOT key"], power: ["电源键", "Power key"], volUp: ["音量加键", "Volume up key"],
  volDown: ["音量减键", "Volume down key"], prev: ["底部上页键", "Bottom previous key"], next: ["底部下页键", "Bottom next key"], home: ["Home键", "Home key"] };
const SIM_KEY_TO_BINDING = { ai: "boot", power: "power", "vol-up": "volUp", "vol-down": "volDown", prev: "prev", next: "next", menu: "home" };
const KEY_DEFAULTS = {
  boot: [kbit(KA.ReaderSettings) | kbit(KA.Interrupt), kbit(KA.OpenAi) | kbit(KA.Record)],
  power: [kbit(KA.Standby) | kbit(KA.Wake) | kbit(KA.RejectCall), kbit(KA.Shutdown)],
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

// 来电振铃时，绑了「拒接来电」的键先拒接（binding_dispatch.cc）；两个设计都一样，不管绑定改没改过。
function rejectCallKey(simKey, long) {
  const key = SIM_KEY_TO_BINDING[simKey];
  if (!phoneDemo.ringing || !key || !keyHas(keyGet(key, long), KA.RejectCall)) return false;
  phoneCallAction("reject");
  if (state.rejectAwake) log(`${L(KEY_NAMES[key][0], KEY_NAMES[key][1])}拒接了来电，留在亮屏。`);
  else { state.standby = true; log("「拒接后保持唤醒」关着：拒接以后进待机。"); render(); }
  return true;
}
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

// ── 官方 2.0.90（6ef40d7c）：日期与时间、来电设置、整屏通话页 ─────────────────────
// 这两页设置在固件里两个设计都由官方那一份代码画（settings_datetime_tab.cc、settings_incoming_tab.cc），
// Valet 只换了入口和外壳（真机 2026-12-14 看过），所以两个页签共用这里的一份。
// 时间是演示值：只在这一页里变，不改状态栏上的 10:48。
const DT_DEMO_UTC = Date.UTC(2026, 10, 17, 2, 48);
Object.assign(state, { autoTime: true, tzMin: 480, dtView: "", dtUtc: DT_DEMO_UTC,
  rejectAwake: true, ringVibe: true, ringtone: "", ringList: false,
  planBalance: 72,  // 2.0.93 下拉面板套餐余额（百分比，0–100）
});
// kTzOffsetsMinutes
const TZ_MINUTES = [-720, -660, -600, -570, -540, -480, -420, -360, -300, -240, -210, -180, -120, -60, 0, 60, 120, 180, 210, 240, 270,
  300, 330, 345, 360, 390, 420, 480, 525, 540, 570, 600, 630, 660, 720, 765, 780, 840];
// 「无」+ SD 卡铃声目录里的 mp3（演示用的两个文件名）
const RINGTONES = ["", "Marimba.mp3", "Old Phone.mp3"];
const pad2 = (n) => String(n).padStart(2, "0");
function tzLabel(min) {
  const a = Math.abs(min);
  return `UTC${min < 0 ? "-" : "+"}${pad2(Math.floor(a / 60))}:${pad2(a % 60)}${min === 480 ? ` (${L("北京时间", "Beijing time")})` : ""}`;
}
function dtFields() {
  const d = new Date(state.dtUtc + state.tzMin * 60000);
  return [d.getUTCFullYear(), d.getUTCMonth() + 1, d.getUTCDate(), d.getUTCHours(), d.getUTCMinutes()];
}
function dtNowText() {
  const [y, mo, d, h, mi] = dtFields();
  return state.lang === "en" ? `${y}-${pad2(mo)}-${pad2(d)} ${pad2(h)}:${pad2(mi)}` : `${y}年${pad2(mo)}月${pad2(d)}日 ${pad2(h)}:${pad2(mi)}`;
}
// OnStepClicked：越界绕回；日跟着年月收到当月最后一天。
function dtStep(field, delta) {
  const f = dtFields();
  const days = (y, m) => new Date(Date.UTC(y, m, 0)).getUTCDate();
  const min = [2000, 1, 1, 0, 0], max = [2099, 12, days(f[0], f[1]), 23, 59];
  f[field] += delta;
  if (f[field] < min[field]) f[field] = max[field];
  else if (f[field] > max[field]) f[field] = min[field];
  f[2] = Math.min(f[2], days(f[0], f[1]));
  state.dtUtc = Date.UTC(f[0], f[1] - 1, f[2], f[3], f[4]) - state.tzMin * 60000;
}
function ringName(file) { return file ? file.replace(/\.mp3$/i, "") : L("无", "None"); }
function dateTimePane() {
  if (state.dtView === "time") {
    const f = dtFields();
    const names = [L("年", "Year"), L("月", "Month"), L("日", "Day"), L("时", "Hour"), L("分", "Minute")];
    return uSec(L("设置日期与时间", "Set date & time"), uGroup(names.map((name, i) => `<div class="u-row still u-steprow"><span class="u-t">${name}</span>
      <button class="u-step" data-dt-step="${i}:-1" aria-label="${name} −">−</button><b class="u-stepv" data-dt-field="${i}">${i ? pad2(f[i]) : f[i]}</b>
      <button class="u-step" data-dt-step="${i}:1" aria-label="${name} +">+</button></div>`).join("")));
  }
  if (state.dtView === "tz") return uSec(L("设置时区", "Set time zone"), uRadios(TZ_MINUTES.map((m) => [m, tzLabel(m)]), state.tzMin, "data-dt-tz"));
  return uSec(L("时间", "Time"), uGroup(uRow(dtNowText()) + uToggle(L("自动校准时间", "Automatic date & time"), state.autoTime, "data-dt-auto")
      + uRow(L("设置日期与时间", "Set date & time"), "", 'data-dt-open="time"') + uRow(L("立即校准时间", "Sync time now"), "", "data-dt-sync")),
      L("设备可通过网络自动校准日期与时间", "The device can set the date and time automatically over the network"))
    + uSec(L("时区", "Time zone"), uGroup(uRow(tzLabel(state.tzMin)) + uRow(L("设置时区", "Set time zone"), "", 'data-dt-open="tz"')));
}
function incomingPane() {
  if (state.ringList) return uSec(L("可用铃声", "Available ringtones"), uRadios(RINGTONES.map((f) => [f, esc(ringName(f))]), state.ringtone, "data-ring"));
  return uSec(L("来电提醒", "Incoming call alerts"), uGroup(uToggle(L("拒接后保持唤醒", "Stay awake after rejecting"), state.rejectAwake, "data-ring-awake")
    + uToggle(L("来电震动", "Incoming vibration"), state.ringVibe, "data-ring-vibe")
    + uRow(L("来电铃声", "Ringtone"), esc(ringName(state.ringtone)), "data-ring-open")));
}
function officialLeaf() { return state.screen === "settings" ? (isV2() ? state.settingsScreen : state.settingsTab) : ""; }
// 子页返回：改时间 / 选时区 → 日期与时间；铃声列表 → 来电（SettingsDateTimeTab_Back / SettingsIncomingTab_Back）
function officialLeafBack() {
  const id = officialLeaf();
  if (id === "datetime" && state.dtView) { state.dtView = ""; state.uScroll = 0; flash(); render(); return true; }
  if (id === "incoming" && state.ringList) { state.ringList = false; state.uScroll = 0; flash(); render(); return true; }
  return false;
}
function officialLeafReset() { state.dtView = ""; state.ringList = false; }
function officialLeafTitle() {
  const id = officialLeaf();
  return id === "incoming" ? (state.ringList ? L("来电铃声", "Ringtone") : L("来电", "Incoming call")) : id === "datetime" ? L("日期与时间", "Date & Time") : "";
}
// 时区列表很长：打开时滚到当前那一行（SettingsScrollToListRow）；每次重画都要再滚一次。
function officialLeafScroll() {
  const pane = panel.querySelector("[data-u-pane], .v-pane"), row = pane && pane.querySelector(".u-radio.on");
  if (!row) return;
  const box = pane.getBoundingClientRect(), scale = box.height / pane.offsetHeight || 1;
  pane.scrollTop = Math.max(0, pane.scrollTop + (row.getBoundingClientRect().top - box.top) / scale - pane.clientHeight / 2);
  if (!isV2()) state.uScroll = pane.scrollTop;
}
panel.addEventListener("click", (e) => {
  if (state.off || state.booting || state.standby || state.screen !== "settings") return;
  const hit = (sel) => e.target.closest(sel);
  const done = () => { e.stopImmediatePropagation(); render(); };
  let el;
  if (hit("[data-dt-auto]")) {
    state.autoTime = !state.autoTime;
    if (state.autoTime) state.dtUtc = DT_DEMO_UTC;
    log(state.autoTime ? "自动校准时间：开。联网后自己对时。" : "自动校准时间：关。现在可以手动改日期和时间。");
    return done();
  }
  if ((el = hit("[data-dt-open]"))) {
    e.stopImmediatePropagation();
    if (el.dataset.dtOpen === "time" && state.autoTime) return toast(L("关闭自动校准后可设置", "Turn off automatic sync to set manually"));
    state.dtView = el.dataset.dtOpen; state.uScroll = 0; flash(); render();
    if (state.dtView === "tz") officialLeafScroll();
    return;
  }
  if (hit("[data-dt-sync]")) { e.stopImmediatePropagation(); state.dtUtc = DT_DEMO_UTC; log("立即校准时间：用网络时间对了一次。"); return toast(L("校准时间成功", "Time calibrated")); }
  if ((el = hit("[data-dt-step]"))) {
    const [field, delta] = el.dataset.dtStep.split(":").map(Number);
    dtStep(field, delta);
    log(`手动改时间：${dtNowText()}。`);
    return done();
  }
  if ((el = hit("[data-dt-tz]"))) {
    state.tzMin = Number(el.dataset.dtTz);
    log(`时区改成 ${tzLabel(state.tzMin)}，当地时间跟着变。`);
    done();
    return officialLeafScroll();
  }
  if (hit("[data-ring-awake]")) { state.rejectAwake = !state.rejectAwake; log(state.rejectAwake ? "按键拒接后留在亮屏。" : "按键拒接后直接进待机。"); return done(); }
  if (hit("[data-ring-vibe]")) { state.ringVibe = !state.ringVibe; return done(); }
  if (hit("[data-ring-open]")) { state.ringList = true; state.uScroll = 0; flash(); return done(); }
  if ((el = hit("[data-ring]"))) {
    state.ringtone = el.dataset.ring;
    log(state.ringtone ? `来电铃声选了「${ringName(state.ringtone)}」，真机会试听一遍。` : "来电铃声：无。");
    return done();
  }
});

// 整屏通话页（incoming_view.cc）。官方 2.0.90：来电、去电、通话中都是这一页；
// Valet 固件只有来电用它，去电还是自己的拨号页（phone_screen.cc IsFullscreenCall）。
// 头像 / 姓名 / 号码 / 状态在上，底部两个圆按钮：振铃时「拒接 · 接听」，其余「结束 · 拨号键盘」。
const INCOMING_DEMO_NUMBER = "13800138000";
function phoneCallStatus() {
  const d = phoneDemo;
  if (d.ringing) return L("来电", "Incoming call");
  if (d.answering) return L("正在接听…", "Answering…");
  if (d.connected) return `${pad2(Math.floor(d.elapsed / 60))}:${pad2(d.elapsed % 60)}`;
  return d.switching ? L("正在切换到 4G…", "Switching to 4G…") : L("正在呼叫…", "Calling…");
}
function phoneFullscreenCall() { return phoneDemo.calling && (phoneDemo.incoming || !isV2()); }
function phoneCallPage() {
  if (isV2()) return v2CallPage();   // 新设计自己的来电页（design.js），不再套官方的圆头像圆按钮
  const d = phoneDemo;
  const contact = d.contacts.find(({number}) => number === d.number);
  const number = d.number ? esc(phoneNumberText(d.number)) : L("未知号码", "Unknown number");
  const name = contact ? esc(contact.name) : "";
  const round = (attr, solid, glyph, turn, text) => `<button class="sim-call-btn${solid ? " is-solid" : ""}" data-call="${attr}"><i style="transform:rotate(${turn}deg)">${glyph}</i><span>${text}</span></button>`;
  const down = '<svg class="sim-phone-icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="m5 9 7 7 7-7"/></svg>';
  const foot = d.ringing
    ? round("reject", false, phoneGlyph("call"), 135, L("拒接", "Decline")) + round("answer", true, phoneGlyph("call"), 0, L("接听", "Answer"))
    : round("end", true, phoneGlyph("call"), 135, L("结束", "End")) + (d.keypad
      ? round("keypad", false, down, 0, L("收起键盘", "Hide keypad")) : round("keypad", false, phoneGlyph("grid"), 0, L("拨号键盘", "Keypad")));
  const letters = ["", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", ""];
  const info = d.keypad
    ? `<section class="sim-call-info is-pad"><b class="sim-call-name">${name || number}</b><p role="status" data-call-status>${phoneCallStatus()}</p></section>
       <div class="sim-call-pad"><output>${esc(d.dtmf)}</output><div class="sim-phone-keys">${[..."123456789*0#"].map((digit, i) => `<button data-call-dtmf="${digit}" aria-label="${digit}"><span>${digit}</span>${letters[i] ? `<small>${letters[i]}</small>` : ""}</button>`).join("")}</div></div>`
    : `<section class="sim-call-info"><i class="sim-call-avatar">${name ? esc(Array.from(contact.name)[0].toUpperCase()) : phoneGlyph("user")}</i>
       ${name ? `<b class="sim-call-name">${name}</b>` : ""}<span class="sim-call-number">${number}</span><p role="status" data-call-status>${phoneCallStatus()}</p></section>`;
  return `${bar()}<main class="sim-phone sim-call${isV2() ? " v-phone" : ""}" aria-label="${L("通话", "Call")}">${info}<footer class="sim-call-foot">${foot}</footer></main>`;
}
function phoneTick() {
  later("phone-tick", 1000, () => {
    if (!phoneDemo.connected) return;
    phoneDemo.elapsed += 1;
    const status = state.screen === "phone" && panel.querySelector("[data-call-status]");
    if (status) status.textContent = phoneCallStatus();
    phoneTick();
  });
}
function phoneConnected() {
  phoneDemo.connected = true;
  phoneDemo.answering = false;
  phoneDemo.elapsed = 0;
  phoneTick();
}
// 模拟一个来电：不管在哪一屏，电话页都会顶上来；待机时先亮屏。
function phoneIncomingDemo() {
  if (phoneDemo.calling || state.off || state.booting) return;
  if (isV2() && !v2HasPhone()) { state.sim = "ext"; log("来电要外置 SIM：演示先换成外置卡。"); }
  state.standby = false;
  const opened = state.screen !== "phone";   // s_opened_for_call：为来电打开的电话页，挂断后回到原来那一屏
  if (opened) go("phone");
  Object.assign(phoneDemo, {openedForCall: opened, tab: "dial", number: INCOMING_DEMO_NUMBER, calling: true, incoming: true, ringing: true, answering: false, connected: false,
    switching: false, ended: false, keypad: false, dtmf: ""});
  log(`来电 ${phoneNumberText(INCOMING_DEMO_NUMBER)}：${state.ringtone ? `响铃「${ringName(state.ringtone)}」` : "没选铃声"}${state.ringVibe ? "，震动" : ""}。可以点接听 / 拒接；振铃时按绑了「拒接来电」的键也能拒接。`);
  later("phone-ring", 20000, () => { if (phoneDemo.ringing) phoneCallAction("missed"); });
  render();
}
function phoneLeaveAfterCall() {
  const opened = phoneDemo.openedForCall;
  phoneDemo.openedForCall = false;
  if (opened && state.screen === "phone") return back();
  render();
}
function phoneCallAction(action) {
  const d = phoneDemo;
  if (action === "keypad") { d.keypad = !d.keypad; if (d.keypad) d.dtmf = ""; return render(); }
  if (action === "answer" && d.ringing) {
    cancel("phone-ring");
    d.ringing = false; d.answering = true;
    d.history.unshift({number: d.number, date: new Date(), kind: "in"});
    later("phone-connect", 700, () => { phoneConnected(); if (state.screen === "phone") render(); });
    return render();
  }
  if ((action === "reject" || action === "missed") && d.ringing) {
    cancel("phone-ring");
    d.history.unshift({number: d.number, date: new Date(), kind: "missed"});
    phoneEndCall();
    d.ended = false; d.number = "";
    phoneLeaveAfterCall();
    return toast(action === "reject" ? L("已拒接", "Call declined") : L("未接来电", "Missed call"));
  }
  if (action === "end") {
    const incoming = d.incoming;
    phoneEndCall();
    if (incoming) { d.number = ""; return phoneLeaveAfterCall(); }   // 来电的号码不是自己拨的，挂断后拨号框清空
    return render();
  }
}
panel.addEventListener("click", (e) => {
  if (state.screen !== "phone") return;
  const call = e.target.closest("[data-call]"), key = e.target.closest("[data-call-dtmf]");
  if (!call && !key) return;
  e.stopImmediatePropagation();
  if (key) {
    phoneDemo.dtmf = (phoneDemo.dtmf + key.dataset.callDtmf).slice(-32);
    const out = panel.querySelector(".sim-call-pad output");
    if (out) out.textContent = phoneDemo.dtmf;
    return;
  }
  phoneCallAction(call.dataset.call);
});

// ── 官方 2.0.90：应用商店「更新 / 反馈」、阅读首页「上传进度」、补全官方字体说明 ──────────
// 应用商店整页在固件里两个设计都是官方那一份（app_store_screen.cc），所以更新和反馈两个页签都有。
Object.assign(state, { storeUpdates: { "天气": "1.3.0" }, storeUpdated: {}, storeFeedback: "", readSync: false, recentProgress: false, uFontGuide: false,
  pagerSupport: false,  // 官方设计翻页器「设备支持」展开状态
  audiobookOn: false, audiobookSpeed: 1.0, audiobookVoice: "", audiobookVoicePicker: false, audiobookTimer: 0,  // 2.0.93 听书
});
function storeInstalledButtons(name) {
  const update = state.storeUpdates[name];
  const cls = isV2() ? ['class="v-line wide"', 'class="v-block"'] : ["", ""];
  return `<button ${cls[0]} data-app-feedback>${L("反馈", "Feedback")}</button><button ${cls[1]} data-app-primary>${update ? L("更新", "Update") : L("打开", "Open")}</button>`;
}
// 真机上反馈是一整页：标题「应用反馈」、输入框（屏幕键盘，2.0.90 键盘多了回车）、底部「反馈」。这里用电脑键盘打字。
function storeFeedbackHtml() {
  if (!state.storeFeedback) return "";
  const body = `<b>${L("应用反馈", "App feedback")} · ${esc(state.storeFeedback)}</b>
    <textarea data-app-feedback-text maxlength="300" placeholder="${L("描述这个应用的问题", "Describe the problem with this app")}"></textarea>
    <p class="note">${L("最多300字", "Up to 300 characters")}</p>`;
  return isV2()
    ? `<div class="v-mask"><div class="v-sheet sim-feedback">${body}<button class="v-block" data-app-feedback-send>${L("反馈", "Feedback")}</button><button class="v-line wide" data-app-feedback-close>${t("close")}</button></div></div>`
    : `<div class="mask"><div class="dialog sim-feedback">${body}<button data-app-feedback-send>${L("反馈", "Feedback")}</button><button data-app-feedback-close>${t("close")}</button></div></div>`;
}
// 设置 → 系统字体 →「补全官方字体说明」→ 操作说明（BOOK_FONT_HELP_*）。正文里缺字时页面上也有一条「补全字体请查看官方说明 · 查看」通到这里。
function fontGuideOverlay() {
  const step = (zh, en, dzh, den) => `<div class="u-help-item"><b>${L(zh, en)}</b><span>${L(dzh, den)}</span></div>`;
  return `<div class="u-help"><div class="u-help-card"><div class="u-help-head"><b>${L("补全官方字体", "Complete the official font")}</b><button data-u-keyhelp-close aria-label="关闭">×</button></div>
    <div class="u-help-body" data-u-helpbody><div><p class="u-help-note">${L("缺字时，将 .ef 阅读字体或 extended-fonts.fontpack 大字库放入 /metalio/e-ink/fonts/。可用 USB 或 AP 传输。官方说明：https://burner.cloudzao.com/zh/font-directory",
      "When characters are missing, put a .ef reading font or extended-fonts.fontpack into /metalio/e-ink/fonts/ over USB or AP transfer. Official guide: https://burner.cloudzao.com/zh/font-directory")}</p>
    <p class="u-help-sec">${L("USB 传输", "USB transfer")}</p>
    ${step("1. 连接电脑", "1. Connect the computer", "开机后停在主页。用支持数据传输的 USB 线连接设备和电脑，并保持电脑解锁。", "Stay on Home after power-on. Connect the device to the computer with a data USB cable and keep the computer unlocked.")}
    ${step("2. 启用模拟 U 盘", "2. Enable the USB disk", "在主页点击「传输」，选择 USB 传输，在「方式一」启用模拟 U 盘。按钮显示「停用模拟 U 盘」后，电脑即可访问设备磁盘。", "On Home, open Transfer, choose USB, and enable the USB disk under method one. When the button says disable, the computer can open the device disk.")}
    ${step("3. 复制字体", "3. Copy the font", "在电脑上打开设备磁盘，进入 metalio/e-ink/fonts/，复制 .ef 阅读字体或 extended-fonts.fontpack。", "Open the device disk on the computer, go to metalio/e-ink/fonts/, and copy the .ef reading font or extended-fonts.fontpack.")}
    ${step("4. 安全退出", "4. Eject safely", "复制完成后，先在电脑上安全弹出磁盘，再回到设备点击「停用模拟 U 盘」，然后拔线。若显示「电脑占用中」或「导出中」，请等待结束。", "After copying, eject the disk on the computer, disable the USB disk on the device, then unplug. If the device says the computer is busy or exporting, wait until it finishes.")}
    <p class="u-help-sec">${L("AP 传输", "AP transfer")}</p>
    ${step("1. 打开热点", "1. Open the hotspot", "在主页点击「传输」，然后选择 AP 传输。", "On Home, open Transfer and choose AP transfer.")}
    ${step("2. 连接并打开网页", "2. Connect and open the page", "手机或电脑连接设备屏幕显示的 Wi-Fi 热点，在浏览器打开设备显示的地址，通常为 http://192.168.4.1/。", "Connect a phone or computer to the Wi-Fi hotspot shown on the device, then open the address it displays, usually http://192.168.4.1/.")}
    ${step("3. 上传字体", "3. Upload the font", "在网页文件管理器中打开 /metalio/e-ink/fonts/，上传 .ef 阅读字体或 extended-fonts.fontpack。", "In the web file manager, open /metalio/e-ink/fonts/ and upload the .ef reading font or extended-fonts.fontpack.")}
    ${step("4. 结束传输", "4. Finish the transfer", "等待网页显示上传完成并核对位置。退出设备的传输页，然后断开设备热点。", "Wait until the page shows the upload is complete and check the location. Leave Transfer on the device, then disconnect from the hotspot.")}
    </div></div></div></div>`;
}
panel.addEventListener("click", (e) => {
  if (state.off || state.booting || state.standby) return;
  const hit = (sel) => e.target.closest(sel);
  const stop = () => e.stopImmediatePropagation();
  if (hit("[data-app-feedback-text]")) return stop();   // 点输入框只是把光标放进去
  if (hit("[data-u-fontguide]")) { stop(); state.uFontGuide = true; state.uHelpScroll = 0; return render(); }
  if (state.uFontGuide && hit("[data-u-keyhelp-close]")) { stop(); state.uFontGuide = false; return render(); }
  if (hit("[data-app-feedback]")) { stop(); state.storeFeedback = state.appName; state.appName = ""; return render(); }
  if (hit("[data-app-feedback-close]")) { stop(); state.storeFeedback = ""; return render(); }
  if (hit("[data-app-feedback-send]")) {
    stop();
    const text = (panel.querySelector("[data-app-feedback-text]")?.value || "").trim();
    if (!text) return toast(L("请先输入反馈内容", "Enter feedback first"));
    log(`应用反馈（${state.storeFeedback}）：${text.length} 个字，交给官方应用商店。模拟器不发出去。`);
    state.storeFeedback = "";
    return toast(L("反馈已提交", "Feedback sent"));
  }
  if (hit("[data-app-primary]")) {
    stop();
    const name = state.appName, update = state.storeUpdates[name];
    state.appName = "";
    if (!update) return toast(L("假壳子不会真的打开应用", "The sim does not run apps"));
    state.storeUpdated = { ...state.storeUpdated, [name]: update };
    state.storeUpdates = { ...state.storeUpdates, [name]: "" };
    log(`应用商店：${name} 更新到 ${update}。`);
    return toast(L("应用已更新", "App updated"));
  }
  // 阅读首页（官方设计）：上传进度 = 把本地阅读进度传到官方云端；开机联网后也会自己传一次。
  if (hit("[data-recent-progress]")) { stop(); state.recentProgress = !state.recentProgress; return render(); }
  if (hit("[data-read-sync-cancel]")) { stop(); cancel("read-sync"); state.readSync = false; log("上传进度：取消了。"); return render(); }
  if (hit("[data-read-sync]")) {
    stop();
    if (state.readSync) return;
    state.readSync = true;
    later("read-sync", 1200, () => { state.readSync = false; toast(L("本地进度上传云端成功", "Progress synced")); });
    return render();
  }
});
