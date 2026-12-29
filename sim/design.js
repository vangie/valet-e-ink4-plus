// 新设计（随行）。和官方设计共用状态、按键、各应用的数据；只换首页、助手、正文、设置的画法。
// 官方设计的函数（home、ai、reader、settings…）不动，页头的页签切 state.design。
const v2 = { solo: blankTalk(), notes: {}, pending: null, direct: null };

function blankTalk() {
  return { q: "", a: [], p: 0 };
}
function isV2() {
  return state.design === "v2";
}
function L(zh, en) {
  return state.lang === "en" ? en : zh;
}
// 「自建」填好网关和配对码才算连上。
function agentReady() {
  return state.paired && /^wss?:\/\/.+/.test(state.gateway) && state.pair.trim() !== "";
}
// 书里提问（选字、问这一页、悬窗）可以和「谁来回答」不一样：设置 → 阅读与字库 → 书里提问。默认跟着走。
// 比如平时用自己的助理，书里用百问：开口快，查词解句用不着那么聪明。官方云也能拿到这一页（设备上的「取当前页」工具）。
function officialProvider() {
  return "baiwen";
}
function bookProvider() {
  return state.bookAsk === "follow" ? state.provider : state.bookAsk === "official" ? officialProvider() : "agent";
}
function inBook() {
  return state.float || state.screen === "reader";
}
// 现在这个地方用谁：正文和悬窗里看书里提问，别处看「谁来回答」
function hereProvider() {
  return inBook() ? bookProvider() : state.provider;
}
// 通话只属于支持实时语音的自己的助理：没选「自建」、还没配对或后端不支持通话时，哪里都不出现通话入口。
function callEntry() {
  return hereProvider() === "agent" && agentReady() && assistantCaps().live;
}
// 这台能不能打普通电话：模拟的是国内 4G 版（有蜂窝语音）。国际版等没有电话的机型在固件里按硬件判断。
// 首页上半部分（2026-12-08 重排，参照手机锁屏的居中排法）：
//   一行日期 周几 · 干支年农历（英文只有日期）→ 居中大字时间 → 一行天气（图标 天气 气温）；
//   AI 键提示是贴在屏幕右边缘的小黑签，只有声纹，正对机身右侧 AI 键。
// 天气用固件同一套现象码和官方图标（sim/weather.js 由 tools/assets/build_sim_weather.py 生成）。
// 所在城市：手动设定的，否则自动定位到的（固件 business/weather/place.cc）
function simCity() {
  return state.cityManual || state.cityAuto;
}
function v2DateSub() {
  const [zh, en, icon] = SIM_WEATHER[state.weatherCode] || SIM_WEATHER["01"];
  // 定位图标 + 城市写在天气前面（用户 2026-12-09，设置里可关）
  const city = state.cityShow && simCity() ? `<span class="v-wx-place"><svg class="v-pin" viewBox="0 0 22 28" aria-hidden="true"><path d="M11 1.3a9.7 9.7 0 0 1 9.7 9.7c0 3.6-2.7 7.2-9.7 15.3C4 18.2 1.3 14.6 1.3 11A9.7 9.7 0 0 1 11 1.3z"/><circle cx="11" cy="11" r="3.6"/></svg>${esc(simCity())}<i class="v-wx-dot">·</i></span>` : "";
  return `<div class="v-wxr">${city}<img class="v-wx" src="${icon}" alt=""><span>${L(zh, en)}</span><b>${t("temp")}</b></div>`;
}
// 能不能打电话：固件是「上次 4G 模块开着时用的是外置卡槽、卡也在」；模拟界面就看选的是不是外置卡
function v2HasPhone() {
  return state.sim === "ext";
}
function v2HasSMS() { return v2HasPhone(); }  // 2.0.91：短信需要外置 SIM
function onBook() {
  return state.sessionType === "book" && (state.float || state.provider === "agent" || bookProvider() === "baiwen");
}
// 当前这一场。带书时每一页各有一条「注」，不带书是单独一场。
function nowTalk() {
  if (onBook()) return (v2.notes[state.fromPage] ||= blankTalk());
  return v2.solo;
}

// 图标。线宽和圆头照官方首页那六个 90 px 图标画。
const V2_ICONS = {
  mic: '<rect x="9" y="2.5" width="6" height="11.5" rx="3"/><path d="M5 11.5a7 7 0 0 0 14 0M12 18.5v3"/>',
  micOff: '<rect x="9" y="2.5" width="6" height="11.5" rx="3"/><path d="M5 11.5a7 7 0 0 0 14 0M12 18.5v3M4 3l16 18"/>',
  wave: '<path d="M3.5 10v4M7.75 6.5v11M12 3v18M16.25 6.5v11M20.5 10v4"/>',
  book: '<path d="M12 6.5C10 4.6 6.5 4 3 4.5v14c3.5-.5 7 .1 9 2 2-1.9 5.5-2.5 9-2v-14c-3.5-.5-7 .1-9 2zM12 6.5v14"/>',
  back: '<path d="M14.5 5l-7 7 7 7"/>',
  go: '<path d="M9.5 5l7 7-7 7"/>',
  check: '<path d="M5 12.5l4.5 4.5L19 7.5"/>',
  proxy: '<path d="M12 2.6 19 5.1c.6.2 1 .8 1 1.4v4.9c0 4.5-3.2 8-8 9.9-4.8-1.9-8-5.4-8-9.9V6.5c0-.6.4-1.2 1-1.4z"/><path d="M15.4 9.6H8.6m1.9-1.9L8.6 9.6l1.9 1.9M8.6 14.3h6.8m-1.9-1.9 1.9 1.9-1.9 1.9"/>',
  // Wi-Fi：自己画的，比例照 iPhone 量：同一圆心、±45°；沿中轴 扇形 4.7 / 空 1.67 / 弧带 3.68 / 空 1.67 / 弧带 3.68。
  // 每块先往里缩一圈、再用同宽的圆角描边撑回来，角就是圆的（扇形 0.8，弧带 0.55）
  wifi: '<path class="solid" fill="currentColor" stroke="currentColor" stroke-width="1.6" stroke-linejoin="round" d="M10.65 14.27L8.52 12.14A3.9 3.9 0 0 1 12.79 12.14Z"/><path class="solid" fill="currentColor" stroke="currentColor" stroke-width="1.1" stroke-linejoin="round" d="M4.34 8.3A9.5 9.5 0 0 1 16.97 8.3L15.14 10.13A6.92 6.92 0 0 0 6.17 10.13Z"/><path class="solid" fill="currentColor" stroke="currentColor" stroke-width="1.1" stroke-linejoin="round" d="M0.55 4.52A14.85 14.85 0 0 1 20.76 4.52L18.93 6.34A12.27 12.27 0 0 0 2.38 6.34Z"/>',
  // 4G 信号：自己画的，比例照 iPhone 量：四根实心圆角柱，柱宽比空隙宽两成，高 36% / 54% / 75% / 100%
  cell: '<g fill="currentColor" stroke="none"><rect x="0.00" y="7.7" width="3.0" height="4.3" rx="1.1"/><rect x="5.53" y="5.5" width="3.0" height="6.5" rx="1.1"/><rect x="11.06" y="3" width="3.0" height="9.0" rx="1.1"/><rect x="16.59" y="0" width="3.0" height="12" rx="1.1"/></g>',
  thermo: '<path d="M10 4.5a2 2 0 0 1 4 0v9.3a4 4 0 1 1-4 0z"/><path d="M12 9.5v6.2"/>',
  plane: '<path d="M10.5 3.5h1.8l3.4 7h4.1a1.7 1.7 0 0 1 0 3.4h-4.1l-3.4 7h-1.8l1.6-7H8.3l-1.6 2.2H5l1-3.9-1-3.9h1.7l1.6 2.2h3.8z"/>',
  mute: '<path d="M4 9.5v5h3.5l5 4v-13l-5 4zM16.5 9.5l5 5M21.5 9.5l-5 5"/>',
  x: '<path d="M6 6l12 12M18 6L6 18"/>',
  upload: '<path d="M12 15V4.5M7.5 9 12 4.5 16.5 9M4.5 14v5.5h15V14"/>',
  hotspot: '<circle cx="12" cy="12" r="1.6"/><path d="M8.6 15.4a4.8 4.8 0 0 1 0-6.8M15.4 8.6a4.8 4.8 0 0 1 0 6.8M5.8 18.2a8.8 8.8 0 0 1 0-12.4M18.2 5.8a8.8 8.8 0 0 1 0 12.4"/>',
  newchat: '<path d="M3.6 4.6h16.8v11.8H10.4l-4 3.8v-3.8H3.6z"/><path d="M12 7.6v5.8M9.1 10.5h5.8"/>',
  pause: '<path d="M8.5 5v14M15.5 5v14"/>',
  stop: '<rect x="5" y="5" width="14" height="14" rx="2.5" fill="currentColor" stroke="none"/>',
  cam: '<path d="M3.5 8h3.2l1.6-2.5h7.4L17.3 8h3.2v11h-17z"/><circle cx="12" cy="13.2" r="3.2"/>',
  speaker: '<path d="M4 9.5v5h3.5l5 4v-13l-5 4zM16 9a4.2 4.2 0 0 1 0 6M18.6 6.4a7.8 7.8 0 0 1 0 11.2"/>',
  net: '<path d="M4.5 20v-3M9.5 20v-7M14.5 20V9M19.5 20V4"/>',
  sunOff: '<circle cx="12" cy="12" r="3.6"/><path d="M12 2.8v2.4M12 18.8v2.4M2.8 12h2.4M18.8 12h2.4M4 4l16 16"/>',
  sun: '<circle cx="12" cy="12" r="3.6"/><path d="M12 2.8v2.4M12 18.8v2.4M2.8 12h2.4M18.8 12h2.4M5.5 5.5l1.7 1.7M16.8 16.8l1.7 1.7M5.5 18.5l1.7-1.7M16.8 7.2l1.7-1.7"/>',
  device: '<rect x="6.5" y="2.5" width="11" height="19" rx="2"/><path d="M10 18h4"/>',
  search: '<circle cx="10.5" cy="10.5" r="6.5"/><path d="M15.5 15.5L20 20"/>',
  // 打电话：听筒 + 声纹（照 SF Symbols phone.and.waveform.fill 的排法，听筒用我们自己的画法）；固件 ic_app_home_phone.png 由 tools/assets/build_phone_icon.py 从这里生成
  phone: '<path fill="currentColor" stroke="none" transform="matrix(0.9766 0 0 0.9766 -1.077 0.614)" d="M6.55 2.3A1.8 1.8 0 0 1 8.5 3.5l1.3 3.6a1.8 1.8 0 0 1-.53 2l-1.5 1.25a13 13 0 0 0 5.92 5.92l1.25-1.5a1.8 1.8 0 0 1 2-.53l3.6 1.3a1.8 1.8 0 0 1 1.18 1.95l-.4 2.82a1.8 1.8 0 0 1-1.77 1.55A17.4 17.4 0 0 1 2.15 4.45c0-.89.66-1.65 1.55-1.77z"/><g fill="currentColor" stroke="none"><rect x="11.94" y="5.55" width="1.28" height="2.53" rx="0.64"/><rect x="14.36" y="3.82" width="1.28" height="5.98" rx="0.64"/><rect x="16.81" y="2.03" width="1.28" height="9.57" rx="0.64"/><rect x="19.26" y="3.03" width="1.28" height="7.58" rx="0.64"/><rect x="21.74" y="5.02" width="1.28" height="3.59" rx="0.64"/></g>',
  sliders: '<path d="M4 7h16M4 17h16"/><circle cx="9" cy="7" r="2.3" fill="var(--paper)"/><circle cx="15" cy="17" r="2.3" fill="var(--paper)"/>',
  shelf: '<path d="M5 4v15.5M9.5 4v15.5M13.5 5.5l4.5 14M3 20h18"/>',
  // 壁纸：画框和书架图标一样宽，里面一座山、一个太阳；线条同一套
  wall: '<rect x="3" y="4" width="18" height="16"/><circle cx="16" cy="8" r="1.7"/><path d="M3 17l6-6 4.5 4.5 2.5-2.5 5 4.5"/>',
  buddy: '<path d="M4 4.5h16v11.5h-9l-4.5 4v-4H4z"/><path d="M8.5 10.3h.01M12 10.3h.01M15.5 10.3h.01"/>',
  store: '<path d="M5 8.5h14l-1 12H6zM9 8.5V7a3 3 0 0 1 6 0v1.5"/>',
  app: '<rect x="4" y="4" width="16" height="16" rx="3.5"/><rect x="8" y="8" width="3" height="3"/><rect x="13" y="8" width="3" height="3"/><rect x="8" y="13" width="3" height="3"/><rect x="13" y="13" width="3" height="3"/>',
  tasks: '<path d="M3.2 6.2l1.8 1.8 2.8-3.4M10 6.4h11M3.8 12.4h3M10 12.4h11M3.8 18.4h3M10 18.4h11"/>',
  refresh: '<path d="M19.5 12a7.5 7.5 0 1 1-2.2-5.3M19.5 4v4.5H15"/>',
  spark: '<path d="M11 3.5l1.9 5.1 5.1 1.9-5.1 1.9L11 17.5l-1.9-5.1L4 10.5l5.1-1.9z"/><path d="M18.5 15v5M16 17.5h5"/>',
  tune: '<path d="M3 6h9.6M17.4 6H21M3 12h2.6M10.4 12H21M3 18h7.6M15.4 18H21"/><circle cx="15" cy="6" r="2.2"/><circle cx="8" cy="12" r="2.2"/><circle cx="13" cy="18" r="2.2"/>',
  sentence: '<path d="M4 6h16M4 12h16M4 18h9"/><path d="M17 16v4h3"/>',
  folder: '<path d="M3 6.5a1.8 1.8 0 0 1 1.8-1.8h4.4l2 2.2h8A1.8 1.8 0 0 1 21 8.7v8.8a1.8 1.8 0 0 1-1.8 1.8H4.8A1.8 1.8 0 0 1 3 17.5z"/>',
  quest: '<circle cx="12" cy="12" r="9"/><path d="M9.6 9.3a2.5 2.5 0 0 1 4.8.9c0 1.7-2.4 2.2-2.4 3.6M12 17.2h.01"/>',
  expand: '<path d="M4 9V4h5M4 4l5.5 5.5M20 9V4h-5M20 4l-5.5 5.5M4 15v5h5M4 20l5.5-5.5M20 15v5h-5M20 20l-5.5-5.5"/>',
  shrink: '<path d="M4 4l5.5 5.5M9.5 4.5v5h-5M20 4l-5.5 5.5M14.5 4.5v5h5M4 20l5.5-5.5M9.5 19.5v-5h-5M20 20l-5.5-5.5M14.5 19.5v-5h5"/>',
  bluetooth: '<path d="M7 7l10 10-5 4.5V2.5L17 7 7 17"/>',
};
function ic(name, cls = "") {
  return `<svg class="ic${cls ? " " + cls : ""}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${V2_ICONS[name]}</svg>`;
}

// ── 状态栏（新设计）。左：网络，走代理时紧挨着一个盾牌；中：时间；右：静音、电池（数字反白写在电池里，不带 %）。
// 三组都按同一条中线摆，不靠字体基线。点左边或往下拉，出快捷面板。
function proxyInForce() {
  if (!state.proxyAddr || (proxyPasswordOnly() && !state.proxySsPass)) return false;
  return state.link === "wifi" ? state.proxyWifi : state.proxyCell;
}
// 状态栏图标：每个都裁到自己的轮廓（不是 24×24 的整格），再统一画成同样高、同样粗的线。
// 整格里留白各不相同（Wi-Fi 只占 5–20，盾牌占 3–21），直接放进同样大的框里就会一个高一个矮、一个上一个下。
const SB_BOX = { wifi: "0 0 21.31 15.07", proxy: "4 2.6 16 18.7", plane: "5 3.5 16.5 17.4", mute: "4 5.5 17.5 13", cell: "0 0 19.59 12", bluetooth: "5.5 1.5 13 21" };
// 本机有 sim/local/icons.js（不进 git）就用里面的图标，同一比例画，各自高矮照原样；没有就用上面自己画的
const LOCAL_ICON = window.LOCAL_ICONS || {};
for (const [k, v] of Object.entries(LOCAL_ICON)) if (v.svg) { V2_ICONS[k] = v.svg; SB_BOX[k] = v.box; }
function sbIcon(name, cls = "sbi") {
  if (LOCAL_ICON[name]) return `<svg class="${cls} local" style="--h:${LOCAL_ICON[name].h}" viewBox="${SB_BOX[name]}" aria-hidden="true">${V2_ICONS[name]}</svg>`;
  return `<svg class="${cls}" viewBox="${SB_BOX[name]}" fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${V2_ICONS[name]}</svg>`;
}
function v2NetGlyph() {
  if (state.link === "4G") return `<i class="sb-sig" aria-label="4G">${sbIcon("cell")}</i>`;
// 2.0.93 下拉面板余额进度条（QUICK_BALANCE）：官方账户套餐额度的剩余百分比，不是话费也不是流量；Wi-Fi 和 4G 都显示（同固件）
  if (!state.wifiNearby && state.linkMode === "wifi") return `<i class="sb-plane" aria-label="${L("Wi-Fi 没连上", "Wi-Fi offline")}">${sbIcon("plane")}</i>`;
  // 省电睡下了（一用网就会连上）：扇形全灰，不画飞机。飞机只代表真的上不了网
  if (state.wifiAsleep) return `<i class="sb-wifi asleep" aria-label="${L("Wi-Fi 休眠中", "Wi-Fi asleep")}">${sbIcon("wifi")}</i>`;
  return `<i class="sb-wifi" aria-label="Wi-Fi">${sbIcon("wifi")}</i>`;
}
function v2Battery() {
  const n = Math.max(0, Math.min(100, state.battery));
  return v2BatteryOutlined(n);
  // 电量越少，底色越短；数字一直写在中间。墨水屏上黑底白字和白底黑字交界处用描边保证两边都读得出。
  // 充电时数字后面跟一道闪电，都在电池框里（照 iPhone）
  const bolt = state.charging ? `<svg class="bolt" viewBox="0 0 6.4 11" aria-hidden="true"><path d="M3.9 0 .2 6.2h2.6L2.3 11 6.2 4.6H3.6z"/></svg>` : "";
  return `<i class="sb-batt${state.charging ? " charging" : ""}" style="--lvl:${n}" aria-label="${L("电量", "Battery")} ${n}${state.charging ? L("，在充电", ", charging") : ""}"><b>${n}${bolt}</b></i>`;
}
// 电池：自己画的外框（比例照 iPhone 量：框厚 7、外圆角 20、内圆角 13，单位是 53 高的格子），
// 空腔正好写下三个字：「100」，或者「57」加闪电（满电不会在充电，所以不会出现「100」加闪电）。
// 里面一块中灰圆角块按电量从左往右长（满格先画好、右边按电量裁掉，左边圆角一直在），四周和外框留一圈纸色细缝；
// 黑色粗体数字在空腔正中，不带 %，充电时后面跟闪电
// 外框照 iOS 电池符号（用户 2026-12-09 给的参考）：机身宽是高的 1.93 倍；里面的电量、数字、闪电是我们自己的
const BATT = { h: 53.12, t: 7, ro: 20, ri: 13, cavityW: 88.3, capGap: 5.7, capW: 7.3, capH: 20.5, gap: 3.5 };
function battOutline() {
  const { h, t, ro, ri, cavityW, capGap, capW, capH } = BATT;
  const w = cavityW + 2 * t, iw = cavityW, ih = h - 2 * t;
  const rr = (x, y, w2, h2, r) => `M${x + r} ${y}H${x + w2 - r}A${r} ${r} 0 0 1 ${x + w2} ${y + r}V${y + h2 - r}A${r} ${r} 0 0 1 ${x + w2 - r} ${y + h2}H${x + r}A${r} ${r} 0 0 1 ${x} ${y + h2 - r}V${y + r}A${r} ${r} 0 0 1 ${x + r} ${y}Z`;
  const cx = w + capGap, cy = (h - capH) / 2;
  const cap = `M${cx} ${cy}C${cx + capW * 0.66} ${cy + 0.1} ${cx + capW} ${cy + capH * 0.22} ${cx + capW} ${cy + capH / 2}S${cx + capW * 0.66} ${cy + capH - 0.1} ${cx} ${cy + capH}Z`;
  return { d: rr(0, 0, w, h, ro) + rr(t, t, iw, ih, ri) + cap, box: `0 0 ${cx + capW} ${h}`, cavity: [t, t, iw, ih], total: cx + capW };
}
function v2BatteryOutlined(n) {
  const o = battOutline(), [cx, cy, cw, ch] = o.cavity, gap = BATT.gap;
  const fx = cx + gap, fy = cy + gap, fw = cw - 2 * gap, fh = ch - 2 * gap, fr = BATT.ri - gap;
  const pct = (v, total) => `${(v / total) * 100}%`;
  const bolt = !state.charging ? "" : LOCAL_ICON.bolt
    ? `<svg class="bolt2" viewBox="${LOCAL_ICON.bolt.box}" aria-hidden="true"><path d="${LOCAL_ICON.bolt.d}"/></svg>`
    : `<svg class="bolt2" viewBox="0 0 6.4 11" aria-hidden="true"><path d="M3.9 0 .2 6.2h2.6L2.3 11 6.2 4.6H3.6z"/></svg>`;
  return `<i class="sb-batt2" aria-label="${L("电量", "Battery")} ${n}${state.charging ? L("，在充电", ", charging") : ""}">
    <svg viewBox="${o.box}" aria-hidden="true"><defs><clipPath id="batt-lvl"><rect x="${fx}" y="${fy}" width="${(fw * n) / 100}" height="${fh}"/></clipPath></defs>
      <path d="${o.d}" fill="currentColor" fill-rule="evenodd"/><rect class="lvl" x="${fx}" y="${fy}" width="${fw}" height="${fh}" rx="${fr}" clip-path="url(#batt-lvl)"/></svg>
    <b style="left:${pct(cx, o.total)};top:${pct(cy, BATT.h)};width:${pct(cw, o.total)};height:${pct(ch, BATT.h)}">${n}${bolt}</b></i>`;
}
function v2Bar(center) {
  // 网络睡下时盾牌跟扇形一起灰掉，和设备一样
  const asleep = state.link !== "4G" && state.wifiAsleep && !(!state.wifiNearby && state.linkMode === "wifi");
  const proxy = proxyInForce() ? `<i class="sb-proxy${asleep ? " asleep" : ""}" aria-label="${L("在走代理", "Proxy in use")}">${sbIcon("proxy")}</i>` : "";
  const bt = (state.pagerOn || state.btMode === "2") ? `<i class="sb-bt" aria-label="${L("蓝牙已连接", "Bluetooth connected")}">${sbIcon("bluetooth")}</i>` : "";
  const mute = state.volume === 0 ? `<i class="sb-mute">${sbIcon("mute")}</i>` : "";
  return `<div class="bar sb" data-quick-open><span class="sb-left">${v2NetGlyph()}${proxy}</span><span class="c">${center}</span><span class="right">${bt}${mute}${v2Battery()}</span></div>`;
}

// ── 快捷面板：从状态栏往下拉。上面网络、代理两块（点一下切换，长按进设置），中间前光和色温，
// 最下面一排三小块（2.0.89 加的）：刷新模式、全刷间隔、白天 / 黑夜，点一下换到下一档。
function v2QuickPanel() {
  const net = state.link === "4G" ? "4G" : "Wi-Fi";
  const netSub = state.link === "4G" ? L("已连上", "Connected")
    : !state.wifiNearby && state.linkMode === "wifi" ? L("没连上", "Offline")
    : state.wifiAsleep ? L("休眠中 · Metalio-Home", "Asleep · Metalio-Home") : "Metalio-Home";
  const modeName = { auto: L("自动", "Auto"), "4G": "4G", wifi: "Wi-Fi" }[state.linkMode];
  const proxyOk = state.proxyAddr && (!proxyPasswordOnly() || state.proxySsPass);
  const proxyOn = state.link === "wifi" ? state.proxyWifi : state.proxyCell;
  const proxyKind = { http: "HTTP", socks5: "SOCKS5", ss: "SS", trojan: "Trojan" }[state.proxyKind];
  // 小字写用的哪种代理；开没开写在右上角，和网络那块的「自动」一个位置
  const proxySub = !proxyOk ? L("还没设置", "Not set up") : proxyKind;
  const proxyCorner = !proxyOk ? "" : proxyOn ? L("开启", "On") : L("关闭", "Off");
  // corner：右上角的小标（「自动」），不占标题和小字的位置
  // 图标和状态栏一样裁到轮廓：Wi-Fi、4G、盾牌一样高，不会一个大一个小
  const tile = (key, icon, title, sub, on, dim, corner = "") =>
    `<button class="q-tile${on ? " on" : ""}${dim ? " dim" : ""}" data-quick="${key}"><i class="q-ic">${sbIcon(icon, "qi")}</i><span><b>${title}</b><em>${sub}</em></span>${corner ? `<i class="q-corner">${corner}</i>` : ""}</button>`;
  // 一排：左边的图标就是开关（前光：开 / 关；音量：有声 / 静音），点格子调到那一档。
  // 关掉时格子全空、右边写「关」或「静音」，原来的档位记着，再点图标回到原来那一档。色温没有「关」，图标只是标签。
  const RK = 0.172;   // 本机图标：每单位多少 px（喇叭约 13px 高）
  const rowIc = ([local, fallback]) => {
    const v = LOCAL_ICON[local];
    if (!v || !v.row) return ic(fallback);
    return `<svg class="q-rowic" viewBox="${v.x} -106 ${v.w} 117" style="width:${(v.w * RK).toFixed(1)}px;height:${(117 * RK).toFixed(1)}px" fill="currentColor" aria-hidden="true">${v.row}</svg>`;
  };
  const level = (icon, label, value, key, off, offText, dim, steps = 10, valueText) => {
    const blocks = Array.from({ length: steps }, (_, i) => `<button data-level="${key}:${steps === 10 ? i + 1 : i + 1}" class="${!off && i < (steps === 10 ? Math.round(value / 10) : value) ? "on" : ""}" aria-label="${label} ${steps === 10 ? (i + 1) * 10 : i + 1}"></button>`).join("");
    const head = offText !== undefined
      ? `<button class="q-switch${off ? " off" : ""}" data-level-off="${key}" aria-label="${label}${off ? L("：已关，点一下打开", " off, tap to turn on") : L("：点一下关掉", ", tap to turn off")}">${rowIc(icon)}</button>`
      : `<span class="q-switch label">${rowIc(icon)}</span>`;
    return `<div class="q-level${dim ? " dim" : ""}">${head}<div class="v-blocks${steps !== 10 ? " s" + steps : ""}">${blocks}</div><b>${off ? offText : valueText ?? value}</b></div>`;
  };
  const lightOff = state.light === "off" || state.brightness === 0;
  // 只放前光和色温：音量有实体键，黑色深度是调一次就不动的设置，都不占这里。
  // 每排左边的图标跟着档位变：灯泡 关 / 暗 / 亮，温度计 冷 / 中 / 暖。
  // 本机有 sim/local 的图标就用它们（同一个比例、同一条基线），没有就用自己画的线条图标
  const bulb = lightOff ? "lightbulb.slash" : state.brightness <= 50 ? "lightbulb.min" : "lightbulb.max";
  const thermo = state.warmth < 40 ? "thermometer.snowflake" : state.warmth > 60 ? "thermometer.sun" : "thermometer.variable";
  return `<div class="q-mask" data-quick-close></div><section class="q-panel">
      <div class="q-grid">
        ${tile("link", state.link === "4G" ? "cell" : "wifi", net, netSub, true, false, state.linkMode === "auto" ? modeName : "")}
        ${tile("proxy", "proxy", L("代理", "Proxy"), proxySub, proxyOk && proxyOn, !proxyOk, proxyCorner)}
      </div>
      ${level([bulb, lightOff ? "sunOff" : "sun"], L("前光", "Light"), state.brightness, "bright", lightOff, L("关", "Off"))}
      ${level([thermo, "thermo"], L("色温", "Warmth"), state.warmth, "warm", false, undefined, lightOff)}
      <div class="q-screen">${[
        ["refresh", L("刷新模式", "Refresh mode"), pickL(REFRESH[state.refresh])],
        ["count", L("全刷间隔", "Full refresh interval"), L(`每 ${state.refreshCount} 次`, `Every ${state.refreshCount}`)],
        ["night", L("显示模式", "Display mode"), state.night === "night" ? L("黑夜", "Night") : L("白天", "Day")],
      ].map(([key, title, value]) => `<button data-quick-screen="${key}"><em>${title}</em><b>${value}</b></button>`).join("")}</div>
      <div class="q-balance"><span>${L("余额", "Balance")}</span><div class="q-balance-bar"><div class="q-balance-fill" style="width:${Math.max(0, Math.min(100, state.planBalance || 0))}%"></div></div><b class="q-balance-pct">${state.planBalance <= 0 ? "<0.1%" : (state.planBalance || 0) + "%"}</b></div>
      <i class="q-grip"></i>
    </section>`;
}

// ── 页面统一语言（2026-12-01）：和「全部应用」一屏一样。
// 页头：大标题（14.4px 半粗，机器 40px）贴左边线，旁边一行灰色小字，右边放操作；不画返回箭头、不画横线。
// 页脚：左边页码，右边「‹ 上一层的名字」——和「全部应用」底下的「‹ 今天」同一个样子；返回也可以按盖板返回键。
// 左右边线 12px（机器 33px），标题、列表、网格、按钮的两端都对齐这两条线。
// 两项选择用斜切条（同提问页「这一页 / 随口问」）；主操作是黑块，次操作是细框；空页一句大字加一句灰字。
// back：提问页底下是「按住说话 / 通话」，放不下页脚，返回箭头留在标题前面（用户 2026-12-01）
function v2Head(title, sub = "", right = "", back = false) {
  const arrow = back ? `<button class="v-back" data-back aria-label="${L("返回", "Back")}">${ic("back")}</button>` : "";
  return `<header class="v-head${back ? " has-back" : ""}">${arrow}<div class="v-title"><b>${title}</b>${sub ? `<span>${sub}</span>` : ""}</div><div class="v-right">${right}</div></header>`;
}
// 返回去哪：上一屏的名字
function v2BackName() {
  if (state.screen === "transfer" && state.xferView) return names().transfer;
  if (state.screen === "settings" && state.settingsScreen && state.settingsScreen !== "list") return names().settings;
  const prev = stack[stack.length - 1] || "home";
  if (prev === "home") return v2HomePageName(state.homePage);
  if (prev === "detail") return L("阅读", "Reading");
  if (prev === "reader") return L("正文", "Book");
  return names()[prev] || L("返回", "Back");
}
function v2Foot(left = "") {
  return `<footer class="v-foot v-pfoot"><span class="v-pg">${left}</span><button data-back>${ic("back")}${v2BackName()}</button></footer>`;
}
// 两项的斜切选择条：选中的那一半是黑块
function v2Pick(items, current, attr) {
  const first = String(items[0][0]) === String(current);
  return `<div class="v-subject ${first ? "at-book" : "at-solo"}">${items.map(([id, name]) =>
    `<button ${attr}="${id}" class="${String(id) === String(current) ? "on" : ""}">${name}</button>`).join("")}</div>`;
}
// 一组按钮：一个外框，中间用斜线分开（同书架「搜书 / 设定」）；主按钮那一格填黑，边也是斜的。
// items = [[属性, 文字], …]；primary = 填黑那一格的下标（-1 不填；也可以是下标数组，几格一起填黑）；tall = 大按钮（图标在上，字在下）
// flip = 反向斜切（＼）：两排按钮时第二排用，和首页斜切格一样一排正一排反
function v2Slant(items, primary = -1, tall = false, flip = false) {
  const n = items.length, s = tall ? 20 : 12;
  const at = (j, top, dx = 0) => {
    const off = (j === 0 || j === n ? 0 : (top !== flip ? s / 2 : -s / 2)) + dx;
    return `calc(${(100 * j / n).toFixed(3)}% ${off >= 0 ? "+" : "-"} ${Math.abs(off).toFixed(2)}px)`;
  };
  const dark = [].concat(primary).filter((k) => k >= 0);
  const fill = dark.map((k) => `<i class="v-slant-fill" style="clip-path: polygon(${at(k, true)} 0, ${at(k + 1, true)} 0, ${at(k + 1, false)} 100%, ${at(k, false)} 100%)"></i>`).join("");
  const cuts = items.slice(1).map((_, k) => {
    const j = k + 1;
    return `<i class="v-slant-cut" style="clip-path: polygon(${at(j, true, -0.7)} 0, ${at(j, true, 0.7)} 0, ${at(j, false, 0.7)} 100%, ${at(j, false, -0.7)} 100%)"></i>`;
  }).join("");
  return `<div class="v-slant${tall ? " tall" : ""}${flip ? " flip" : ""}">${fill}${cuts}${items.map(([attrs, text], i) => `<button ${attrs}${dark.includes(i) ? ' class="on"' : ""}>${text}</button>`).join("")}</div>`;
}
function v2SlantSplit(items, primary = -1, flip = false) {
  const n = items.length, W = 226, H = 28, s = 12, gap = 4.4;
  const dark = [].concat(primary).filter((k) => k >= 0);
  const cut = (j, top) => (W * j / n) + (top !== flip ? s / 2 : -s / 2);
  const polys = items.map((_, i) => {
    const xtl = i === 0 ? 0.7 : cut(i, true) + gap / 2;
    const xtr = i === n - 1 ? W - 0.7 : cut(i + 1, true) - gap / 2;
    const xbr = i === n - 1 ? W - 0.7 : cut(i + 1, false) - gap / 2;
    const xbl = i === 0 ? 0.7 : cut(i, false) + gap / 2;
    const on = dark.includes(i);
    return `<polygon points="${xtl.toFixed(1)},0.7 ${xtr.toFixed(1)},0.7 ${xbr.toFixed(1)},${H - 0.7} ${xbl.toFixed(1)},${H - 0.7}" fill="${on ? "var(--ink)" : "var(--paper)"}" stroke="var(--ink)" stroke-width="1.4"/>`;
  }).join("");
  const btns = items.map(([attrs, text], i) => `<button ${attrs}${dark.includes(i) ? ' class="on"' : ""}>${text}</button>`).join("");
  return `<div class="v-slant is-split"><svg viewBox="0 0 ${W} ${H}" preserveAspectRatio="none" aria-hidden="true">${polys}</svg>${btns}</div>`;
}
function v2Block(items, perRow = 2) {
  const rows = [];
  for (let i = 0; i < items.length; i += perRow) rows.push(items.slice(i, i + perRow));
  if (rows.length === 1) return v2Slant(rows[0], 0);
  return `<div class="v-slant-stack">${rows.map((row, r) => v2Slant(row, row.map((_, k) => k).filter((k) => (k + r) % 2 === 1), false, false)).join("")}</div>`;
}
// 空页：一句大字，一句灰字说接下来怎么做
function v2Empty(head, note) {
  return `<div class="v-empty"><b>${head}</b><p>${note}</p></div>`;
}
// 编号步骤（黑底白字的序号，同首页待办的计数块）
function v2Steps(steps) {
  return `<ol class="v-steps">${steps.map((s, i) => `<li><i>${i + 1}</i><div>${s}</div></li>`).join("")}</ol>`;
}

// ── 可以问的话（假数据）。一项是 [按钮上的字, 问的那句, 回答分页, 顺带做的事]。
function v2Sugs() {
  if (hereProvider() !== "agent" && !state.float) {
    return [
      ["这一页在讲什么？", "这一页在讲什么？", ["我不知道你在读哪一页。把这段念给我听，我再帮你看。"]],
      ["三国演义从哪里开始讲？", "三国演义从哪里开始讲？", ["开篇从「分久必合，合久必分」讲起。"]],
      ["明天出门要带伞吗？", "明天出门要带伞吗？", ["明天多云转小雨，18 到 22 度。", "下午三点以后有雨，出门带把伞。"]],
    ];
  }
  if (v2.quote) return v2QuoteSugs(v2.quote);
  if (state.sessionType !== "book") {
    return [
      ["记一条待办", "帮我记一下，周六去取装裱的字。", ["记下了：周六去取装裱的字。", "已经放进每日清单，首页的待办多了一条。"], () => {
        if (!state.todos.some((x) => x.text === "周六去取装裱的字")) state.todos.unshift({ text: "周六去取装裱的字", done: false });
      }],
      ["明天出门要带伞吗？", "明天出门要带伞吗？", ["明天多云转小雨，18 到 22 度。", "下午三点以后有雨，出门带把伞。"]],
      ["安排一个轻松的周末", "帮我安排一个轻松的周末。", ["周六留给户外：早上散步，下午找一家喜欢的咖啡馆。", "周日留半天读书，晚上把下一周的安排理一遍。"]],
    ];
  }
  const what = ["这一页在讲什么？", "这一页在讲什么？", answers[state.fromPage]];
  return [
    [
      what,
      ["「分久必合」是什么意思？", "「分久必合，合久必分」是什么意思？", ["天下分裂久了会统一，统一久了又会分裂。", "作者把它放在全书第一句，后面一百二十回都照着这句话走。"]],
      ["周末七国是哪七国？", "周末七国是哪七国？", ["这里的「周末」是周朝末年。七国是齐、楚、燕、韩、赵、魏、秦。", "后来秦灭了另外六国，所以说「并入于秦」。"]],
    ],
    [
      what,
      state.fontpack
        ? ["「蟠」字怎么读？", "「蟠」字怎么读？", ["读 pán，盘曲、环绕的意思。", "「蟠于椅上」就是蛇盘在椅子上。"]]
        : ["方框里是什么字？", "正文里那个方框是什么字？", ["读 pán，「盘」的意思：盘曲、环绕。这一句是说蛇盘在椅子上。", "机内的主字库没有这个字形，所以正文和我这里都只能画成方框。把扩展字库放到 SD 卡上，它就能显示。"]],
      ["温德殿是什么地方？", "温德殿是什么地方？", ["温德殿是洛阳皇宫里的一座殿，汉灵帝在这里上朝。", "书里让怪事出在御座上，是说朝廷要出事。"]],
    ],
    [
      what,
      ["雌鸡化雄是什么意思？", "雌鸡化雄是什么意思？", ["母鸡变成了公鸡。古人把它看成阴阳颠倒的凶兆。", "后文蔡邕上疏，说这是妇人和宦官干政招来的。"]],
      ["光和元年是哪一年？", "光和元年是哪一年？", ["光和是汉灵帝的年号。光和元年是公元 178 年。"]],
    ],
  ][state.fromPage];
}
function v2Lines() {
  if (onBook()) return liveLines[state.fromPage];
  return ["我在。想聊点什么？", "可以慢慢说，我听着。"];
}

// ── 进出助手页
function v2Load() {
  const s = nowTalk();
  state.answered = s.a.length > 0;
  state.answerPage = s.p;
}
function v2EnterAi(from) {
  state.aiBack = from;
  state.fromPage = state.page; // 正在读的那一页，随时可以带上
  state.sessionType = state.provider === "agent" && from === "reader" ? "book" : "standalone";
  state.liveMuted = false;
  v2Load();
  if (state.provider !== "agent") {
    log(`进入提问（${PROVIDERS[state.provider]}）。${from === "reader" ? "官方这条不带正在读的那一页。" : ""}`);
  } else if (state.sessionType === "book") {
    log(`带上《三国演义》第 ${state.page + 1} 页进入提问。${state.answered ? "这一页问过，那条注还在。" : ""}`);
  } else {
    log("进入随口问。不带书。");
  }
}
function v2LeaveAi() {
  nowTalk().p = state.answerPage;
  state.photo = false;
}
// 松手发送前：把这次问的那句和回答放进当前这一场。
function v2Commit() {
  if (hereProvider() === "agent" && !agentReady()) {
    toast(L("还没连上你的助手", "Assistant not connected"));
    return false;
  }
  const list = v2Sugs();
  const s = nowTalk();
  let i = v2.pending;
  if (i === null) i = (list.findIndex((x) => x[1] === s.q) + 1) % list.length;
  v2.pending = null;
  const [, q, a, effect] = list[i];
  Object.assign(s, { q, a, p: 0 });
  if (effect) effect();
  if (state.photo) {
    state.photo = false;
    log("照片和这句话一起发出去了。");
  }
  return true;
}
function v2SwitchSubject(type) {
  if (state.provider !== "agent" || type === state.sessionType) return;
  nowTalk().p = state.answerPage;
  const live = state.live;
  stopSession();
  state.liveMuted = false;
  state.sessionType = type;
  v2Load();
  if (live) startLive();
  log(type === "book" ? `换到「这一页」：带上第 ${state.fromPage + 1} 页。随口问那一场留着。` : "换到「随口问」：不带书。这一页的注留着。");
  render();
}
// ── 悬窗：在正文页下方问这一页、聊这一页，书页不动，不用切出去。
// 回答太长、要看以前的问答、要随口问或拍照时点「全屏」去完整助手页，同一场对话；从那里返回又回到悬窗。
function v2OpenFloat(live) {
  // 书里提问用自己的助理但还没连上：去完整页（那里有「去连接」）。用官方云时悬窗照样开，只是没有通话。
  const agent = bookProvider() === "agent";
  if (agent && !agentReady()) return live ? v2GoLive() : go("ai");
  if (live && !agent) return toast(L(`书里提问用的是${PROVIDERS[bookProvider()]}，没有通话`, "Calls need Custom"));
  if (live && !assistantCaps().live) return toast(L("这个助理还没配置通话", "This assistant has no Call set up"));
  const was = state.float;
  state.sheet = false;
  state.float = true;
  if (!was) {
    state.floatExpanded = false;
    v2FloatFollowPage();
    state.liveMuted = false;
    log(`在第 ${state.page + 1} 页下方打开悬窗${live ? "，接通" : ""}。书页不动。${state.answered ? "这一页问过，那条注接着显示。" : ""}`);
  }
  if (live && !state.live) startLive();
  render();
}
// 悬窗跟着正在读的这一页走：每一页的问答各自留着，通话不断，下一句带上新的这一页。
function v2FloatFollowPage() {
  if (state.sessionType === "book" && state.fromPage !== null) nowTalk().p = state.answerPage;
  state.aiBack = "reader";
  state.sessionType = "book";
  state.fromPage = state.page;
  v2Load();
}
function v2CloseFloat(why) {
  if (!state.float) return false;
  nowTalk().p = state.answerPage;
  stopSession();
  state.float = false;
  state.floatExpanded = false;
  v2.quote = null;
  log(`${why}：收起悬窗，接着读第 ${state.page + 1} 页。${state.answered ? "这一页的注留着。" : ""}`);
  render();
  return true;
}
// 悬窗上沿落在两行之间：在 3/4 高附近找书页上一行的下沿，不让悬窗切过半行字；全屏时原地拉满整屏。
function v2SnapFloat() {
  const float = document.querySelector(".v-float"), body = document.querySelector(".v-read .read-body");
  if (!float || !body) return;
  if (state.floatExpanded) {
    float.style.height = "100%";
    return;
  }
  const read = float.parentElement.getBoundingClientRect();
  // 从选字进来：悬窗上沿落在选中文字下面最近的一行空隙，不盖住问的那几个字。
  // 选得太靠下、剩下不到屏高的 43%（设备上 1212 里的 520 像素）时，才允许盖住一部分。
  const sel = [...body.querySelectorAll(".sel")].pop();
  if (v2.quote && sel) {
    const scale0 = read.height / float.parentElement.offsetHeight || 1;
    const minH = read.height * 520 / 1212;
    const bottom = sel.getBoundingClientRect().bottom;
    let edge = bottom + 4 * scale0;
    const walker0 = document.createTreeWalker(body, NodeFilter.SHOW_TEXT);
    const range0 = document.createRange();
    for (let node = walker0.nextNode(); node; node = walker0.nextNode()) {
      range0.selectNodeContents(node);
      for (const r of range0.getClientRects()) if (r.top >= bottom - 1 && r.top < edge) edge = r.top;
    }
    if (read.bottom - edge < minH) edge = read.bottom - minH;
    if (edge > read.top + read.height * 0.18) {
      float.style.height = `${Math.round((read.bottom - edge) / scale0)}px`;
      return;
    }
  }
  const want = read.top + read.height * 0.25;   // 3/4 高时的上沿
  let best = 0;
  const walker = document.createTreeWalker(body, NodeFilter.SHOW_TEXT);
  const range = document.createRange();
  for (let node = walker.nextNode(); node; node = walker.nextNode()) {
    range.selectNodeContents(node);
    for (const r of range.getClientRects()) if (r.bottom <= want + 6 && r.bottom > best) best = r.bottom;
  }
  // 只在 3/4 附近（上下两行以内）对齐；量不到或离谱就保留 CSS 的 75%
  // 屏幕整体是缩放画的：量到的是屏幕像素，样式高度要换回页面自己的像素
  const scale = read.height / float.parentElement.offsetHeight || 1;
  if (best && best > want - read.height * 0.12) float.style.height = `${Math.round((read.bottom - best) / scale - 8)}px`;   // 留出上沿的抖点阴影
  else float.style.height = "";
}
function v2SnapFloatSoon() {
  v2SnapFloat();
  requestAnimationFrame(v2SnapFloat);          // 排版落定后再量一次
  document.fonts?.ready.then(v2SnapFloat);     // 宋体加载完行高会变
}
function v2ExpandFloat(forceFull) {
  const next = typeof forceFull === "boolean" ? forceFull : !state.floatExpanded;
  state.floatExpanded = next;
  log(next ? `放大全屏：原地展开看全部内容，底层第 ${state.page + 1} 页不卸载。` : `缩回半屏：露出上方第 ${state.page + 1} 页正文。`);
  render();
}
function v2ToggleTts() {
  state.tts = !state.tts;
  if (!state.tts && state.speaking && !state.live) {
    cancel("reply");
    state.speaking = false;
  }
  log(state.tts ? "回答出声：已开启（保持生效）。" : "回答静音：已关闭朗读（保持生效，下次查词/提问也不出声）。");
  // 提示临时换掉状态栏中间的时间，2 秒后换回（固件 OnHeadTool → ShowNotification，用户 2026-12-10）
  state.ttsTip = state.tts ? L("回答会念出来", "Replies are read aloud") : L("回答只显示文字", "Replies are text only");
  later("ttsTip", 2000, () => { state.ttsTip = ""; render(); });
  render();
}
function v2FloatBody(s) {
  if (state.live) return v2LiveBody();
  if (state.listening) return `<div class="v-listen">${ic("mic")}<b>${L("在听", "Listening")}</b><span>${L("松开就发出去", "Release to send")}</span></div>`;
  if (s.a.length) {
    const long = !state.floatExpanded && s.a.length > 2
      ? `<button class="v-float-more" data-float-expand>${L("回答较长 · 全屏看全部", "Long answer · full screen")}${ic("go")}</button>` : "";
    return `${v2Answer(s)}${long}`;
  }
  const sugs = v2Sugs().slice(0, 2).map(([label], i) => `<button data-sug="${i}">${glyphs(esc(label))}${ic("go")}</button>`).join("");
  const qt = v2.quote && v2.quote.text.replace(/[。！？；，、]+$/, "");   // 句末的标点不跟着进引号，免得「…。」。
  const tip = v2.quote ? L(`问「${qt}」。点下面的问题，或按住说话。`, `About "${qt}". Tap a question or hold to talk.`)
    : L("正文已经带上。按住下面说话，问完接着读。", "The page is attached. Hold to talk, then keep reading.");
  return `<p class="v-float-tip">${glyphs(esc(tip))}</p><div class="v-float-sugs">${sugs}</div>`;
}
function v2Float() {
  const s = nowTalk();
  const pager = !state.live && s.a.length > 1 && !state.listening
    ? `<div class="v-pages"><button data-answer="-1" ${state.answerPage > 0 ? "" : "disabled"}>${ic("back")}</button><span>${state.speaking ? L("在说 · 短按 AI 唤醒键停下", "Speaking") : `${state.answerPage + 1} / ${s.a.length}`}</span><button data-answer="1" ${state.answerPage < s.a.length - 1 ? "" : "disabled"}>${ic("go")}</button></div>`
    : "";
  const foot = state.live
    ? `<div class="v-talk v-callbar">
      <button data-mute>${ic(state.liveMuted ? "micOff" : "mic")}${state.liveMuted ? L("取消静音", "Unmute") : L("静音", "Mute")}</button>
      <button data-interrupt>${ic("stop", "stop")}${L("打断", "Interrupt")}</button>
      <button class="tolive" data-mode="ask">${ic("x")}${L("挂断", "End")}</button></div>`
    : `<div class="v-talk${state.listening ? " rec" : ""}"><i></i><span data-hold>${state.listening ? L("松开发送", "Release to send") : L("按住说话", "Hold to talk")}</span>
      ${callEntry() ? `<button class="tolive" data-live>${ic("wave")}${L("通话", "Call")}</button>` : ""}</div>`;
  return `<div class="v-float${state.floatExpanded ? " is-full" : ""}">
    <div class="v-float-head"><b>${state.live ? L("聊这一页", "Talking about it") : v2.quote ? L("问 AI", "Ask AI") : L("问这一页", "Ask this page")}</b><span>${v2.quote && !state.live ? `「${glyphs(esc([...v2.quote.text].length > 6 ? [...v2.quote.text].slice(0, 6).join("") + "…" : v2.quote.text))}」` : L(`第 ${state.page + 1} 页`, `p.${state.page + 1}`)} · ${esc(hereProvider() === "agent" ? v2Who() : `${PROVIDERS[hereProvider()]}AI`)}</span>
      <button class="v-float-x" data-float-tts aria-label="${state.tts ? L("静音", "Mute") : L("开启朗读", "Unmute")}">${ic(state.tts ? "speaker" : "mute")}</button><button class="v-float-x" data-float-toggle aria-label="${state.floatExpanded ? L("半屏", "Half screen") : L("全屏", "Full screen")}">${ic(state.floatExpanded ? "shrink" : "expand")}</button><button class="v-float-x" data-float-close aria-label="${L("收起", "Close")}">${ic("x")}</button></div>
    <div class="v-float-body">${v2FloatBody(s)}</div>${pager}${foot}</div>`;
}
function v2Ask() {
  if (state.screen === "reader") return v2OpenFloat(false);
  if (state.screen !== "ai") return go("ai");
  if (state.live) switchMode("ask");
}
function v2GoLive() {
  if (state.screen === "reader" && bookProvider() === "agent" && agentReady()) return v2OpenFloat(true);
  if (state.screen !== "ai") go("ai");
  if (state.provider !== "agent") return toast(L("通话要用「自建」", "Calls need Custom"));
  if (!agentReady()) return render();
  if (!assistantCaps().live) return toast(L("这个助理还没配置通话", "This assistant has no Call set up"));
  if (!state.live) switchMode("live");
}
function openSetting(id) {
  state.proxyPicker = false; // 弹出列表不跨页留着，和设备一样
  officialLeafReset();
  if (state.screen === "settings") {
    state.settingsScreen = id;
    return render();
  }
  go("settings");
  state.settingsScreen = id;
  v2.direct = id;
  render();
}
const V2_PARENT = { keys: "device", keyedit: "keys", power: "device", storage: "device", lang: "device", diag: "device", about: "device", datetime: "device", proxy: "net", bt: "sound", incoming: "sound", sysfont: "read", pager: "read", library: "read" };
// 返回 true = 这次返回已经在设置里往上走了一级。
function v2Back() {
  if (state.screen === "files" && state.filesCrumbMenu) { state.filesCrumbMenu = false; render(); return true; }
  if (state.screen === "sms" && state.smsCompose) { state.smsCompose = false; render(); return true; }
  if (state.screen === "sms" && state.smsThread) { state.smsThread = null; render(); return true; }
  if (state.screen === "tasks" && state.taskOpen >= 0) { state.taskOpen = -1; render(); return true; }
  if (state.screen === "wgen" && state.wgen.checking) { state.wgen.checking = false; render(); return true; }
  if (state.screen === "wgen" && state.wgen.picking) { state.wgen.picking = false; render(); return true; }
  if (state.screen === "wgen") { cancel("wgen"); if (state.wgen.phase === "drawing") log("返回：不画了。"); state.wgen.phase = "idle"; }
  if (state.screen === "transfer" && state.xferView) { state.xferView = null; render(); return true; }
  // 同固件：排版子页先回排版首页，字体列表回排版，其余回工具首页
  if (state.screen === "reader" && state.sheet && state.sheetTab === "type" && state.typePage) { state.typePage = null; render(); return true; }
  if (state.screen === "reader" && state.sheet && state.sheetTab === "fonts") { state.sheetTab = "type"; render(); return true; }
  if (state.screen === "reader" && state.sheet && state.sheetTab !== "home") {
    state.sheetTab = "home";
    state.typePage = null;
    log("返回：回到工具首页。");
    render();
    return true;
  }
  if (state.screen === "ai" && state.floatExpanded && stack[stack.length - 1] === "reader") {
    // 从悬窗点「全屏」出来的：回到书页，悬窗还在，通话不断
    v2LeaveAi();
    state.floatExpanded = false;
    state.screen = stack.pop();
    state.float = true;
    v2FloatFollowPage();
    log(`回到第 ${state.page + 1} 页，悬窗还在。${state.live ? "通话没断。" : ""}`);
    flash();
    render();
    return true;
  }
  if (state.screen === "shelf" && state.libBook) { closeLibDetail(); return true; }
  if (state.screen === "shelf" && state.libOpds) {
    if (state.libOpdsBrowse !== null) { state.libOpdsBrowse = null; render(); return true; }
    state.libOpds = false; render(); return true;
  }
  if (state.screen !== "settings") return false;
  if (state.uFontGuide) { state.uFontGuide = false; render(); return true; }
  if (officialLeafBack()) return true;   // 2.0.90 改时间 / 选时区 / 铃声列表：先回到上一级
  // 和设备一样：协议或加密方式的弹出列表开着时，返回键先关掉列表，还留在代理页。
  if (state.settingsScreen === "proxy" && state.proxyPicker) {
    state.proxyPicker = false;
    render();
    return true;
  }
  if (state.settingsScreen === "talk" && state.assistantDetail) {
    if (state.assistantUnpair) state.assistantUnpair = false;
    else state.assistantDetail = null;
    render();
    return true;
  }
  if (state.settingsScreen === "talk" && (state.assistantSetup || state.assistantUnpair || state.assistantAdvanced)) {
    if (state.assistantSetup) SetupPage.reset();
    state.assistantSetup = false;
    state.assistantUnpair = false;
    state.assistantAdvanced = false;
    state.localService = false;
    render();
    return true;
  }
  if (state.settingsScreen === "library" && state.libAddOpen) {
    if (state.kbOpen) { state.kbOpen = false; state.kbPy = ""; render(); return true; }
    state.libAddOpen = false;
    render();
    return true;
  }
  const at = state.settingsScreen;
  // 在总览，或者是从别的页面直接跳进这一项的：回到来的地方
  if (at === "list" || at === v2.direct) return false;
  state.settingsScreen = V2_PARENT[at] || "list";
  render();
  return true;
}
// 灰键：首页两屏之间翻。
function settingsPaneEl() {
  return simRoot.querySelector(".v-pane, .set .pane");
}
function scrollSettings(dir) {
  const el = settingsPaneEl();
  if (!el || el.scrollHeight <= el.clientHeight + 8) return false;
  const step = Math.max(72, Math.round(el.clientHeight * 0.72));
  const next = Math.max(0, Math.min(el.scrollHeight - el.clientHeight, el.scrollTop + dir * step));
  if (next === el.scrollTop) {
    log(dir < 0 ? "已经到这一页的顶。" : "已经到这一页的底。");
    return true;
  }
  el.scrollTop = next;
  return true;
}

// 首页是第 0 屏；全部应用每屏 10 个（两列五行），从第 1 屏往后排。
const V2_APPS_PER_PAGE = 10;
function v2AppPages() {
  return Math.max(1, Math.ceil(v2AppList().length / V2_APPS_PER_PAGE));
}
function v2HomeGo(n) {
  if (n === state.homePage) return;
  state.homePage = n;
  flash();
  render();
}
// 首页叫「首页」，后面每一屏都是「全部应用」（左下角页码说第几屏）。
function v2HomePageName(n) {
  return n === 0 ? L("首页", "Home") : L("全部应用", "All apps");
}
// 两颗灰键各通向哪里：[左, 右]，没有就是空字符串。
// 「更多应用」不是某一屏的名字，说的是那个方向还有应用：第 1 屏往右、最后一屏往左都写它。
function v2HomeKeys() {
  const n = state.homePage, last = v2AppPages();
  const more = L("更多应用", "More apps");
  const left = n === 0 ? "" : n === 1 ? L("首页", "Home") : more;
  const right = n === 0 ? L("全部应用", "All apps") : n < last ? more : "";
  return [left, right];
}
// 页脚的两个标签正对屏幕下面的两颗灰键，点字和按键一样。lead 放在左边（应用屏是页码，首页空着）。
function v2KeyFoot(lead, extra = "") {
  const n = state.homePage;
  const [l, r] = v2HomeKeys();
  const left = l ? `<button class="v-key-l" data-homepage="${n - 1}">${ic("back")}${l}</button>` : "";
  const right = r ? `<button class="v-key-r" data-homepage="${n + 1}">${r}${ic("go")}</button>` : "";
  return `<footer class="v-foot v-keyfoot${extra}">${lead}${left}${right}</footer>`;
}
// 灰键：首页 ⇄ 全部应用第 1 屏 ⇄ 第 2 屏 …
function v2Chin(dir) {
  if (state.screen !== "home") return false;
  const n = Math.min(v2AppPages(), Math.max(0, state.homePage + dir));
  if (n === state.homePage) {
    log(n === 0 ? "已经是首页。" : "已经是全部应用的最后一屏。");
    return true;
  }
  log(n === 0 ? "灰键：回到首页。" : `灰键：全部应用第 ${n} / ${v2AppPages()} 屏。`);
  v2HomeGo(n);
  return true;
}

// ── 首页
function v2Who() {
  if (hereProvider() !== "agent") return `${PROVIDERS[hereProvider()]} · ${L("官方订阅", "official plan")}`;
  const current = state.assistants.find((item) => item.id === state.activeAssistant);
  return agentReady() ? `${current?.name || L("自建", "Custom")} · ${state.gatewayKind}` : L("自建 · 还没配对", "Custom · not paired");
}
function v2Home() {
  if (state.homePage > 0) return v2Apps();
  const agent = state.provider === "agent";
  const liveOk = agent && agentReady() && assistantCaps().live;
  const open = state.todos.filter((x) => !x.done);
  const pct = Math.round(((state.page + 1) / pages.length) * 100);
  // 首页永远是两块斜切（用户 2026-12-09）：
  // 左边：能打电话（外置卡）→ 4G 通话，否则提问（提问另有 AI 实体键，按住就问）；
  // 右边：助理能通话 → AI 通话；不能而左边是电话 → 提问；都没有 → 接着读，下面原来放书的位置让给待办。
  // 页脚左下角不再放「打电话」。
  const call = callEntry();
  const phone = v2HasPhone();
  const askRight = !call && phone;
  const pairArt = `<polygon class="dark" ${phone ? `data-go="phone"` : "data-ask"} points="0.6,0.6 127,0.6 96,133.4 0.6,133.4" />
        <polygon ${call ? `class="${liveOk ? "" : "off"}" data-live` : askRight ? "data-ask" : `data-go="reader"`} points="134,0.6 221.4,0.6 221.4,133.4 103,133.4" />`;
  const leftBlock = phone
    ? `<div class="v-ask">${ic("phone")}<b>${L("4G 通话", "4G Call")}</b><span>${L("蜂窝通话", "Cellular call")}</span></div>`
    : `<div class="v-ask">${ic("mic")}<b>${L("提问", "Ask")}</b><span>${L("按住，说一句", "Hold and say it")}</span></div>`;
  const callBlock = call
    ? `<div class="v-call${liveOk ? "" : " off"}">${ic("wave")}<b>${L("AI 通话", "AI Call")}</b><span>${liveOk ? L("接通就聊", "Just talk") : L("还没配置通话", "Call not set up")}</span></div>`
    : askRight
    ? `<div class="v-call">${ic("mic")}<b>${L("提问", "Ask")}</b><span>${L("按住，说一句", "Hold and say it")}</span></div>`
    : `<div class="v-call v-read-block">${ic("book")}<i class="v-track"><i style="width:${pct}%"></i></i><b>${L("接着读", "Read")}</b><span>${L("三国演义 · 第", "Three Kingdoms · p.")} ${state.page + 1} ${L("页", "")}</span></div>`;
  const bookCard = `<button class="v-book" data-go="reader">
      <span class="v-cover">三国<br>演义</span>
      <span class="v-book-main"><b>三国演义</b><em>${L("第一回 · 第", "Ch. 1 · p.")} ${state.page + 1} / ${pages.length} ${L("页", "")}</em><i class="v-track"><i style="width:${pct}%"></i></i></span>
      <span class="v-wedge">${L("接着读", "Read")}${ic("go")}</span>
    </button>
    <button class="v-todo" data-go="tasks"><b>${open.length}</b><span>${open.length ? esc(open[0].text) : L("今天没有待办", "Nothing to do today")}</span>${open.length > 1 ? `<em>${L(`还有 ${open.length - 1} 条`, `+${open.length - 1}`)}</em>` : ""}${ic("go")}</button>`;
  const todoList = `<button class="v-todos" data-go="tasks">
      <span class="v-todos-head"><b>${L("今天的待办", "Today")}</b><em>${open.length ? L(`${open.length} 条没做`, `${open.length} open`) : ""}</em>${ic("go")}</span>
      ${open.length
        ? open.slice(0, 3).map((x) => `<span class="v-todos-item"><i></i><span>${esc(x.text)}</span></span>`).join("")
        : `<span class="v-todos-none">${L("今天没有待办", "Nothing to do today")}</span>`}
    </button>`;
  // 首页已有大字时间，状态栏中间不再写时间
  return `${bar("")}<main class="v-home">
    <section class="v-hero">
      <div class="v-c-date">${L("11月17日 周二 · 丙午年十月初八", "Tuesday, 17 November")}</div>
      <div class="v-c-time">10<i>:</i>48</div>
      ${v2DateSub()}
      <div class="v-ai-hint">${sbWave()}</div>
      <div class="v-ai-note">${L("按住提问", "Hold to ask")}</div>
    </section>
    <button class="v-who" data-setting="talk"><i class="${!agent || agentReady() ? "on" : ""}"></i><span>${v2Who()}</span>${ic("go")}</button>
    <section class="v-pair">
      <svg viewBox="0 0 222 134" width="222" height="134">
        <pattern id="v-dither" width="3" height="3" patternUnits="userSpaceOnUse"><rect width="1" height="1" fill="#111"/></pattern>
        ${pairArt}
      </svg>
      ${leftBlock}
      ${callBlock}
    </section>
    ${call || phone ? bookCard : todoList}
    ${v2KeyFoot("", " v-home-foot")}
  </main>`;
}

function v2AppList() {
  return [
    ["detail", L("阅读", "Reading"), "@book"], ["shelf", L("书架", "Shelf"), "@shelf"],
    ["tasks", t("todos"), "@tasks"], ["phone", L("电话", "Phone"), "@phone"],
    ["sms", L("短信", "SMS"), "@newchat"], ["files", L("文件", "Files"), "@folder"],
    ["transfer", t("cloud"), "@upload"], ["buddy", "workbuddy", "@buddy"],
    ["wallpaper", t("walls"), "@wall"], ["store", t("shop"), "@store"],
    ["settings", t("gear"), "@tune"],
    // 从应用商店装的排在后面，和真机一样
    ...state.storeInstalled.map((name) => ["store", name, "@app"]),
  ];
}
// 第二屏：斜切应用格。设置 → 显示里的应用样式只管这一屏。
// 页脚和其他页面一样：左边页码（只有一屏时不写），右边「‹ 今天」——在哪一屏都直接回首页。
function v2Apps() {
  const pages = v2AppPages();
  const page = Math.min(state.homePage, pages);
  const list = v2AppList().slice((page - 1) * V2_APPS_PER_PAGE, page * V2_APPS_PER_PAGE);
  const foot = v2KeyFoot(`<span class="v-pg">${pages > 1 ? `${page} / ${pages}` : ""}</span>`);
  const title = v2HomePageName(page);
  const theme = state.theme === "pixel" ? "slash" : state.theme;
  if (theme !== "slash") {
    const cells = list.map(([go, name, icon]) => {
      const img = icon[0] === "@" ? ic(icon.slice(1)) : `<img src="${SIM_IMAGES[`ic_app_home_${icon}.png`]}" alt="" />`;
      return `<button class="v-cell ${theme}" data-go="${go}">${img}<span>${name}</span></button>`;
    }).join("");
    return `${bar()}<main class="v-apps"><h2>${title}</h2><div class="v-cells">${cells}</div>${foot}</main>`;
  }
  const step = Math.floor(328 / (V2_APPS_PER_PAGE / 2));
  const H = step - 8;
  const drawn = list.map(([go, name, icon], i) => {
    const row = Math.floor(i / 2);
    const side = i % 2;
    const dark = (row + side) % 2 === 0;
    const y0 = row * step + 0.6;
    const y1 = y0 + H;
    const [top, bottom] = row % 2 ? [96, 140] : [140, 96];
    const points = side === 0 ? `12.6,${y0} ${top},${y0} ${bottom},${y1} 12.6,${y1}` : `${top + 7},${y0} 233.4,${y0} 233.4,${y1} ${bottom + 7},${y1}`;
    const cy = y0 + H / 2;
    const ix = side === 0 ? (name.length > 5 ? 17 : 23) : 195;
    const art = icon[0] === "@"
      ? `<svg x="${ix}" y="${cy - 16}" width="32" height="32" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round">${V2_ICONS[icon.slice(1)]}</svg>`
      : `<image href="${SIM_IMAGES[`ic_app_home_${icon}.png`]}" x="${ix}" y="${cy - 16}" width="32" height="32"${dark ? ' filter="url(#invert)"' : ""} />`;
    const long = name.length > 5 ? ' class="long"' : "";
    const text = side === 0
      ? `<text${long} x="${ix + 37}" y="${cy + 4.5}">${name}</text>`
      : `<text${long} x="${ix - 6}" y="${cy + 4.5}" text-anchor="end">${name}</text>`;
    return `<g class="tile${dark ? " dark" : ""}" data-go="${go}"><polygon points="${points}" />${art}${text}</g>`;
  }).join("");
  return `${bar()}<main class="v-apps"><h2>${title}</h2>
    <svg class="tiles" viewBox="0 0 246 324" width="246" height="324">
      <filter id="invert"><feColorMatrix type="matrix" values="-1 0 0 0 1 0 -1 0 0 1 0 0 -1 0 1 0 0 0 1 0" /></filter>${drawn}
    </svg>${foot}</main>`;
}

// ── 助手页：提问和通话是同一页的两种说法；「这一页 / 随口问」是谈哪件事。
function v2Welcome(book) {
  const sugs = v2Sugs().map(([label], i) => `<button data-sug="${i}"><i>${i + 1}</i><span>${label}</span>${ic("go")}</button>`).join("");
  const h = book ? L("问这一页", "Ask about this page") : L("想问什么？", "What's on your mind?");
  const p = state.provider !== "agent"
    ? L("按住说话，松开发送。", "Hold to talk, release to send.")
    : book ? L("正文已经带上，不用念给我听。", "The page is attached.") : L("不带书。待办、天气，随便聊。", "No book. Tasks, weather, anything.");
  return `<div class="v-welcome"><h2>${h}</h2><p>${p}</p><div class="v-sugs">${sugs}</div></div>`;
}
// 按住说话的面板（方案，用户 2026-12-09）：一按下就进提问页，联网和录音同时开始；正中间粗竖条跟着声音跳
// （真机用局部快刷，每秒 3–4 次），下面一行写现在到哪一步。联网进度也在这里，不再占状态栏下面一行。
// 还没有问答时放在页面正中；已经有问答时同一个面板盖在内容中间，松手就收起，露出「我：（正在识别…）」。
// 波形照首页「声波」图标的样子：细线、圆头、左右对称、中间高两边低。没声音时收成一排小圆点，
// 说话时跟着声音起伏。真机按麦克风电平一格一格地刷（局部快刷），这里每 0.22 秒换一格、用假的说话节奏。
const V2_WAVE_N = 25, V2_WAVE_STEP = 6, V2_WAVE_H = 48;
function v2WaveLines(heights) {
  return heights.map((h, i) => {
    const x = (i + 0.5) * V2_WAVE_STEP, half = Math.max(0.01, h / 2);
    return `<line x1="${x}" x2="${x}" y1="${(V2_WAVE_H / 2 - half).toFixed(1)}" y2="${(V2_WAVE_H / 2 + half).toFixed(1)}"/>`;
  }).join("");
}
function v2ListenPanel() {
  const linking = state.listenLink === "connecting";
  const title = linking ? L("正在连接", "Connecting") : L("在听", "Listening");
  const hint = linking ? L("可以直接说，说完松手", "Start talking, release when done") : L("说完松手就发出去", "Release to send");
  const wave = `<svg class="v-wave" data-n="${V2_WAVE_N}" viewBox="0 0 ${V2_WAVE_N * V2_WAVE_STEP} ${V2_WAVE_H}" aria-hidden="true">${v2WaveLines(Array(V2_WAVE_N).fill(0))}</svg>`;
  return `<div class="v-listen${linking ? " linking" : ""}">${wave}<b>${title}</b><span>${hint}</span></div>`;
}
// 已经有问答：不盖面板，新的一行「问」后面直接接一条小波形（用户 2026-12-09：擦得少）。
// 松手后这一行原地换成「（正在识别…）」，再换成原话。连接中在波形后面写一个小「连接中」。
// 气泡里的小波形只用中间 11 根（用户 2026-12-09：太长了难看）
const V2_WAVE_IN = 11;
function v2ListenInline() {
  const linking = state.listenLink === "connecting";
  const wave = `<svg class="v-wave v-wave-in" data-n="${V2_WAVE_IN}" viewBox="0 0 ${V2_WAVE_IN * V2_WAVE_STEP} ${V2_WAVE_H}" preserveAspectRatio="none" aria-hidden="true">${v2WaveLines(Array(V2_WAVE_IN).fill(0))}</svg>`;
  return `<div class="v-qa v-next"><p class="q me">${linking ? `<em class="v-linking">${L("连接中", "Connecting")}</em>` : ""}${wave}<b>${L("：我", " :Me")}</b></p></div>`;
}
// 假的人声：一句话里有几个音节的起伏，句间停顿时回到一排圆点。每条波形按自己的根数算包络（中间高两边低）。
// 和固件一样（assistant_listen.cc）：中间那根是最新的电平，旧的一格格往两边推开，像波纹（用户 2026-12-10：要灵动）
const v2Wave = { t: 0, level: 0, history: Array(13).fill(0), last: new WeakMap() };
function v2WaveHeights(n, prev) {
  const center = (n - 1) / 2, K = v2Wave.history.length - 1;
  return Array.from({ length: n }, (_, i) => {
    const k = Math.abs(i - center);
    const slot = Math.min(K, Math.floor(k * K / Math.max(1, center)));
    const envelope = 0.35 + 0.65 * Math.cos((center ? k / center : 0) * Math.PI / 2);
    const target = v2Wave.history[slot] * envelope * (0.7 + 0.3 * Math.random()) * (V2_WAVE_H - 6);
    const before = prev?.[i] ?? 0;
    return target > before ? target : before * 0.45 + target * 0.55;
  });
}
function v2WaveTick() {
  const svgs = document.querySelectorAll(".v-wave");
  v2Wave.t += 1;
  const phase = v2Wave.t % 14;
  v2Wave.level = phase < 10 ? 0.35 + 0.65 * Math.abs(Math.sin(v2Wave.t * 1.7)) * (0.6 + 0.4 * Math.random()) : 0;
  v2Wave.history.unshift(v2Wave.level);
  v2Wave.history.pop();
  for (const svg of svgs) {
    const heights = v2WaveHeights(Number(svg.dataset.n), v2Wave.last.get(svg));
    v2Wave.last.set(svg, heights);
    svg.innerHTML = v2WaveLines(heights);
  }
}
setInterval(v2WaveTick, 180);
// 聊天像飞书（用户 2026-12-09/10）：我的话靠右，「我」在最右边写成「：我」（像头像在右），不加框；助理的话靠左，
// 开头写它的名字（「杜春庭：」，官方云写「百问：」，没有名字才写「AI：」）
function v2AiName() {
  const provider = hereProvider();
  if (provider !== "agent") return PROVIDERS[provider] || "AI";
  return state.assistants.find((item) => item.id === state.activeAssistant)?.name || "AI";
}
function v2Answer(s, next = false) {
  const n = Math.min(state.answerPage, s.a.length - 1);
  return `<div class="v-qa${next ? " v-next" : ""}"><p class="q me"><span>${glyphs(esc(s.q))}</span><b>${L("：我", " :Me")}</b></p>${s.a[n] ? `<p class="a"><b>${esc(v2AiName())}${L("：", ": ")}</b>${glyphs(esc(s.a[n]))}</p>` : ""}</div>`;
}
function v2LiveBody() {
  const say = v2Lines();
  // 字幕整页换。AI 说完后上一句留在屏上，只刷上面那条状态。
  const text = state.caption || (state.liveIndex > 0 ? say[(state.liveIndex - 1) % say.length] : "");
  const st = state.speaking
    ? ["is-speak", L("在说", "Speaking"), state.liveMuted ? L("麦克风关着，这段照常放完", "Mic is off") : L("短按 AI 唤醒键打断", "Short-press AI key to interrupt")]
    : state.liveMuted
      ? ["is-mute", L("静音", "Muted"), L("麦克风关着，助手听不到", "The assistant cannot hear you")]
      : ["is-listen", L("在听", "Listening"), L("直接说，不用按键", "Just speak")];
  return `<div class="v-live"><div class="v-state ${st[0]}"><span class="v-bars">${"<i></i>".repeat(7)}</span><b>${st[1]}</b><em>${st[2]}</em></div>
    <p class="v-caption${state.speaking ? "" : " past"}">${text ? glyphs(esc(text)) : L("接通了。想到什么就说。", "Connected. Say anything.")}</p></div>`;
}
function v2Ai() {
  const agent = state.provider === "agent";
  const ready = !agent || agentReady();
  const book = onBook();
  const s = nowTalk();
  const who = agent ? v2Who() : `${PROVIDERS[state.provider]} AI`;
  // 提问页右上角：一个斜切按钮组，左格「新对话」、右格喇叭（回答出声 / 只看字，和悬窗、设置同一个开关）。
  // 没有对话时新对话不藏（外框会缺一块），图标画成虚线、点不动；通话页整组不放（固件 assistant_screen.cc）
  // 用户 2026-12-10 选的：斜切文字按钮组「新对话 / 朗读」；朗读开着那一格是黑的，关着是白的（字不变）。
  // 没有对话时没有「新对话」，只剩「朗读」一格（以前画成虚线图标，看着像坏了）
  const canNew = s.a.length && !state.listening;
  const ttsCell = [`data-float-tts aria-pressed="${state.tts}" aria-label="${L("朗读", "Read aloud")}"`, L("朗读", "Read aloud")];
  const tools = state.live ? "" : `<div class="v-head-tools${canNew ? "" : " single"}">${canNew
    ? v2Slant([[`data-new aria-label="${L("新对话", "New chat")}"`, L("新对话", "New chat")], ttsCell], state.tts ? 1 : -1)
    : v2Slant([ttsCell], state.tts ? 0 : -1)}</div>`;
  let top = "";
  if (agent) {
    top = `<div class="v-subject ${book ? "at-book" : "at-solo"}">
      <button data-subject="book" class="${book ? "on" : ""}">${ic("book")}${L("这一页", "This page")}</button>
      <button data-subject="standalone" class="${book ? "" : "on"}">${L("随口问", "Anything")}</button></div>`;
    if (book) {
      top += `<button class="v-quote" data-quote><span>三国演义 · 第一回 · ${L("第", "p.")} ${state.fromPage + 1} ${L("页", "")}</span>
        <p>${glyphs(esc(pages[state.fromPage][0]))}</p></button>`;
    }
  } else if (state.aiBack === "reader") {
    top = `<button class="v-warn" data-setting="talk"><span>${PROVIDERS[state.provider]}${L("拿不到正在读的这一页。换成「自建」才会带上。", " cannot see the page you are reading.")}</span>${ic("go")}</button>`;
  }
  let body;
  if (!ready) {
    body = `<div class="v-setup"><h2>${L("还没连上你的助手", "Assistant not connected")}</h2><p>${L("用手机或电脑添加一个助理，提问和通话都走你自己的 OpenClaw 或 Hermes。", "Add one from your phone or computer. Ask and Call then go to your own OpenClaw or Hermes.")}</p>
      <button class="v-solid" data-setting="talk">${L("去连接", "Connect")}${ic("go")}</button></div>`;
  } else if (state.live) body = v2LiveBody();
  else if (state.listening && !s.a.length) body = v2ListenPanel();
  else if (state.listening) body = v2Answer(s) + v2ListenInline();
  else if (state.prevQa) body = v2Answer(state.prevQa) + v2Answer(s, true);   // 新的一问接在旧问答下面，回答到了再翻过去
  else if (s.a.length) body = v2Answer(s);
  else body = v2Welcome(book);

  let foot = "";
  if (ready && state.live) {
    // 通话里沿用提问页的胶囊条：左边「静音」「打断」，右边是和「通话」同位置、同斜切的黑色「挂断」（照真机）。
    foot = `<div class="v-talk v-callbar">
      <button data-mute>${ic(state.liveMuted ? "micOff" : "mic")}${state.liveMuted ? L("取消静音", "Unmute") : L("静音", "Mute")}</button>
      <button data-interrupt>${ic("stop", "stop")}${L("打断", "Interrupt")}</button>
      <button class="tolive" data-mode="ask">${ic("x")}${L("挂断", "End")}</button></div>`;
  } else if (ready) {
    const pager = s.a.length && !state.listening
      ? `<div class="v-pages"><button data-answer="-1" ${state.answerPage > 0 ? "" : "disabled"}>${ic("back")}</button><span>${state.speaking ? L("在说 · 短按 AI 唤醒键停下", "Speaking") : `${state.answerPage + 1} / ${s.a.length}`}</span><button data-answer="1" ${state.answerPage < s.a.length - 1 ? "" : "disabled"}>${ic("go")}</button></div>`
      : "";
    const cam = state.provider === "baiwen" || agent
      ? `<button class="v-cam" data-v2photo aria-label="${state.photo ? L("重拍", "Retake photo") : L("拍照", "Take photo")}" ${state.listening ? "disabled" : ""}>${ic("cam")}</button>` : `<i></i>`;
    const holdWord = state.listening ? L("松开发送", "Release to send") : L("按住说话", "Hold to talk");
    const attachment = state.photo && !state.listening ? `<div class="v-photo-pending">
      <span role="status">${ic("wall")}${L("照片待发送", "Photo attached")}</span><button data-v2photo-remove aria-label="${L("移除照片", "Remove photo")}">${ic("x")}</button>
    </div>` : "";
    foot = `${pager}${attachment}<div class="v-talk v-askbar${state.listening ? " rec" : ""}">${cam}<span data-hold>${holdWord}</span>
      ${callEntry() ? `<button class="tolive" data-live>${ic("wave")}${L("通话", "Call")}</button>` : ""}</div>`;
  }
  return `${bar()}<main class="v-page v-ai">${v2Head(state.live ? L("通话", "Call") : L("提问", "Ask"), who, tools, true)}${top}
    <div class="v-body">${body}</div>${foot}</main>`;
}

// ── 正文：像一页纸书。页眉只放章节，页码在页脚正中。页面上不放按钮。
// 点屏幕中间打开工具面板：问、目录、书签、排版，一次只露一项。问过的页右上角有「注」。
const V2_CHAPTERS = [
  ["第一回", "宴桃园豪杰三结义"],
  ["第二回", "张翼德怒鞭督邮"],
  ["第三回", "议温明董卓叱丁原"],
];
function v2Chapter() {
  return V2_CHAPTERS[Math.min(state.page, V2_CHAPTERS.length - 1)];
}
function v2SheetHome() {
  const [hui, title] = v2Chapter();
  const here = state.bookmarks.includes(state.page);
  const items = [
    ["ask", "mic", L("问这一页", "Ask this page"), L("带着这一页的正文", "This page goes with it")],
    ["toc", "shelf", L("目录", "Contents"), `${hui}　${title}`],
    ["marks", "book", L("书签", "Bookmarks"), here ? L("这一页夹着", "This page is marked") : L(`${state.bookmarks.length} 处`, `${state.bookmarks.length}`)],
    ["type", "sentence", L("排版", "Type"), `${state.fontName} ${state.fontSize}`],
    ["listen", "speaker", L("听书", "Listen"), state.audiobookOn ? `${L("正在念", "Reading aloud")} · ${state.audiobookVoice || V2_VOICES[0]}` : state.audiobookVoice || V2_VOICES[0]],
  ];
  if (callEntry()) items.splice(1, 0, ["talk", "wave", L("聊这一页", "Talk about it"), L("边读边说，不离开书", "Stay on the page")]);
  return `<div class="v-tool-home">${items.map(([id, icon, name, sub]) =>
    `<button data-tool="${id}">${ic(icon)}<span><b>${name}</b><em>${sub}</em></span>${ic("go", "chev")}</button>`).join("")}</div>`;
}
function v2SheetToc() {
  return V2_CHAPTERS.map(([hui, title], i) =>
    `<button class="v-tool-row${i === Math.min(state.page, V2_CHAPTERS.length - 1) ? " on" : ""}" data-toc="${i}"><b>${hui}</b><span>${title}</span></button>`).join("");
}
function v2SheetMarks() {
  const here = state.bookmarks.includes(state.page);
  const rows = state.bookmarks.length
    ? [...state.bookmarks].sort((a, b) => a - b).map((p) => {
      const i = state.bookmarks.indexOf(p);
      const [hui] = V2_CHAPTERS[Math.min(p, V2_CHAPTERS.length - 1)];
      return `<button class="v-tool-row" data-mark="${i}"><b>${L("第", "p.")} ${p + 1} ${L("页", "")}</b><span>${hui}${p === state.page ? L(" · 这一页", " · here") : ""}</span></button>`;
    }).join("")
    : `<p class="v-tool-empty">${L("还没有书签。夹上这一页，下次从首页接着读。", "None yet. Mark this page to resume from Home.")}</p>`;
  return `${rows}<button class="v-tool-add" data-addmark>${here ? L("去掉这一页的书签", "Remove this bookmark") : L("夹上这一页", "Bookmark this page")}</button>`;
}
// 排版（固件 book_settings_sheet.cc BuildValetSettingsHome）：字号、字体、边距、行距直接改，其余九项在「更多」方格里点进去。
// 选择都是斜切条（选中的那格填黑），数值是「减 | 数 | 加」，开关是「关闭 | 开启」。
const V2_TYPE_PAGES = [["orient", "阅读方向", "Orientation"], ["footer", "底栏信息", "Footer info"], ["tap", "触摸分区", "Tap zones"],
  ["bg", "阅读背景", "Background"], ["writing", "文字排版", "Text layout"], ["aa", "抗锯齿", "Anti-aliasing"],
  ["spacing", "细调间距", "Fine spacing"], ["underline", "下划线", "Underline"], ["turn", "翻页设置", "Page turn settings"]];
const v2TypeSeg = (items, isOn, attr) => v2Slant(items.map(([v, n]) => [`${attr}="${v}"`, n]), items.map(([v], i) => (isOn(v) ? i : -1)).filter((i) => i >= 0));
const v2TypeNum = (key, value, unit = "px", minus = L("减小", "Decrease"), plus = L("增加", "Increase")) =>
  `<div class="v-type-row">${v2Slant([[`data-rs-num="${key}:-"`, minus], ["data-num-now", `<b>${value}${unit ? ` ${unit}` : ""}</b>`], [`data-rs-num="${key}:+"`, plus]])}</div>`;
const v2TypeSwitch = (on, attr) => v2Slant([[`${attr}="off"`, L("关闭", "Off")], [`${attr}="on"`, L("开启", "On")]], on ? 1 : 0);
function v2TypeGrid() {
  const vals = { ...Object.fromEntries(V2_TYPE_PAGES.map(([id]) => [id, rsSummary(id)])), spacing: L("段距 · 缩进", "Gaps · indent") };
  return `<div class="v-type-grid">${V2_TYPE_PAGES.map(([id, zh, en]) => `<button data-type-page="${id}"><span>${L(zh, en)}</span><b>${vals[id]}</b>${ic("go", "chev")}</button>`).join("")}</div>`;
}
function v2SheetType() {
  const miss = missingGlyphs(state.page);
  const r = state.rs;
  const p = state.typePage;
  const fontLabel = { MiSans: "MiSans", "Source Han": L("思源黑体", "Source Han"), Song: L("宋体", "Song") };
  if (!p) {
    const margins = [["narrow", L("窄", "Narrow")], ["standard", L("标准", "Std")], ["wide", L("宽", "Wide")], ["very", L("很宽", "Wider")]];
    const gaps = [["compact", L("紧", "Tight")], ["standard", L("标准", "Std")], ["relaxed", L("松", "Loose")], ["very", L("很松", "Looser")]];
    return `<div class="v-type">
      <label>${L("字号", "Size")}</label><div class="v-type-row">${v2Slant([['data-size="-"', L("小一点", "Smaller")], ["data-size-now", `<b>${state.fontSize} px</b>`], ['data-size="+"', L("大一点", "Larger")]])}</div>
      <label>${L("字体", "Font")}</label><button class="v-pack" data-tool="fonts"><span>${fontLabel[state.fontName] || state.fontName}</span>${ic("go")}</button>
      <label>${L("边距", "Margins")}</label>${v2TypeSeg(margins, (v) => v === state.margin, "data-margin")}
      <label>${L("行距", "Line spacing")}</label>${v2TypeSeg(gaps, (v) => v === state.spacing, "data-spacing")}
      <label>${L("更多", "More")}</label>${v2TypeGrid()}
      <button class="v-pack" data-setting="read"><span>${L("扩展字库", "Extended fonts")}：${state.fontpack ? L("已安装", "installed") : L(miss ? `未安装，这一页缺 ${miss} 个字` : "未安装", "not installed")}</span>${ic("go")}</button>
    </div>`;
  }
  let body = "";
  if (p === "orient") body = `<label>${L("阅读方向", "Orientation")}</label>${v2TypeSeg([["portrait", L("竖屏", "Port.")], ["left", L("左横", "Left")], ["right", L("右横", "Right")], ["auto", L("自动", "Auto")]], (v) => r.orient === v, "data-rs-orient")}`;
  else if (p === "bg") body = `<label>${L("阅读背景", "Background")}</label>${v2TypeSeg([[0, L("关闭", "Off")], [1, L("方格", "Grid")], [2, L("点阵", "Dots")], [3, L("自定义", "Custom")]], (v) => r.bg === v, "data-rs-bg")}`;
  else if (p === "footer") {
    // 五项拆两排：第二排斜线反过来，排与排共用一条线
    const bits = [[1, L("章节名", "Chapter")], [16, L("百分比进度", "Percentage")], [32, L("页码", "Page number")], [8, L("时间", "Time")], [4, L("电量", "Battery")]];
    const on = (v) => (state.footerMask & v) !== 0;
    const row = (items, flip) => v2Slant(items.map(([v, n]) => [`data-rs-footbit="${v}"`, n]), items.map(([v], i) => (on(v) ? i : -1)).filter((i) => i >= 0), false, flip);
    body = `<label>${L("底栏信息", "Footer info")}</label><div class="v-slant-stack">${row(bits.slice(0, 2), false)}${row(bits.slice(2), true)}</div>
      <label>${L("信息布局", "Information layout")}</label>${v2TypeSeg([["bottom", L("全部底部", "All at bottom")], ["split", L("上下分栏", "Top and bottom")], ["custom", L("自定义布局", "Custom layout")]], (v) => (state.footerLayout || "bottom") === v, "data-rs-footlayout")}
      ${state.footerLayout === "custom" ? readerFooterSelectors() : ""}`;
  } else if (p === "writing") {
    body = `<label>${L("对齐方式", "Alignment")}</label>${v2TypeSeg([["left", L("左对齐", "Left")], ["justify", L("两端对齐", "Justified")]], (v) => (state.textAlign || "justify") === v, "data-rs-align")}
      <label>${L("文字排版", "Text layout")}</label>${v2TypeSeg([["horizontal", L("横排", "Horizontal")], ["vertical", L("竖排", "Vertical")]], (v) => (state.writing || "horizontal") === v, "data-writing")}
      ${state.writing === "vertical" ? `<label>${L("文字方向", "Text direction")}</label>${v2TypeSeg([["ltr", L("从左往右", "Left to right")], ["rtl", L("从右往左", "Right to left")]], (v) => r.textDir === v, "data-rs-dir")}` : ""}
      <label>${L("页内插图", "Illustrations")}</label>${v2TypeSwitch(state.inlineImages !== false, "data-v2-img")}`;
  } else if (p === "aa") {
    body = `<label>${L("抗锯齿", "Anti-aliasing")}</label>${v2TypeSwitch(r.aa, "data-type-aa")}
      <label>${L("强度", "Strength")}</label>${v2TypeSeg([[0, L("弱", "Low")], [1, L("中", "Medium")], [2, L("强", "High")]], (v) => r.aaStrength === v, "data-rs-aastr")}`;
  } else if (p === "spacing") {
    body = `<label>${L("段距设置", "Paragraph gap")}</label>${v2TypeNum("paraGap", r.paraGap)}
      <label>${L("字间距", "Letter spacing")}</label>${v2TypeNum("letterGap", r.letterGap)}
      <label>${L("行距", "Line spacing")}</label>${v2TypeNum("lineGap", r.lineGap)}
      <label>${L("边距", "Margin")}</label><div class="v-slant-stack">${v2TypeSeg([["top", L("上", "Top")], ["bottom", L("下", "Bottom")], ["left", L("左", "Left")], ["right", L("右", "Right")]], (v) => r.marginSide === v, "data-rs-side")}${v2TypeNum("margin", r.margin[r.marginSide])}</div>
      <label>${L("首行缩进", "First-line indent")}</label>${v2TypeSeg([[0, L("无", "None")], [1, L("1字", "1 char")], [2, L("2字", "2 chars")], [3, L("3字", "3 chars")]], (v) => r.indent === v, "data-rs-indent")}`;
  } else if (p === "underline") {
    body = `<label>${L("下划线", "Underline")}</label>${v2TypeSeg([[0, L("无", "None")], [1, L("实线", "Solid")], [2, L("虚线", "Dashed")]], (v) => r.underline === v, "data-rs-underline")}
      <label>${L("上下位置", "Line position")}</label>${v2TypeNum("underlineOffset", r.underlineOffset)}`;
  } else if (p === "turn") {
    body = `<label>${L("翻页设置", "Page turn settings")}</label>${v2TypeSeg([["slide", L("直接刷新", "Direct refresh")], ["wipe", L("推白翻页", "Wipe")]], (v) => (state.turnStyle || "slide") === v, "data-turnstyle")}
      <label>${L("晃动翻页", "Shake to turn")}</label>${v2TypeSwitch(state.shakeTurn, "data-type-shake")}
      <label>${L("灵敏度", "Sensitivity")}</label>${v2TypeNum("shakeLevel", state.shakeLevel, "")}
      <label>${L("定时翻页", "Auto turn")}</label>${v2TypeSwitch(r.autoTurn, "data-type-auto")}
      <label>${L("间隔", "Interval")}</label>${v2TypeNum("autoTurnSec", r.autoTurnSec, "s")}`;
  } else if (p === "tap") {
    // 触摸分区：九格，点一格换动作（直角，同固件 book_tap_ui.cc）
    const acts = [L("上一页", "Previous"), L("菜单", "Menu"), L("下一页", "Next")];
    body = `<div class="v-type-tap">${[0, 1, 2].flatMap(() => acts).map((n) => `<button data-fake>${n}</button>`).join("")}</div>`;
  }
  return `<div class="v-type">${body}</div>`;
}
// 选择字体（固件 BuildSheetFonts）：直角方格，选中的填黑；底下一条字号
function v2SheetFonts() {
  const fonts = [["MiSans", "MiSans", "EF 40px"], ["Source Han", L("思源黑体", "Source Han"), "TTF"], ["Song", L("宋体", "Song"), "EF 37px"]];
  return `<div class="v-type"><div class="v-font-grid">${fonts.map(([id, n, meta]) => `<button data-font="${id}"${state.fontName === id ? ' class="on"' : ""}><b>${n}</b><span>${meta}</span></button>`).join("")}</div>
    <label>${L("字号", "Size")}</label><div class="v-type-row">${v2Slant([['data-size="-"', L("小一点", "Smaller")], ["data-size-now", `<b>${state.fontSize} px</b>`], ['data-size="+"', L("大一点", "Larger")]])}</div></div>`;
}
// 听书（固件 book_settings_sheet.cc BuildSheetAudiobook）：每一项都是斜切选择条，音色是一行带箭头
const V2_VOICES = ["度有为-磁性男声", "度小新-播音女声", "度小鹿-甜美女声", "度灵儿-清澈女声", "度小乔-活泼女声", "度晴岚-甜美女声"];
function v2SheetListen() {
  const speed = state.audiobookLevel ?? 5;
  const voice = state.audiobookVoice || V2_VOICES[0];
  const timer = state.audiobookTimer || 0;
  // 第四格：选了自定义时写时长（同固件 RefreshValetListen）
  const timers = [[0, L("关", "Off")], [30, L("30 分钟", "30 min")], [60, L("1 小时", "1 h")], ["custom", state.audiobookTimerCustom ? L(`${state.audiobookCustomMin || 45} 分钟 >`, `${state.audiobookCustomMin || 45} min >`) : L("自定义", "Custom")]];
  const ti = state.audiobookTimerCustom ? 3 : Math.max(0, timers.findIndex(([v]) => v === timer));
  return `<div class="v-type">
    <label>${L("听书", "Read aloud")}</label>${v2Slant([['data-ab-on="off"', L("关", "Off")], ['data-ab-on="on"', L("开", "On")]], state.audiobookOn ? 1 : 0)}
    <label>${L("语速", "Speed")}</label><div class="v-type-row">${v2Slant([['data-ab-level="-"', L("慢一点", "Slower")], ["data-ab-level-now", `<b>${speed}</b>`], ['data-ab-level="+"', L("快一点", "Faster")]])}</div>
    <label>${L("音色", "Voice")}</label><button class="v-pack" data-ab-voices><span>${esc(voice)}</span>${ic("go")}</button>
    <label>${L("定时停止", "Stop after")}</label>${v2Slant(timers.map(([v, n]) => [`data-ab-timer2="${v}"`, n]), ti)}
  </div>`;
}
function v2SheetVoices() {
  const cur = state.audiobookVoice || V2_VOICES[0];
  return V2_VOICES.map((v) => `<div class="v-tool-row v-voice${v === cur ? " on" : ""}"><button data-ab-pick="${esc(v)}"><b>${esc(v)}</b></button><button class="v-voice-try" data-ab-try="${esc(v)}">${L("试听", "Preview")}</button></div>`).join("")
    + `<p class="v-tool-empty">1 / 13</p>`;
}
function v2Sheet() {
  const id = state.sheetTab;
  const typePage = id === "type" && state.typePage ? V2_TYPE_PAGES.find(([p]) => p === state.typePage) : null;
  const titles = { home: L("这一页", "This page"), toc: L("目录", "Contents"), marks: L("书签", "Bookmarks"), type: typePage ? L(typePage[1], typePage[2]) : L("排版", "Type"), fonts: L("选择字体", "Choose font"), listen: L("听书", "Listen"), voices: `${L("选择音色", "Choose voice")}<small> ${L("共 77 种", "77 voices")}</small>` };
  const body = id === "toc" ? v2SheetToc() : id === "marks" ? v2SheetMarks() : id === "type" ? v2SheetType() : id === "fonts" ? v2SheetFonts() : id === "listen" ? v2SheetListen() : id === "voices" ? v2SheetVoices() : v2SheetHome();
  const backTo = id === "voices" ? "listen" : id === "fonts" ? "type" : "home";
  const back = id === "home" ? "" : typePage ? `<button data-type-page="" aria-label="${L("返回", "Back")}">${ic("back")}</button>` : `<button data-tool="${backTo}" aria-label="${L("返回", "Back")}">${ic("back")}</button>`;
  // 排版首页和触摸分区：页眉上有「恢复默认」
  const reset = id === "type" && (!state.typePage || state.typePage === "tap") ? `<button class="v-tool-reset" data-type-reset>${L("恢复默认", "Reset")}</button>` : "";
  return `<div class="v-tool">
    <div class="v-tool-head">${back}<b>${titles[id] || titles.home}</b>${reset}<button data-sheet-shade aria-label="${L("收起", "Close")}">${ic("x")}</button></div>
    <div class="v-tool-body">${body}</div></div>`;
}
function v2Reader() {
  const note = v2.notes[state.page];
  const marked = note && note.a.length > 0;
  const miss = missingGlyphs(state.page);
  const [hui, title] = v2Chapter();
  const pct = Math.round(((state.page + 1) / pages.length) * 100);
  const sheet = state.sheet ? v2Sheet() : "";
  const split = state.footerLayout === "split";
  const custom = state.footerLayout === "custom" ? readerFooter() : null;
  const bodyStyle = state.textAlign === "left" ? ' style="text-align:left"' : "";
  return `<div class="read v-read${WALLS.some((w) => w[1] === "reading") ? " has-bg" : ""}">
    ${custom ? custom.head : `<div class="read-head"><span class="v-chap"><b>${hui}</b><em>${split ? `${pct}% · ${state.page + 1}/${pages.length}` : title}</em></span>${marked ? `<button class="v-mark" data-ask>${L("注", "Note")}</button>` : ""}</div>`}
    <div class="read-body"${bodyStyle}>${v2ReadBody()}</div>
    ${custom ? custom.foot : `<div class="read-foot"><span>${split ? title : "10:48"}</span><b>${split ? "10:48" : state.page + 1}</b>${miss ? `<button class="v-miss" data-fontfix>${L(`缺 ${miss} 字`, `${miss} missing`)}</button>` : `<span>${split ? `${state.page + 1}/${pages.length}` : `${pct}%`}</span>`}</div>`}
    ${state.sheet ? `<div class="v-shade" data-sheet-shade></div>` : ""}${sheet}${state.float ? v2Float() : ""}${v2.sel && !v2.drag ? v2SelPop() : ""}</div>`;
}

// ── 设置：按「我想做什么」分六项，每项直接写着现在的值。不滚动。
// 设置里的切换：斜切框，只填黑选中的那格（选东西的地方不黑白相间）。
// perRow：一行放不下时分几排，排与排之间不留缝、每隔一排斜线反过来。
function v2Seg(items, current, attr, perRow = 0) {
  const idx = items.findIndex(([id]) => String(id) === String(current));
  const cell = ([id, name]) => [`${attr}="${id}"`, name];
  if (!perRow || perRow >= items.length) return v2Slant(items.map(cell), idx);
  const rows = [];
  for (let i = 0; i < items.length; i += perRow) rows.push(items.slice(i, i + perRow));
  return `<div class="v-slant-stack">${rows.map((row, r) => v2SlantSplit(row.map(cell), idx >= r * perRow && idx < (r + 1) * perRow ? idx - r * perRow : -1, r % 2 === 1)).join("")}</div>`;
}
function v2Fld(label, body, note = "") {
  return `<div class="v-fld"><label>${label}</label>${body}${note ? `<p>${note}</p>` : ""}</div>`;
}
function v2Level(icon, label, value, key) {
  // 前光关着时记住的亮度不算数：格子全空、写「关」，和下拉栏一致
  const off = key === "bright" && (state.light === "off" || value === 0);
  const n = off ? 0 : Math.round(value / 10);
  const blocks = Array.from({ length: 10 }, (_, i) => `<button data-level="${key}:${i + 1}" class="${i < n ? "on" : ""}" aria-label="${label} ${(i + 1) * 10}"></button>`).join("");
  return `<div class="v-level">${ic(icon)}<span>${label}</span><div class="v-blocks">${blocks}</div><b>${off ? L("关", "Off") : value}</b></div>`;
}
function v2Row(id, icon, name, value) {
  return `<button class="v-row" data-setting="${id}">${icon ? ic(icon) : ""}<span><b>${name}</b><em>${value}</em></span>${ic("go", "chev")}</button>`;
}
const LIGHT = { cool: ["冷光", "Cool"], warm: ["暖光", "Warm"], both: ["冷暖光", "Mixed"], off: ["关", "Off"] };
const REFRESH = { clear: ["清晰", "Clear"], balanced: ["均衡", "Balanced"], fast: ["快速", "Fast"] };
const BT = { 1: ["本机喇叭", "Speaker"], 2: ["蓝牙耳机", "Headset"], 3: ["当蓝牙音箱", "As speaker"], 5: ["键盘与语音", "Keys & voice"] };
function pickL(pair) {
  return L(pair[0], pair[1]);
}
function v2SettingsHome() {
  const rows = [
    ["talk", "wave", L("助手", "Assistant"), v2Who()],
    ["net", "net", L("网络", "Network"), (state.linkMode === "auto" ? L("自动 · ", "Auto · ") : "") + (state.link === "4G" ? `4G · ${state.sim === "int" ? L("内置卡", "built-in SIM") : L("外置卡", "external SIM")}` : "Wi-Fi · Metalio-Home")],
    ["screen", "sun", L("显示", "Display"), `${pickL(LIGHT[state.light])} · ${pickL(REFRESH[state.refresh])}${L("刷新", "")}`],
    ["read", "book", L("阅读与字库", "Reading & fonts"), `${state.fontName} ${state.fontSize} · ${L("扩展字库", "extended fonts ")}${state.fontpack ? L("已装", "on") : L("未装", "missing")}`],
    ["sound", "speaker", L("声音与蓝牙", "Sound & Bluetooth"), `${pickL(BT[state.btMode])} · ${state.tts ? L("回答出声", "spoken replies") : L("回答只看字", "text only")}`],
    ["device", "device", L("设备", "Device"), `${L("电量", "Battery")} ${state.battery}% · ${prototypeVersionLabel()}`],
  ];
  return `<section class="v-quick">${v2Level("sun", L("前光", "Light"), state.brightness, "bright")}${v2Level("speaker", L("音量", "Volume"), state.volume, "vol")}</section>
    <nav class="v-rows fill">${rows.map((r) => v2Row(...r)).join("")}</nav>`;
}
const assistantTalks = {};
// 当前助理会什么。提问、阅读上下文都有；通话要看它那边配没配实时语音。
function assistantCaps() {
  const current = state.assistants.find((item) => item.id === state.activeAssistant);
  return { ask: true, live: true, ctx: true, ...(current?.caps || {}) };
}
function removeAssistant(id) {
  state.assistants = state.assistants.filter((item) => item.id !== id);
  delete assistantTalks[id];
  if (state.activeAssistant === id) {
    if (state.assistants.length) useAssistant(state.assistants[0].id);
    else { stopSession(); state.activeAssistant = null; state.paired = false; state.pair = ""; v2.solo = blankTalk(); v2.notes = {}; }
  }
  state.assistantDetail = null;
  state.assistantUnpair = false;
}
function useAssistant(id) {
  const assistant = state.assistants.find((item) => item.id === id);
  if (!assistant) return;
  if (state.activeAssistant !== id) {
    stopSession();
    assistantTalks[state.activeAssistant] = { solo: v2.solo, notes: v2.notes };
    const saved = assistantTalks[id] || { solo: blankTalk(), notes: {} };
    v2.solo = saved.solo;
    v2.notes = saved.notes;
    state.q = "";
    state.a = [];
    state.answered = false;
    state.answerPage = 0;
  }
  state.activeAssistant = id;
  state.gatewayKind = assistant.backend;
  state.gateway = assistant.url;
  state.pair = assistant.code;
  state.paired = true;
  state.pairStatus = "";
}

function assistantConnection() {
  const detail = state.assistants.find((item) => item.id === state.assistantDetail);
  if (detail) {
    if (state.assistantUnpair) return `<div class="v-pairing"><h2>${L("移除助理？", "Remove assistant?")}</h2><p class="v-tip">${esc(detail.name)} · ${esc(detail.backend)}</p><p class="v-tip">${L("只删这台设备上存的连接。", "Only the copy on this device is removed.")}</p><button class="v-line" data-remove-assistant="${esc(detail.id)}">${L("确认移除", "Remove")}</button><button class="v-line" data-assistant-action="cancel-remove">${L("取消", "Cancel")}</button></div>`;
    return `<div class="v-pairing"><button class="v-line" data-assistant-action="list">${L("返回助理列表", "Back to assistants")}</button><h2>${esc(detail.name)}</h2><p class="v-tip">${esc(detail.backend)} · ${detail.id === state.activeAssistant ? L("当前使用", "In use") : L("已保存", "Saved")}</p><p class="v-tip">${detail.backend === "Muse" ? L("能提问，带上正在读的页（不支持通话）。", "Ask and share the page you read (no Call).") : detail.caps?.live === false ? L("能提问；通话还没配好。", "Ask works; calls are not set up yet.") : L("能提问、通话，带上正在读的页。", "Ask, call, and share the page you read.")}</p><code class="v-assistant-url">${esc(detail.url)}</code>${detail.id === state.activeAssistant ? `<button class="v-line" data-pair-check>${L("检查连接（模拟）", "Check connection (demo)")}</button><p class="v-tip">${esc(state.pairStatus)}</p>` : `<button class="v-solid" data-use-assistant="${esc(detail.id)}">${L("使用这个助理", "Use this assistant")}</button>`}${detail.backend === "Muse" ? `<button class="v-line" data-assistant-action="muse-pair">${L("蓝牙配对 / 重新配对", "Bluetooth pairing")}</button>` : ""}<button class="v-line" data-assistant-action="rename">${L("改名", "Rename")}</button><button class="v-line" data-assistant-action="confirm-unpair">${L("移除此助理", "Remove assistant")}</button></div>`;
  }
  if (state.assistantUnpair) return `<div class="v-setup"><h2>${L("解除配对？", "Unpair assistant?")}</h2><p>${L("此设备将不再连接当前助理，书籍和阅读进度会保留。", "Disconnect this device. Books and reading progress are kept.")}</p><button class="v-line" data-assistant-action="unpair">${L("解除配对", "Unpair")}</button><button class="v-line" data-assistant-action="cancel">${L("取消", "Cancel")}</button></div>`;
  if (state.assistantSetup) return assistantSetupScreen();
  const isOfficial = state.provider !== "agent";
  const official = officialProvider();
  const officialCard = `<section class="v-assistant-item is-row ${isOfficial ? "selected" : ""}">
    <div class="v-assistant-top"><b>${PROVIDERS[official]}</b><div class="v-assistant-ops">${isOfficial ? v2Slant([["data-noop", `${ic("check")}${L("在用", "On")}`]], 0) : v2Slant([[`data-use-assistant="__official__"`, L("使用", "Use")]])}</div></div>
    <span class="v-assistant-sub">${L("官方订阅 · 仅提问", "Official · Ask only")}</span>
  </section>`;
  if (!state.assistants.length) {
    return `<div class="v-pairing"><div class="v-setup"><h2>${L("添加自建助理", "Add custom assistant")}</h2><p>${L("还没有自建助理。扫码添加 OpenClaw / Hermes，或通过蓝牙配对添加 Muse。", "No custom assistant yet. Scan to add OpenClaw / Hermes, or pair Muse via Bluetooth.")}</p><button class="v-solid" data-assistant-action="start">＋ ${L("扫码添加 OpenClaw / Hermes", "Scan to add OpenClaw / Hermes")}</button><button class="v-line" data-assistant-action="muse-add">${L("通过 Muse 蓝牙配对添加", "Pair Muse via Bluetooth")}</button></div><div class="v-assistant-heading"><h2>${L("可用助理", "Assistants")} · 1</h2></div>${officialCard}</div>`;
  }
  return `<div class="v-pairing"><div class="v-assistant-heading"><h2>${L("我的助理", "My assistants")} · ${1 + state.assistants.length}</h2><button class="v-line" data-assistant-action="start">＋ ${L("添加", "Add")}</button></div>${officialCard}${state.assistants.map((item) => {
    const active = !isOfficial && item.id === state.activeAssistant;
    const cap = item.backend === "Muse" ? L("仅提问", "Ask") : item.caps?.live === false ? L("通话未配置", "No call") : L("提问 · 通话", "Ask · Call");
    return `<section class="v-assistant-item is-row ${active ? "selected" : ""}">
      <div class="v-assistant-top"><b>${esc(item.name)}</b><div class="v-assistant-ops">${active ? v2Slant([["data-noop", `${ic("check")}${L("在用", "On")}`], [`data-detail-assistant="${esc(item.id)}"`, L("配置", "Cfg")]], 0) : v2Slant([[`data-use-assistant="${esc(item.id)}"`, L("使用", "Use")], [`data-detail-assistant="${esc(item.id)}"`, L("配置", "Cfg")]])}</div></div>
      <span class="v-assistant-sub">${esc(item.backend)} · ${cap}</span>
    </section>`;
  }).join("")}</div>`;
}

// 设备上的「添加助理」。配置页在手机或电脑上做事，设备屏幕只显示地址、三步进度和结果。
function assistantSetupScreen() {
  const phase = state.setupPhase;
  const network = state.link === "wifi" || (state.localServiceMode === "ap" && state.localService);
  if (!network) return `<div class="v-setup"><h2>${L("先连接同一个网络", "Join the same network")}</h2><p>${L("手机或电脑与设备连接同一个 Wi-Fi，再打开配置页。4G 没有局域网地址。", "Put your phone or computer and this device on the same Wi-Fi, then open the setup page. Cellular has no local address.")}</p><button class="v-solid" data-go="wifi">${L("连接 Wi-Fi", "Connect Wi-Fi")}</button><button class="v-line" data-assistant-action="hotspot">${L("改用临时热点", "Use temporary hotspot")}</button><button class="v-line" data-assistant-action="cancel">${L("取消", "Cancel")}</button></div>`;
  if (phase === "done" && state.setupResult) {
    const r = state.setupResult;
    const row = (ok, name, notSet = false) => `<li class="is-${ok ? "done" : notSet ? "warn" : "bad"}"><i>${ok ? ic("check") : notSet ? "!" : ic("x")}</i><b>${name}</b></li>`;
    return `<div class="v-pairing"><h2>${L("连接好了", "Connected")}</h2><div class="v-card">${ic("check")}<span><b>${esc(r.name)}</b><em>${esc(r.backend)} · ${L("正在使用", "in use")}</em></span></div>
      <ol class="v-flow">${row(true, L("提问", "Ask"))}${row(r.caps.live, r.caps.live ? L("通话", "Call") : L("通话 · 未配置", "Call · not set up"), true)}${row(true, L("阅读上下文", "Reading context"))}</ol>
      <p class="v-tip">${r.caps.live ? L("提问和通话都走这个助理。", "Ask and Call both go to this assistant.") : L("通话要助理那边先配好实时语音，在配置页里重新测试。", "Call needs a realtime voice service on the assistant. Test again from the setup page.")}</p>
      <button class="v-solid" data-assistant-action="finish">${L("完成", "Done")}</button></div>`;
  }
  const hotspot = state.localServiceMode === "ap";
  const at = phase === "waiting" ? 0 : phase === "opened" ? 1 : 2;
  const mark = (i) => (phase === "done" ? "done" : phase === "failed" && i === 2 ? "bad" : i < at ? "done" : i === at ? "cur" : "todo");
  const steps = [L("打开配置页", "Open the page"), L("发给助理，粘贴回复", "Send to assistant, paste reply"), L("保存并连接测试", "Save, connect, test")];
  const flow = steps.map((name, i) => { const m = mark(i); return `<li class="is-${m}"><i>${m === "done" ? ic("check") : m === "bad" ? ic("x") : i + 1}</i><b>${name}</b></li>`; }).join("");
  const tip = phase === "failed" ? `${L("没连上：", "Could not connect: ")}${esc(state.setupNote)}`
    : phase === "connecting" ? `${L("设备正在测试：", "Testing now: ")}${esc(state.setupNote)}`
      : phase === "opened" ? L("配置页已打开。在页面里粘贴助理的回复。", "The page is open. Paste the assistant's reply there.")
        : L("还没人打开配置页。这个界面开着时，配置页才可用。", "Nobody has opened the page yet. It only works while this screen is open.");
  const access = hotspot ? L(`先连热点 ${state.localServiceSsid}`, `Join hotspot ${state.localServiceSsid}`) : L("手机或电脑连同一个 Wi-Fi", "Phone or computer on the same Wi-Fi");
  // 改名：设备键盘打不了中文，名字在手机或电脑的配置页里改
  if (state.assistantRename) return `<div class="v-pairing"><h2>${L("在手机或电脑上改名", "Rename on a phone or computer")}</h2>
    <div class="v-pair-top">${SetupPage.qr(SetupPage.deviceUrl(), 76)}<div class="v-pair-address"><small>${L("手机扫码，或在浏览器打开", "Scan, or open in a browser")}</small><code>${esc(SetupPage.deviceUrl())}</code></div></div>
    <p class="v-tip">${L("手机或电脑连同一个 Wi-Fi，打开后在「我的助理」里点「改名」。二维码十分钟有效。", "On the same Wi-Fi, open it and choose Rename under My assistants. The QR code works for ten minutes.")}</p>
    <button class="v-line" data-assistant-action="preview">${SetupPage.isOpen() ? L("配置页已打开（模拟）", "Page is open (simulated)") : L("在电脑上打开配置页（模拟）", "Open the page on a computer (simulated)")}</button>
    <button class="v-line" data-assistant-action="cancel">${L("返回", "Back")}</button></div>`;
  return `<div class="v-pairing"><h2>${L("在手机或电脑上连接", "Connect on a phone or computer")}</h2>
    <div class="v-pair-top">${SetupPage.qr(SetupPage.deviceUrl(), 76)}<div class="v-pair-address"><small>${L("手机扫码，或在浏览器打开", "Scan, or open in a browser")}</small><code>${esc(SetupPage.deviceUrl())}</code></div></div>
    <ol class="v-flow">${flow}</ol><p class="v-tip">${access}。${tip}</p>
    ${phase === "failed" ? `<button class="v-solid" data-assistant-action="retry">${L("重试", "Try again")}</button>` : `<button class="v-line" data-assistant-action="preview">${SetupPage.isOpen() ? L("配置页已打开（模拟）", "Page is open (simulated)") : L("在电脑上打开配置页（模拟）", "Open the page on a computer (simulated)")}</button>`}
    <button class="v-line" data-assistant-action="cancel">${L("取消", "Cancel")}</button></div>`;
}

// 阅读与字库 → 书里提问：跟「谁来回答」走，或者单独选官方云 / 自己的助理
function v2BookAskField() {
  const official = officialProvider(), now = bookProvider();
  const note = state.bookAsk === "follow"
    ? L(`现在和「谁来回答」一样，用${PROVIDERS[state.provider]}。`, `Same as Who answers: ${PROVIDERS[state.provider]}.`)
    : now === "agent"
      ? (agentReady() ? L("用你自己的助理：能在书页下方通话，回答慢一些。", "Your own assistant: calls work, answers are slower.")
        : L("还没连上自己的助理。书里提问时会先让你去连接。", "No assistant connected yet."))
      : L(`用${PROVIDERS[official]}：开口快，没有通话。正在读的这一页照样带上。`, `${PROVIDERS[official]}: quick, no calls. The page is still attached.`);
  return v2Fld(L("书里提问", "Asking in books"),
    v2Seg([["follow", L("跟系统一样", "Same as system")], ["official", PROVIDERS[official]], ["agent", L("自建", "Custom")]], state.bookAsk, "data-bookask"),
    L("选字查词、问这一页找谁。", "Who answers selection and page questions. ") + note);
}

function v2SettingsPane(id) {
  if (id === "talk") {
    const agent = state.provider === "agent";
    const ok = agentReady();
    const mine = assistantConnection();
    // 添加助理或查看单个助理配置时，整屏专注做这一件事。
    if (state.assistantSetup || state.assistantDetail) return mine;
    const official = officialProvider();
    // 一个自建助理都没有时：配置优先，把「可用助理（百问）」放在下方。
    if (!state.assistants.length) {
      return mine;
    }
    const bookSwitch = v2Fld(L("书里提问（选字 / 问这一页）", "In books"),
      v2Seg([["follow", L("跟上面一样", "Follow")], ["official", PROVIDERS[official]], ["agent", L("自建", "Custom")]], state.bookAsk, "data-bookask"));
    return `${mine}${bookSwitch}`;
  }
  if (id === "net") {
    const cell = state.link === "4G";
    const auto = state.linkMode === "auto";
    // 选了「自动」或「4G」都可能用到卡，所以两种都给选卡；只用 Wi-Fi 时不给。
    const sim = state.linkMode !== "wifi" ? v2Fld(L("用哪张卡", "SIM"), v2Seg([["int", L("内置卡", "Built-in")], ["ext", L("外置卡", "External")]], state.sim, "data-sim"), L("卡号（ICCID）", "Card number (ICCID)") + " 89860000000000000000") : "";
    // 最上面先说现在连得怎么样：进这一页多半就是来看这个的。强度用话说，数字放后面。
    // 自动时卡片上说明为什么用的是它；挂断后要换的也写在这里。
    const why = state.linkPending ? L(` · 挂断后换到 ${state.linkPending === "4G" ? "4G" : "Wi-Fi"}`, ` · switches to ${state.linkPending === "4G" ? "4G" : "Wi-Fi"} after the call`)
      : !auto ? "" : cell ? L(" · 附近没有存过的 Wi-Fi", " · no saved Wi-Fi nearby") : L(" · 自动选的", " · picked automatically");
    const lost = !cell && !state.wifiNearby;   // 只用 Wi-Fi，又不在它附近
    // 换卡时（固件 settings_network_signal.cc kSwitchingSim）：黑格马上过去，卡片说正在切，大约半分钟后连上
    const simName = state.sim === "ext" ? L("外置卡", "external SIM") : L("内置卡", "built-in SIM");
    const status = cell && state.simSwitching
      ? `<div class="v-card">${ic("check")}<span><b>4G · ${L("正在切到", "switching to ")}${simName}</b><em>${L("先关射频、换卡槽，再重新注册，大约半分钟", "Radio off, change slot, register again: about half a minute")}</em></span></div>`
      : lost
      ? `<div class="v-card bad">${ic("x")}<span><b>Wi-Fi · ${L("没连上", "not connected")}</b><em>${L("附近没有存过的网络。出门也要用网就选「自动」", "No saved network nearby. Choose Auto to use 4G away from it")}</em></span></div>`
      : `<div class="v-card">${ic("check")}<span><b>${cell ? "4G" : "Wi-Fi"} · ${L("信号好", "good signal")}</b><em>${cell ? L("已连上 · 强度 24 / 31", "Connected · strength 24 / 31") : "Metalio-Home · -42 dBm"}${why}</em></span></div>`;
    const modeNote = auto ? L("有存过的 Wi-Fi 就用 Wi-Fi，没有就用 4G。通话中不换。", "Saved Wi-Fi when there is one, otherwise 4G. Not during a call.")
      : state.linkMode === "4G" ? L("一直用 4G。", "Always 4G.")
      : L("只用 Wi-Fi，离开存过的网络就上不了网。", "Wi-Fi only: no connection away from saved networks.");
    const asleep = state.link === "wifi" && state.wifiNearby ? `<button class="v-line dashed is-full" data-wifi-asleep>${state.wifiAsleep ? L("假的：用一下网（叫醒 Wi-Fi）", "Fake: use the network") : L("假的：30 秒没用网，省电睡下", "Fake: idle, Wi-Fi sleeps")}</button>` : "";
    const near = `<button class="v-line dashed is-full" data-wifi-near>${state.wifiNearby ? L("假的：当作出门了（附近没有存过的 Wi-Fi）", "Fake: leave home") : L("假的：当作回到家（附近有存过的 Wi-Fi）", "Fake: come home")}</button>`;
    return `${status}${v2Fld(L("怎么上网", "Connection"), v2Seg([["auto", L("自动", "Auto")], ["4G", "4G"], ["wifi", "Wi-Fi"]], state.linkMode, "data-link"), modeNote)}${sim}
      <nav class="v-rows">${`<button class="v-row" data-go="wifi"><span><b>Wi-Fi</b><em>${state.link === "wifi" ? L("点这里选网络、换网络", "Tap to choose or change the network") : L("没在用。点这里选网络", "Not in use. Tap to choose")}</em></span>${ic("go", "chev")}</button>`}
        <button class="v-row" data-setting="proxy"><span><b>${L("代理", "Proxy")}</b><em>${proxySummary()}</em></span>${ic("go", "chev")}</button></nav>
      ${v2Fld(L("不用网时，多久断开", "Disconnect when idle after"), v2Seg([["30", L("30 秒", "30 s")], ["60", L("1 分钟", "1 min")], ["120", L("2 分钟", "2 min")], ["0", L("不断", "Never")]], state.netGrace, "data-grace"), L("断得快更省电，下一次提问要多等一两秒连网。", "Sooner saves battery; the next question waits to reconnect."))}
      <div class="v-fld">${near}${asleep}</div>`;
  }
  if (id === "proxy") {
    const onoff = [["off", L("直连", "Direct")], ["on", L("走代理", "Use proxy")]];
    return `${v2Fld(L("连 Wi-Fi 时", "On Wi-Fi"), v2Seg(onoff, state.proxyWifi ? "on" : "off", "data-proxy-wifi"))}
      ${v2Fld(L("用 4G 时", "On 4G"), v2Seg(onoff, state.proxyCell ? "on" : "off", "data-proxy-cell"), L("4G 下连不到家里局域网里的代理。", "On 4G a proxy on the home network cannot be reached."))}
      ${v2Fld(L("代理类型", "Proxy type"), v2Seg([["http", "HTTP"], ["socks5", "SOCKS5"], ["more", L("更多协议", "More")]], proxyPasswordOnly() ? "more" : state.proxyKind, "data-proxy-kind"))}
      <nav class="v-rows">${proxyPasswordOnly() ? `<button class="v-row" data-proxy-pick="proto"><span><b>${L("协议", "Protocol")}</b><em>${PROXY_PROTOCOLS[state.proxyKind]}</em></span>${ic("go", "chev")}</button>` : ""}<button class="v-row" data-proxy-addr><span><b>${L("地址", "Address")}</b><em>${state.proxyAddr || L("还没填。点这里输入", "Not set. Tap to enter")}</em></span>${ic("go", "chev")}</button>
        ${proxyPasswordOnly()
          ? `<button class="v-row" data-proxy-user><span><b>${L("密码", "Password")}</b><em>${state.proxySsPass ? L("已填", "Set") : state.proxyKind === "ss" ? L("还没填。SS 必须有密码", "Not set. SS needs one") : L("还没填。Trojan 必须有密码", "Not set. Trojan needs one")}</em></span>${ic("go", "chev")}</button>
            ${state.proxyKind === "ss"
              ? `<button class="v-row" data-proxy-pick="cipher"><span><b>${L("加密方式", "Cipher")}</b><em>${state.proxyMethod}</em></span>${ic("go", "chev")}</button>`
              : `<button class="v-row" data-proxy-sni><span><b>${L("服务器名（SNI）", "Server name (SNI)")}</b><em>${state.proxySni || L("和地址一样", "Same as the address")}</em></span>${ic("go", "chev")}</button>`}</nav>
            ${state.proxyKind === "trojan" ? v2Fld(L("检查证书", "Check the certificate"), v2Seg([["check", L("检查", "Check")], ["skip", L("不检查", "Skip")]], state.proxyInsecure ? "skip" : "check", "data-proxy-cert"),
              L("要和节点的设置一样：Surge 里写着 skip-cert-verify=true 的选「不检查」。", "Match the node: choose Skip where Surge says skip-cert-verify=true.")) : ""}`
          : `<button class="v-row" data-proxy-user><span><b>${L("账号和密码", "Login")}</b><em>${state.proxyUser ? state.proxyUser + L("，密码已填", ", password set") : L("不用。代理要账号时点这里填", "None. Tap if the proxy asks for one")}</em></span>${ic("go", "chev")}</button></nav>`}
      <div class="v-fld"><button class="v-line is-full" data-proxy-test>${L("测试这个代理", "Test this proxy")}</button>${state.proxyTest ? `<p>${state.proxyTest}</p>` : ""}
        <p>${L("不走代理的：对时、局域网里的地址、上传日志。", "Not proxied: time sync, local addresses, log upload.")}</p></div>`;
  }
  if (id === "screen") {
    const hint = { clear: L("细节最清楚，残影最少，翻页慢一点。", "Sharpest, slowest."), balanced: L("画质和速度各让一步。", "A balance of both."), fast: L("翻页最快，残影会多一些。", "Fastest, more ghosting.") }[state.refresh];
    const themes = [["slash", L("斜切", "Slash")], ["white", L("白底", "White")], ["gray", L("网点", "Dots")], ["border", L("描边", "Outline")]];
    return `${v2Fld(L("前光", "Front light"), v2Seg(Object.entries(LIGHT).map(([k, v]) => [k, pickL(v)]), state.light, "data-light") + v2Level("sun", L("亮度", "Level"), state.brightness, "bright"))}
      ${calibrationControls()}
      ${v2Fld(L("刷新", "Refresh"), v2Seg(Object.entries(REFRESH).map(([k, v]) => [k, pickL(v)]), state.refresh, "data-refresh"), hint)}
      ${v2Fld(L("全刷间隔", "Full refresh interval"), v2Seg([10, 15, 20].map(n => [n, String(n)]), state.refreshCount, "data-refresh-count"))}
      ${v2Fld(L("显示模式", "Display mode"), v2Seg([["day", L("白天", "Day")], ["night", L("黑夜", "Night")]], state.night, "data-night"), L("黑夜：黑底白字。建议配合「清晰」刷新，残影会多一些。", "Night: white on black. Best with Clear refresh; more ghosting."))}
      ${v2Fld(L("切换界面", "Screen transition"), v2Seg([["direct", L("直接刷新", "Direct refresh")], ["wipe", L("推白翻页", "White wipe")]], state.screenEffect, "data-screen-effect"))}
      ${v2Fld(L("待机时屏上放什么", "Standby shows"), v2Seg([["classic", L("时钟和待办", "Clock & to-dos")], ["wallpaper", L("壁纸", "Wallpaper")]], state.standbyStyle, "data-standby"), state.standbyStyle === "wallpaper" ? L("放「壁纸」里选的待机壁纸。", "Shows the standby wallpaper chosen in Wallpaper.") : L("时间、日期、天气和今天的待办。", "Time, date, weather and today's to-dos."))}
      ${v2Fld(L("应用页样式", "App grid style"), v2Seg(themes, state.theme === "pixel" ? "slash" : state.theme, "data-theme"))}`;
  }
  if (id === "library") return libSettingsPane();
  if (id === "read") {
    const shakeOptions = shakeSettings(v2Seg, v2Fld);
    const viewLabel = state.shelfView === "list" ? L("列表视图", "List") : L("封面视图", "Covers");
    const srcNames = state.libs.map((k) => LIB_SOURCES[k]?.short).filter(Boolean).join("、") || L("微信读书", "WeRead");
    return `<div class="v-card${state.fontpack ? "" : " bad"}">${ic(state.fontpack ? "check" : "x")}<span><b>${L("扩展字库", "Extended fonts")} · ${state.fontpack ? L("已安装", "installed") : L("未安装", "not installed")}</b>
        <em>${state.fontpack ? L("十万多个汉字，生僻字能显示", "100k+ characters available") : L("机内字库没有的字会画成方框", "Missing characters show as boxes")}</em></span></div>
      <p class="v-tip">${L("这不是屏的限制，是缺字形。连 Wi-Fi 直接下载扩展字库（约 255 MB）到 SD 卡，或通过传输页手动上传。", "Not a screen limit. Download extended-fonts.fontpack (about 255 MB) over Wi-Fi, or upload via Transfer.")}</p>
      ${state.fontpackBusy
        ? `<div class="v-card">${ic("refresh")}<span><b>${L(`正在下载扩展字库… ${state.fontpackPct}%`, `Downloading… ${state.fontpackPct}%`)}</b><em>${L("请保持 Wi-Fi 连接", "Keep Wi-Fi connected")}</em></span></div>`
        : state.fontpack
          ? ""
          : v2Slant([['data-fontpack-dl', L("直接下载（Wi-Fi）", "Download (Wi-Fi)")], ['data-go="transfer"', L("去传输页上传", "Open Transfer")]], 0)}<div class="v-two"><button class="v-line dashed" data-fontpack>${state.fontpack ? L("假的：当作没装", "Fake: remove") : L("假的：当作已装好", "Fake: installed")}</button></div>
      ${v2Fld(L("正文字号", "Text size"), `<div class="v-type-row">${v2Slant([['data-size="-"', "A−"], ["data-size-now", `<b>${state.fontSize}</b>`], ['data-size="+"', "A+"]])}</div>`, L("字体、边距、行距在正文里点屏幕中间，选「排版」。", "Font, margins and spacing: tap the middle of the page, then Type."))}
      ${v2BookAskField()}
      ${shakeOptions}
      <nav class="v-rows">${v2Row("sysfont", "", L("系统字体", "System font"), systemFontName(state.systemFont))}${v2Row("library", "", L("书架设定", "Shelf & sources"), `${viewLabel} · ${L("来源", "Sources")}：${srcNames}`)}${v2Row("pager", "", L("翻页器", "Page turner"), state.pagerOn ? "PageTurner-A · " + L("已连接", "connected") : L("正文里加 / 减音量键也能翻页", "Volume keys also turn pages"))}</nav>`;
  }
  if (id === "sysfont") {
    return `${v2Fld(L("系统字体", "System font"), v2Seg(SYSTEM_FONTS.map(([file]) => [file || "__default__", systemFontName(file)]), state.systemFont || "__default__", "data-v2-sysfont", 2), L("切换后整机界面即时换字体。", "Applies across the whole UI immediately."))}
      <nav class="v-rows"><button class="v-row" data-u-fontguide><span><b>${L("补全官方字体说明", "Official font guide")}</b><em>${L("缺字时怎么把字库放进设备", "How to add fonts when characters are missing")}</em></span>${ic("go", "chev")}</button></nav>`;
  }
  if (id === "sound") {
    const hapt = state.haptic === "off" ? "off" : state.hapticLevel;
    return `${v2Fld(L("音量", "Volume"), v2Level("speaker", "", state.volume, "vol"))}
      ${v2Fld(L("震动反馈", "Haptic feedback"), v2Seg([["off", L("关", "Off")], ["low", L("弱", "Low")], ["mid", L("中", "Mid")], ["high", L("强", "High")]], hapt, "data-hapt"))}
      <nav class="v-rows">${v2Row("bt", "", L("蓝牙", "Bluetooth"), L(`声音现在从${pickL(BT[state.btMode])}出 · 点这里换`, `Now: ${pickL(BT[state.btMode])} · tap to change`))}
        ${v2HasPhone() ? v2Row("incoming", "", L("来电", "Incoming call"), L(`来电铃声：${esc(ringName(state.ringtone))}${state.ringVibe ? " · 振动" : ""}`, `Ringtone: ${esc(ringName(state.ringtone))}${state.ringVibe ? " · vibrate" : ""}`)) : ""}</nav>`;
  }
  // 2.0.90 来电、日期与时间：固件里这两页直接用官方那份代码画（圆角分组 + 开关），外壳和返回是 Valet 的。
  if (id === "incoming" || id === "datetime") {
    return `<div class="u-embed">${id === "incoming" ? incomingPane() : dateTimePane()}</div>`;
  }
  if (id === "bt") {
    // 声音从哪里出放在最前面（这一页就是为它来的），然后是这个方式下要做的事，再是模块的名字和固件，复位放最后。
    const desc = { 1: L("使用本机麦克风和扬声器", "Built-in mic and speaker"), 2: L("连接蓝牙音箱或耳机播放声音", "Play through a Bluetooth speaker or headset"),
      3: L("接收手机等设备播放的声音", "Play audio from a phone here"), 5: L("向连接设备发送按键和语音", "Send keys and voice to a paired device") }[state.btMode];
    const next = { 2: L("点下面的按钮找耳机或音箱。", "Use the button below to find a headset or speaker."), 5: L("在电脑或手机的蓝牙里配对这台设备。", "Pair this device from the computer or phone.") }[state.btMode] || "";
    const action = { 2: L("找耳机或音箱", "Find a headset or speaker"), 5: L("试一下快捷键", "Try the shortcut keys") }[state.btMode];
    return `${v2Fld(L("声音从哪里出", "Audio route"), v2Seg(Object.entries(BT).map(([k, v]) => [k, pickL(v)]), state.btMode, "data-btmode", 2), desc + (next ? "<br>" + next : ""))}
      ${action ? `<button class="v-line is-full" data-fake>${action}</button>` : ""}
      <div class="v-rows">
        <div class="v-row"><span><b>${L("蓝牙名称", "Bluetooth name")}</b><em>${esc(state.btName)}</em></span></div>
        <div class="v-row"><span><b>${L("蓝牙模块固件", "Bluetooth module firmware")}</b><em>V1.03</em></span></div>
      </div>
      <div class="v-fld"><button class="v-line is-full" data-btreset>${L("复位蓝牙模块", "Reset the Bluetooth module")}</button>
        <p>${L("连不上、没声音时试一下，几秒后自动恢复。", "Try this when nothing connects or there is no sound.")}</p></div>`;
  }
  if (id === "pager") {
    // 现在连着什么放在最上面；自动连接是一个开关；找设备、改按键在设备管理里。
    const card = state.pagerOn
      ? `<div class="v-card">${ic("check")}<span><b>PageTurner-A · ${L("已连接", "connected")}</b><em>AA:BB:CC:00:00:01</em></span></div>`
      : `<div class="v-card bad">${ic("x")}<span><b>${L("没连翻页器", "No page turner connected")}</b><em>${L("正文里加 / 减音量键也能翻页", "The volume keys also turn pages while reading")}</em></span></div>`;
    return `${card}
      ${v2Fld(L("自动连接", "Auto-connect"), v2Seg([["off", L("关", "Off")], ["on", L("开", "On")]], state.pagerAuto ? "on" : "off", "data-pager-auto"),
        L("开机及退出待机后自动寻找附近翻页器；无可用连接将自动关闭。", "Looks for page turners at start-up and after standby; turns itself off when none is found."))}
      <nav class="v-rows"><button class="v-row" data-go="pager"><span><b>${L("设备管理", "Devices")}</b><em>${L("找附近的翻页器，连接、改按键、忘记", "Find page turners nearby; connect, remap keys, forget")}</em></span>${ic("go", "chev")}</button></nav>`;
  }
  if (id === "device") {
    const speed = { saving: L("最省电", "Saver"), normal: L("均衡", "Balanced"), performance: L("最流畅", "Smooth") }[state.cpuMode];
    return `<div class="v-card">${ic("device")}<span><b>Metalio E-Ink4 Plus</b><em>${L("电量", "Battery")} ${state.battery}% · ${L("SD 卡已插入", "SD card in")}</em></span></div>
      <nav class="v-rows is-seven">
        ${v2Row("power", "", L("电池与省电", "Battery & power"), L(`${speed} · 5 分钟待机 · 充电 ${state.chargeMa / 1000} A`, `${speed} · standby after 5 min · charging ${state.chargeMa / 1000} A`))}
        ${v2Row("storage", "", L("存储与 U 盘", "Storage & USB"), state.usb ? L("电脑正在当 U 盘用", "In use by a computer as a USB disk") : L("SD 卡已插入", "SD card inserted"))}
        ${v2Row("lang", "", L("语言与城市", "Language & city"), `${state.lang === "zh" ? "简体中文" : "English"} · ${simCity() || L("城市还没定位", "city not set")}`)}
        ${v2Row("datetime", "", L("日期与时间", "Date & Time"), L("自动校时、手动改时间和时区", "Auto time, set the time, time zone"))}
        ${v2Row("keys", "", L("按键与手势", "Keys & gestures"), L("改按键的功能，开关手势", "Remap keys, gestures on or off"))}
        ${v2Row("diag", "", L("诊断", "Diagnostics"), L("日志、测试、关机和重启", "Logs, tests, power off and restart"))}
        ${v2Row("about", "", L("关于", "About"), `Valet ${UPSTREAM.sourceVersion}`)}
      </nav>`;
  }
  if (id === "keys") {
    const sum = (m) => {
      if (!m) return keyActionName(KA.None);
      const list = KEY_ACTIONS.filter(([a]) => a !== KA.None && keyHas(m, a)).map(([a]) => keyActionName(a));
      return list.length ? list.join(" + ") : keyActionName(KA.None);
    };
    return `${v2Fld(L("手势识别", "Gestures"), v2Seg([["off", L("关", "Off")], ["on", L("开", "On")]], state.gestures ? "on" : "off", "data-v2-gestures"), L("支持上滑、下滑等全局手势。", "Enables swipe gestures across screens."))}
      <div class="v-fld"><label>${L("自定义按键", "Key bindings")}</label>
        <nav class="v-rows">${KEY_ORDER.map((k) => {
          const s = sum(keyGet(k, false)), l = sum(keyGet(k, true));
          return `<button class="v-row" data-v2-keyedit="${k}"><span><b>${L(KEY_NAMES[k][0], KEY_NAMES[k][1])}</b><em>${L("短按", "Short")}：${esc(s)} · ${L("长按", "Long")}：${esc(l)}</em></span>${ic("go", "chev")}</button>`;
        }).join("")}</nav></div>
      <div class="v-fld">${v2Slant([["data-v2-keyreset", L("恢复默认", "Reset defaults")]], -1)}</div>`;
  }
  if (id === "keyedit") {
    const key = state.keyEdit || "boot";
    const long = Boolean(state.keyEditLong);
    const mask = keyGet(key, long);
    const rows = (local) => {
      const items = KEY_ACTIONS.filter(([a]) => ((kbit(a) & KA_LOCAL) !== 0) === local);
      const cells = [];
      for (let i = 0; i < items.length; i += 2) {
        const pair = items.slice(i, i + 2);
        let fill = 0;
        const spec = pair.map(([a], idx) => {
          const sel = a === KA.None ? mask === 0 : keyHas(mask, a);
          if (sel) fill |= (1 << idx);
          return [`data-v2-keyact="${a}"`, keyActionName(a)];
        });
        cells.push(v2Slant(spec, fill === 1 ? 0 : fill === 2 ? 1 : -1, false, false));
      }
      return `<div class="v-slant-stack">${cells.join("")}</div>`;
    };
    return `${v2Fld(L(KEY_NAMES[key][0], KEY_NAMES[key][1]), v2Slant([['data-v2-keypress="short"', L("短按", "Short")], ['data-v2-keypress="long"', L("长按", "Long")]], long ? 1 : 0))}
      ${v2Fld(L("全局功能", "Global functions"), rows(false))}
      ${v2Fld(L("局部功能", "Page functions"), rows(true))}`;
  }
  if (id === "power") {
    return `<div class="v-card">${ic("device")}<span><b>${L("电量", "Battery")} ${state.battery}%</b><em>${state.charging ? L("正在充电", "Charging") : L("没在充电", "Not charging")}</em></span></div>
      ${v2Fld(L("CPU 模式", "CPU mode"), v2Seg([["saving", L("最省电", "Saver")], ["normal", L("均衡", "Balanced")], ["performance", L("最流畅", "Smooth")]], state.cpuMode, "data-cpu-mode"), L("越省电，下一次翻页和唤醒越慢一点。", "More saving means a slightly slower page turn and wake."))}
      <div class="v-rows">
        <div class="v-row"><span><b>${L("5 分钟没操作 → 待机", "5 min idle → standby")}</b><em>${L("屏上留着日期和待办，按电源键醒来", "Date and to-dos stay on screen; the power key wakes")}</em></span></div>
      </div>
      ${v2Fld(L("待机自动关机", "Auto-off in standby"), v2Seg([["1800", L("30 分钟", "30 min")], ["3600", L("1 小时", "1 h")], ["10800", L("3 小时", "3 h")], ["86400", L("24 小时", "24 h")]], state.standbyOff || 1800, "data-v2-standby-off"), L("开机后回到上次读的那一页。", "Reopens the page you were reading."))}
      ${v2Fld(L("充电电流", "Charging current"), v2Seg([["500", "0.5 A"], ["1000", "1 A"], ["1500", "1.5 A"]], state.chargeMa, "data-charge"), L("充电头功率小就选 0.5 A。", "Use 0.5 A with a weak charger."))}`;
  }
  if (id === "storage") {
    // U 盘只在「传输」里开关（离开那一页会自动关），这里是卡的状态和去那里的入口。
    const card = state.usb
      ? `<div class="v-card bad">${ic("x")}<span><b>${L("SD 卡 · 电脑在用", "SD card · in use by a computer")}</b><em>${L("电脑上弹出 U 盘后，这里才能用卡", "Eject it on the computer to use the card here")}</em></span></div>`
      : `<div class="v-card">${ic("device")}<span><b>${L("SD 卡 · 已插入", "SD card · inserted")}</b><em>${L("还剩 14.5 GB，共 14.8 GB", "14.5 GB free of 14.8 GB")}</em></span></div>`;
    return `${card}
      <nav class="v-rows"><button class="v-row" data-go="transfer"><span><b>${L("当 U 盘用", "Use as a USB disk")}</b><em>${L("打开「传输」的 U 盘一栏，接上电脑拷文件", "Opens the USB disk tab of Transfer; copy files from a computer")}</em></span>${ic("go", "chev")}</button></nav>`;
  }
  if (id === "lang") {
    // 所在城市（固件 settings_language_tab.cc）：自动定位（不走代理查网络位置）或手动设定；首页天气前显示不显示
    const manual = state.cityManual;
    const note = manual ? L(`手动设定：${manual}（自动定位是${state.cityAuto}）`, `Set by hand: ${manual} (located: ${state.cityAuto})`)
      : L(`自动定位：${state.cityAuto}`, `Located: ${state.cityAuto}`);
    return v2Fld(L("界面语言", "Language"), v2Seg([["zh", "简体中文"], ["en", "English"]], state.lang, "data-lang"), L("切换后立即生效", "Takes effect immediately"))
      + v2Fld(L("所在城市", "City"), v2Seg([["auto", L("自动定位", "Locate")], ["manual", L("手动设定", "Set by hand")]], manual ? "manual" : "auto", "data-city-mode"), note)
      + v2Fld(L("首页天气前显示城市", "City before the weather on Home"), v2Seg([["on", L("显示", "Show")], ["off", L("不显示", "Hide")]], state.cityShow ? "on" : "off", "data-city-show"));
  }
  if (id === "diag") {
    const fake = (names) => names.map((name) => ["data-fake", name]);
    return `${v2Fld(L("运行日志", "Runtime log"), v2Seg([["on", L("记录", "Record")], ["off", L("不记录", "Off")]], state.logOn ? "on" : "off", "data-log"),
        L("记在 SD 卡的 metalio/e-ink/logs 里。<br>出了问题时上传，方便查原因。", "Kept on the SD card in metalio/e-ink/logs.<br>Upload it when something goes wrong."))}
      ${v2Slant(fake([L("上传日志", "Upload logs"), L("清除日志", "Clear logs")]), 0)}
      <div class="v-fld"><label>${L("测试", "Tests")}</label>${v2Block(fake([L("自动测试", "Auto test"), L("触摸测试", "Touch test"), L("电池测试", "Battery test"), L("老化测试", "Aging test"), L("显示测试", "Display test"), L("UI调节", "UI adjustment")]))}</div>
      <div class="v-fld"><label>${L("设备操作", "Device")}</label>${v2Slant(fake([L("关机", "Power off"), L("重启", "Restart")]))}</div>
      <div class="v-fld"><label>${L("恢复出厂", "Factory reset")}</label><button class="v-line" data-factory-reset>${L("恢复出厂设置", "Factory reset")}</button>
        <p class="v-tip">${L("清掉账号、配对和个人记录，书和壁纸留着。", "Clears accounts, pairings and personal data; books stay.")}</p></div>`;
  }
  // 关于：先说这是什么，再是几行平实的信息。地址是假的。
  return `<div class="v-card">${ic("device")}<span><b>${L("Valet 随行", "Valet")}</b><em>${L("固件", "Firmware")} 2.0.82 · Nov 20 2026</em></span></div>
    <nav class="v-rows"><button class="v-row" data-fake><span><b>${L("检查更新", "Check for updates")}</b><em>${L("查的是官方固件的版本，有新版本会先问你", "Checks the official firmware's version; asks before installing")}</em></span>${ic("go", "chev")}</button>
      <div class="v-row"><span><b>${L("设备型号", "Device model")}</b><em>metalio-e-ink4-plus</em></span></div>
      <div class="v-row"><span><b>${L("芯片", "Chip")}</b><em>ESP32-S31 · ${L("2 核", "2 cores")}</em></span></div>
      <div class="v-row"><span><b>${L("编译时间", "Build time")}</b><em>Nov 20 2026 15:33:15</em></span></div>
      <div class="v-row"><span><b>${L("MAC 地址", "MAC")}</b><em>00:00:00:00:00:00</em></span></div>
      <div class="v-row"><span><b>${L("存储器", "Memory")}</b><em>Flash 16.0 MB · PSRAM 16.0 MB</em></span></div></nav>`;
}
// 网络页「代理」一行的说明：没设置 / 没开 / 在用 / 只在另一种上网方式下才走。
// SS 和 Trojan 只有一个密码，没有账号（和设备上 Prefs::PasswordOnly 一样）。
// 上网方式。state.linkMode 是选的，state.link 是现在在用的。自动：有存过的 Wi-Fi 就用 Wi-Fi，没有就 4G。
// 真机上：用 Wi-Fi 时连不上就转 4G；用 4G 时空闲每隔几分钟扫一次 Wi-Fi，扫到存过的就换回来。都不重启，通话中不换。
function linkWanted() {
  return state.linkMode === "auto" ? (state.wifiNearby ? "wifi" : "4G") : state.linkMode;
}
function settleLink(why) {
  const want = linkWanted();
  const name = want === "4G" ? "4G" : "Wi-Fi";
  if (want === state.link) { state.linkPending = ""; return; }
  if (state.live || phoneDemo.calling) {
    state.linkPending = want;
    log(`${why}：正在通话，先不换，挂断后换到 ${name}。`);
    return;
  }
  state.link = want;
  state.linkPending = "";
  if (want === "wifi" && !state.wifiNearby) toast(L("只用 Wi-Fi：附近没有存过的网络", "Wi-Fi only: no saved network nearby"));
  else toast(L(`已切换到${name}`, `Switched to ${name}`));
  log(`${why}：换到 ${name}，不重启；正在用的连接自己重连。`);
}
function proxyPasswordOnly() { return state.proxyKind === "ss" || state.proxyKind === "trojan"; }
function proxySummary() {
  if (!state.proxyAddr) return L("没设置。点这里填", "Not set. Tap to set up");
  const where = `${state.proxyKind === "socks5" ? "SOCKS5" : state.proxyKind === "ss" ? "SS" : state.proxyKind === "trojan" ? "Trojan" : "HTTP"} ${state.proxyAddr}`;
  const wifi = state.link === "wifi";
  if (wifi ? state.proxyWifi : state.proxyCell) return L("在用 · ", "In use · ") + where;
  if (!state.proxyWifi && !state.proxyCell) return L("没开 · ", "Off · ") + where;
  return (state.proxyWifi ? L("连 Wi-Fi 时才走 · ", "Only on Wi-Fi · ") : L("用 4G 时才走 · ", "Only on 4G · ")) + where;
}
// 「更多协议」里的协议，和 SS 的加密方式：都放在弹出列表里选，不分组、不评价（用哪种由服务器决定）。
// 列表高度是整行的倍数，拖完停在整行上；项少时面板缩到刚好放下。打开时正在用的那项尽量在中间。点一项就选上并关掉。
const PROXY_PROTOCOLS = { ss: "SS", trojan: "Trojan" };
const SS_METHODS = ["aes-128-gcm", "aes-192-gcm", "aes-256-gcm", "chacha20-ietf-poly1305", "xchacha20-ietf-poly1305",
  "aes-128-cfb", "aes-192-cfb", "aes-256-cfb", "aes-128-ctr", "aes-192-ctr", "aes-256-ctr", "chacha20-ietf"];
const PICK_ROW = 31, PICK_ROWS = 8;
function proxyPicker() {
  const proto = state.proxyPicker === "proto";
  const items = proto ? Object.entries(PROXY_PROTOCOLS) : SS_METHODS.map((m) => [m, m]);
  const current = proto ? state.proxyKind : state.proxyMethod;
  const shown = Math.min(PICK_ROWS, items.length), scrolls = items.length > shown;
  const at = items.findIndex(([v]) => v === current);
  const top = Math.max(0, Math.min(at - (shown >> 1), items.length - shown)) * PICK_ROW;
  const rows = items.map(([v, name]) => `<button class="v-pick-row${v === current ? " on" : ""}" data-proxy-choose="${v}"><b>${name}</b>${v === current ? `<em>${L("在用", "In use")}</em>` : ""}</button>`).join("");
  setTimeout(() => { const list = panel.querySelector(".v-pick-list"); if (list) list.scrollTop = top; });
  const note = scrolls ? L("要和服务器的设置一样。列表可以上下拖。", "Must match the server. Drag the list up and down.") : L("要和服务器的设置一样。", "Must match the server.");
  return `<div class="v-pick" data-pick-mask><div class="v-pick-panel${scrolls ? "" : " fit"}">
      <div class="v-pick-head"><b>${proto ? L("协议", "Protocol") : L("加密方式", "Cipher")}</b><button data-pick-close>${L("关闭", "Close")}</button></div>
      <p>${note}</p>
      <div class="v-pick-list${scrolls ? "" : " fit"}" style="height:${PICK_ROW * shown}px">${rows}</div></div></div>`;
}

function v2Settings() {
  const id = state.settingsScreen;
  const titles = {
    list: L("设置", "Settings"), talk: L("助手", "Assistant"), net: L("网络", "Network"), screen: L("显示", "Display"),
    read: L("阅读与字库", "Reading & fonts"), sysfont: L("系统字体", "System font"),
    sound: L("声音与蓝牙", "Sound & Bluetooth"), device: L("设备", "Device"),
    keys: L("按键与手势", "Keys & gestures"), keyedit: L("编辑按键", "Edit key"),
    power: L("电池与省电", "Battery & power"), storage: L("存储与 U 盘", "Storage & USB"), lang: L("语言与城市", "Language & city"),
    diag: L("诊断", "Diagnostics"), about: L("关于", "About"), proxy: L("代理", "Proxy"),
    bt: L("蓝牙", "Bluetooth"), pager: L("翻页器", "Page turner"),
    datetime: officialLeafTitle(), incoming: officialLeafTitle(),
    library: state.libAddOpen ? L("添加书架来源", "Add Shelf Source") : L("书架设定", "Shelf & sources"),
  };
  const body = id === "list" ? v2SettingsHome() : v2SettingsPane(id);
  const picker = id === "proxy" && proxyPasswordOnly() && (state.proxyPicker === "proto" || (state.proxyPicker === "cipher" && state.proxyKind === "ss")) ? proxyPicker() : "";
  return `${bar()}<main class="v-page v-set" style="position:relative;font-family:${systemFontFamily()}">${v2Head(titles[id] || titles.list)}<div class="v-pane${id === "net" ? " is-tight" : ""}">${body}</div>${v2Foot()}${id === "library" && typeof renderSearchKbOverlay === "function" ? renderSearchKbOverlay() : ""}${state.uFontGuide ? fontGuideOverlay() : ""}</main>${picker}`;
}

// 待机（2026-11-30 定稿，固件 main/ui/apps/standby/standby_classic.cc 同一版）。
// 这台设备先是 AI 终端，其次是阅读器，最后才是待办，从上到下：
//   日期一行 → 声纹 +「按住，直接问」，圆形箭头正对机身右侧的 AI 键 → 在读的书（有原书封面用封面，没有画线装书），
//   圆形箭头正对电源键 → 今天的待办。
// 待机时屏不再刷新：没有时钟，不写当时气温，电量低于 20% 才出现。
// 书名一行放得下：书名、作者、回目、进度；书名两行：只留书名和进度。
// 演示用的开关：state.sbCover = false 看没有封面的书；state.sbTitle 换一个长书名看两行的样子。
function sbBook(b, cls = "") {
  // 和阅读首页「最近阅读」同一种线装书：装订线、四针、包角、竖排题签
  return `<span class="sb-book ${cls}"><span class="v-rh-band"><i class="v-rh-corner"></i><span class="v-rh-slip"><b>${esc(b.title)}</b></span></span></span>`;
}
function sbWho() {
  if (state.provider !== "agent") return { name: L("百问", "Baiwen"), sub: "" };
  const a = state.assistants.find((x) => x.id === state.activeAssistant);
  return a ? { name: a.name, sub: a.backend } : { name: L("百问", "Baiwen"), sub: "" };
}
// 声纹：十根细竖线，高低不齐、最高的偏右一点，像一段正在说的话（固件 DrawWave 同一组高度）
const SB_WAVE = [0.22, 0.42, 0.3, 0.68, 1, 0.56, 0.84, 0.38, 0.5, 0.24];
function sbWave() {
  return `<svg viewBox="0 0 40 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round">${SB_WAVE.map((h, i) => `<line x1="${2 + i * 4}" x2="${2 + i * 4}" y1="${(12 - 11 * h).toFixed(1)}" y2="${(12 + 11 * h).toFixed(1)}"/>`).join("")}</svg>`;
}
// 演示封面：模拟器里的书没有封面图，用这张画出来的代替
const SB_DEMO_COVER = "data:image/svg+xml," + encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 120 180"><rect width="120" height="180" fill="#1a1a1a"/><rect x="8" y="8" width="104" height="164" fill="none" stroke="#f2f2f1" stroke-width="1"/><g fill="#f2f2f1" font-family="Songti SC, serif" font-size="22" font-weight="700" text-anchor="middle"><text x="88" y="44">三</text><text x="88" y="70">国</text><text x="88" y="96">演</text><text x="88" y="122">义</text></g><text x="36" y="150" fill="#f2f2f1" font-family="PingFang SC, sans-serif" font-size="9" text-anchor="middle">罗贯中 著</text><path d="M14 120c14-18 24-6 34-22s22-4 30 6" fill="none" stroke="#f2f2f1" stroke-width="1.2"/></svg>`);
function v2Standby() {
  if (state.standbyStyle === "wallpaper") return standbyScreen();
  const b = BOOKS[0];
  const title = state.sbTitle || b.title;
  const [hui, chapter] = v2Chapter();
  const pct = Math.round(((state.page + 1) / pages.length) * 100);
  const who = sbWho();
  const todos = state.todos.filter((x) => !x.done).slice(0, 3);
  const zh = state.lang === "zh";
  const low = state.battery < 20 ? `<b class="sb-low">${L(`电量 ${state.battery}%`, `Battery ${state.battery}%`)}</b>` : "";
  // 摘句：停下那一页的最后一个整句（设备上取自交给助理的那一页文字，只在内存里，开机后要读过一页才有）
  const sentences = (pages[state.page] || []).join("").split(/(?<=[。！？])/).filter((x) => x.trim());
  const quote = sentences.slice(-1)[0] || "";
  return `<div class="v-sb3">
    <header><span>${L("11 月 17 日", "17 Nov")}　${t("tue")}${zh ? `　${t("lunar")}` : ""}</span>${low}</header>
    <section class="sb-ai">
      <span class="sb-ai-icon">${sbWave()}</span>
      <div class="sb-ai-cta"><b>${L("按住，直接问", "Hold and ask")}</b><i class="sb-arrow"></i></div>
      <p class="sb-ai-who">${L("问", "Ask")} ${esc(who.name)}${who.sub ? ` · ${esc(who.sub)}` : ""}</p>
    </section>
    <section class="sb-read3">
      ${state.sbCover !== false ? `<span class="sb-cover"><img src="${SB_DEMO_COVER}" alt=""></span>` : sbBook(b, "is-mid")}
      <div class="sb-r3-t${[...title].length > 14 ? " is-long" : ""}"><b>${esc(title)}</b><span>${esc(b.author)}</span><span>${esc(hui)} ${esc(chapter)}</span>
        <span class="sb-r3-prog"><span class="sb-r2-line"><i style="width:${pct}%"></i></span><em>${pct}%</em></span></div>
      ${quote ? `<p class="sb-r2-quote">「${esc(quote)}」</p>` : ""}
    </section>
    <div class="sb-read-cta"><span>${L("按电源键，接着读", "Power key: keep reading")}</span><i class="sb-arrow"></i></div>
    <footer><em>${L("今天", "Today")}</em><ul>${todos.length ? todos.map((x) => `<li><i></i>${esc(x.text)}</li>`).join("") : `<li class="none">${L("没有待办", "Nothing to do")}</li>`}</ul></footer>
  </div>`;
}

// 最近阅读：书从左到右一本压一本，最右边、最上面的是最近读的那本，封面露全；
// 下面压着的每本只露出一条书脊，书名竖排、靠上写，方便挑。
// 0 本：一句提示；1 本：一整本；2–8 本：叠放；超过 8 本只放最近的 8 本（书脊再窄就认不出字了）。
const RECENT_MAX = 8;
function recentBooks() {
  const pool = [
    ...BOOKS.map((b, i) => ({ title: b.title, author: b.author, attr: `data-book="${i}"` })),
    ...LIB_BOOKS.map((b) => ({ ...b, attr: `data-go="reader"` })),
  ];
  const n = Math.max(0, Math.min(RECENT_MAX, state.recentCount ?? 4));
  return pool.slice(0, n); // 第 0 本最近
}
// 作者去掉「[法]」这类国别，几位作者只写第一位，不超过 6 个字就写在书脊下面；书名长就把题签截短给作者让位。
function recentAuthor(b) {
  const whole = String(b.author || "").replace(/^[\[［(（][^\]］)）]*[\]］)）]/, "").trim();
  // 取第一段带中文的：「曹雪芹.高鹗」→ 曹雪芹，「W.J.T.米切尔」→ 米切尔；没有中文就整个名字
  const a = whole.split(/[ ,.;/&、，；·／　]/).find((x) => /[^\x00-\x7f]/.test(x) && [...x].length <= 6) || whole;
  return a && [...a].length <= 6 ? a : "";
}
// 线装书书脊：装订线、四针线、上下包角；书名写在白纸签上，放不下时末尾是竖排省略号「︙」。
function recentSlip(b) {
  const a = recentAuthor(b);
  const chars = [...b.title];
  const max = a ? 6 : 9; // 和固件一样按书脊高度留位置：有作者时少写几个字
  const title = chars.length > max ? chars.slice(0, max - 1).join("") + "︙" : b.title;
  return `<span class="v-rh-slip"><b>${esc(title)}</b></span>${a ? `<em class="v-rh-au">${esc(a)}</em>` : ""}`;
}
// 最上面那本（最近读的）封面露全；下面压着的只露书脊。
function v2RecentStack() {
  const books = recentBooks();
  if (!books.length) return `<div class="v-rh-recent is-empty"><p>${L("还没读过书，去书架挑一本", "Nothing read yet. Pick one from the shelf")}</p></div>`;
  const n = books.length;
  // 有原书封面（b.coverImg）就用封面、不写书名作者；没有就和别的书一样画成线装书。模拟器里的书都没有封面图。
  const cards = books.slice().reverse().map((b, i) => i === n - 1 && b.coverImg
    ? `<button class="v-rh-book is-top has-cover" ${b.attr} style="--i:${i}" title="${esc(b.title)}"><img src="${esc(b.coverImg)}" alt=""></button>`
    : `<button class="v-rh-book${i === n - 1 ? " is-top" : ""}" ${b.attr} style="--i:${i}" title="${esc(b.title)}">
      <span class="v-rh-band"><i class="v-rh-corner"></i>${recentSlip(b)}</span></button>`).join("");
  return `<div class="v-rh-recent" style="--n:${n}"><div class="v-rh-stack">${cards}</div></div>`;
}

// 阅读应用首页：一屏放完。进度、本周、最近在读、进书架。不套官方那一页，免得状态栏画两次、底下被切掉。
function v2ReadingHome() {
  const pct = Math.round(((state.page + 1) / pages.length) * 100);
  const days = t("days");
  const bars = [18, 28, 12, 40, 22, 8, 16].map((h, i) =>
    `<i style="height:${h}%" class="${i === 1 ? "on" : ""}"></i>`).join("");
  return `${bar()}<main class="v-page v-readhome">${v2Head(L("阅读", "Reading"))}
    <button class="v-rh-now" data-go="reader">
      <i class="rh-cover">三国<br>演义</i>
      <span><b>三国演义</b><em>${L("第一回 · 第", "Ch.1 · p.")} ${state.page + 1} ${L("页", "")}</em>
        <span class="v-track"><i style="width:${pct}%"></i></span></span>
      <b class="v-rh-pct">${pct}%</b></button>
    <section class="v-rh-week">
      <div><b>${L("本周", "This week")}</b><span>42.0 ${t("minutes")}</span></div>
      <div class="v-rh-chart">${bars}</div>
      <div class="v-rh-days">${days.map((d) => `<span>${d}</span>`).join("")}</div>
    </section>
    <section class="v-rh-stats">
      <div><b>42.0m</b><span>${t("weekDur")}</span></div>
      <div><b>3.5h</b><span>${t("totalDur")}</span></div>
      <div><b>0${t("count")}</b><span>${t("finished")}</span></div>
    </section>
    <p class="v-rh-h">${t("recent")}</p>
    ${v2RecentStack()}
    <button class="v-rh-shelf" data-go="shelf">${ic("shelf")}<b>${L("书架", "Shelf")}</b><span>${L("全部的书", "All books")}</span>${ic("go", "chev")}</button>
    ${v2Foot()}
  </main>`;
}

// 其余应用沿用官方的结构，加上统一的页头。阅读首页自己画，不套官方那一页。
function v2Screen() {
  const s = state.screen;
  if (s === "home") return v2Home();
  if (s === "ai") return v2Ai();
  if (s === "reader") return v2Reader();
  if (s === "settings") return v2Settings();
  if (s === "shelf") return v2Shelf();
  if (s === "detail") return v2ReadingHome();
  if (s === "tasks") return v2Tasks();
  if (s === "transfer") return v2Transfer();
  if (s === "buddy") return v2Buddy();
  if (s === "wallpaper") return v2Walls();
  if (s === "wall") return v2Wall();
  if (s === "wgen") return v2WallGen();
  if (s === "cwall") return v2CommWall();
  if (s === "store") return v2Store();
  if (s === "phone") return phone({valet: true});
  if (s === "sms") return smsList();         // 2.0.91 短信
  if (s === "files") return fileManager();   // 2.0.92 文件管理
  const html = { wallpaper, wall, tasks, transfer, store, shelf, book, buddy, wifi, pager }[s]();
  // 还没重画的官方页（Wi-Fi、翻页器……）：去掉它自己的那条状态栏，套上统一页头页脚
  const body = html.startsWith('<div class="bar sb"') ? html.slice(html.indexOf("</span></div>") + "</span></div>".length) : html;
  return `${bar()}<main class="v-page">${v2Head(names()[s])}<div class="v-app">${body}</div>${v2Foot()}</main>`;
}

// ── 每日清单
function v2Tasks() {
  const done = state.taskTab === "done";
  const open = state.todos.filter((x) => !x.done).length;
  const fin = state.todos.length - open;
  const list = state.todos.filter((x) => done ? x.done : !x.done);
  const rows = list.length
    ? `<div class="v-tlist">${list.map((x) => {
        const i = state.todos.indexOf(x);
        return `<button class="v-trow${x.done ? " done" : ""}" data-task="${i}"><i>${x.done ? ic("check") : ""}</i><span>${esc(x.text)}</span></button>`;
      }).join("")}</div>`
    : done ? v2Empty(L("还没有做完的", "Nothing done yet"), L("做完一条，点它，选「完成」。", "Tap an item and choose Done."))
      : v2Empty(L("今天没有待办", "Nothing to do today"), L("按住 AI 键说「记一下……」，助理会记到这里。", "Hold the AI key and say “note that…”."));
  const item = state.taskOpen >= 0 ? state.todos[state.taskOpen] : null;
  const sheet = item ? `<div class="v-mask" data-task-cancel><div class="v-sheet">
      <p>${esc(item.text)}</p>
      ${item.done ? "" : `<button class="v-block" data-task-do="done">${L("完成", "Done")}</button>`}
      ${v2Slant([['data-task-do="del"', L("删掉", "Delete")], ["data-task-cancel", L("算了", "Cancel")]])}
    </div></div>` : "";
  return `${bar()}<main class="v-page" style="position:relative">${v2Head(names().tasks, L(`${open} 条没做`, `${open} open`), `<button class="v-ltag-btn" data-trefresh>${ic("refresh")}${L("刷新", "Refresh")}</button>`)}
    ${v2Pick([["todo", L("待办", "To do")], ["done", L(`做完了 ${fin}`, `Done ${fin}`)]], state.taskTab, "data-ttab")}
    <div class="v-pane">${rows}</div>${v2Foot("1 / 1")}${sheet}</main>`;
}

// ── 传输：一页看全。上面是手机推过来、等着存的；下面是三种从电脑手机往里传的办法，点进去一步一步做。
function v2Transfer() {
  const view = state.xferView;
  if (view === "local") {
    const on = state.localService;
    return `${bar()}<main class="v-page">${v2Head(L("同一 Wi-Fi 上传", "Upload over Wi-Fi"), on ? L("开着", "On") : L("关着", "Off"))}
      <div class="v-pane">
        ${on ? v2Steps([L("手机或电脑连上和本机同一个 Wi-Fi", "Join the same Wi-Fi as this device"),
                        `${L("浏览器打开", "Open in a browser")}<code class="v-code">${esc(state.localServiceUrl)}</code>`,
                        L("把书、字库、壁纸拖进去，传完会出现在书架和壁纸里", "Drop books, fonts or wallpapers; they appear on the shelf and in Wallpaper")])
             : v2Empty(L("还没开", "Not started"), L("开了以后，在同一个 Wi-Fi 下用浏览器传书、字库和壁纸。只有 4G 时用「设备开热点」。", "Once on, upload from a browser on the same Wi-Fi. On 4G only, use the hotspot instead."))}
      </div>
      <div class="v-acts">${on ? `<button class="v-line wide" data-local-service>${L("关掉", "Stop")}</button>` : `<button class="v-block" data-local-service>${L("开始上传", "Start")}</button>`}</div>
      ${v2Foot()}</main>`;
  }
  if (view === "ap") {
    return `${bar()}<main class="v-page">${v2Head(L("设备开热点", "Device hotspot"), L("不用路由器", "No router needed"))}
      <div class="v-pane">${v2Steps([
        `${L("手机连 Wi-Fi「Metalio-EINK」，或扫下面的码", "Join Wi-Fi “Metalio-EINK” or scan the code")}<span class="v-qr">QR</span>`,
        `${L("浏览器打开", "Open in a browser")}<code class="v-code">http://192.168.4.1</code>`])}</div>
      ${v2Foot()}</main>`;
  }
  if (view === "usb") {
    return `${bar()}<main class="v-page">${v2Head(L("当 U 盘用", "USB disk"), state.usb ? L("已接上电脑", "Connected") : L("没接", "Off"))}
      <div class="v-pane">${v2Empty(state.usb ? L("电脑里能看到它了", "It shows up on the computer") : L("用数据线接上电脑", "Connect to a computer"),
        state.usb ? t("usbOnHint") : t("usbOffHint"))}</div>
      <div class="v-acts">${state.usb ? `<button class="v-line wide" data-usb>${t("usbOn")}</button>` : `<button class="v-block" data-usb>${t("usbOff")}</button>`}</div>
      ${v2Foot()}</main>`;
  }
  const kinds = { "书籍": L("书", "Book"), "壁纸": L("壁纸", "Wallpaper"), "字体": L("字库", "Font") };
  const inbox = PUSH.map(([name, kind]) => `<div class="v-row"><span><b>${esc(name)}</b><em>${kinds[kind]} · ${L("手机推来的", "from your phone")}</em></span><button class="v-line sm">${L("存下", "Save")}</button></div>`).join("");
  const ways = [
    ["local", "upload", L("同一 Wi-Fi 上传", "Upload over Wi-Fi"), state.localService ? L(`开着 · ${state.localServiceUrl}`, `On · ${state.localServiceUrl}`) : L("浏览器里传书、字库、壁纸", "Books, fonts, wallpapers from a browser")],
    ["ap", "hotspot", L("设备开热点", "Device hotspot"), L("没有路由器时，手机直连本机", "No router: connect your phone directly")],
    ["usb", "device", L("当 U 盘用", "USB disk"), state.usb ? L("已接上电脑", "Connected") : L("数据线接电脑，直接拷文件", "Copy files over a cable")],
  ].map(([id, icon, name, note]) => `<button class="v-row" data-xfer="${id}">${ic(icon)}<span><b>${name}</b><em>${note}</em></span>${ic("go", "chev")}</button>`).join("");
  return `${bar()}<main class="v-page">${v2Head(names().transfer, "", `<button class="v-ltag-btn" data-crefresh>${ic("refresh")}${L("刷新", "Refresh")}</button>`)}
    <div class="v-pane">
      <p class="v-sec">${L("手机推来的", "From your phone")}<em>${PUSH.length}</em></p>
      <nav class="v-rows">${inbox}</nav>
      <p class="v-sec">${L("从电脑、手机传进来", "Send from a computer or phone")}</p>
      <nav class="v-rows">${ways}</nav>
    </div>${v2Foot()}</main>`;
}

// ── workbuddy
function v2Buddy() {
  if (!state.buddyBound) {
    return `${bar()}<main class="v-page">${v2Head("workbuddy", L("还没绑定", "Not linked"))}
      <div class="v-pane">${v2Steps([
        `${L("用手机扫这个码登录", "Scan this code with your phone")}<span class="v-qr big">QR<b>5 min</b></span>`,
        L("在手机上点「授权」，这台设备就绑定到你的 workbuddy 助理", "Tap Authorise on the phone to link this device")])}
        <button class="v-line dashed" data-buddy-ok>${t("pretend")}</button></div>
      ${v2Foot()}</main>`;
  }
  const menu = state.buddyMenu ? `<nav class="v-rows"><button class="v-row" data-buddy-sync><span><b>${t("sync")}</b></span></button><button class="v-row" data-buddy-relink><span><b>${t("relink")}</b></span></button></nav>` : "";
  return `${bar()}<main class="v-page">${v2Head("workbuddy", L("在线", "Online"), `<button class="v-ltag-btn" data-buddy-menu>${L("更多", "More")}</button>`)}
    <div class="v-pane">${menu}${v2Empty(t("ready"), `${t("todayWork")}<br>${t("hold")}`)}</div>
    ${v2Foot()}</main>`;
}

// ── 壁纸：和书架一样的三列，两端贴边线；末尾一格「传壁纸」去传输页
// 壁纸和阅读背景分开：类型跟着图走（社区下载的跟社区分类，画出来的和以前的算壁纸），可以改。
function wallKind(w) {
  return w && w[4] === "reading" ? "reading" : "wallpaper";
}
function wallTag(use) {
  return use === "standby" ? L("待机", "Standby") : use === "shutdown" ? L("关机", "Off") : use === "reading" ? L("在用", "In use") : "";
}

// ── 壁纸社区（官方的，不用登录）：/xiaozhi/api/community/wallpapers?pageNum&pageSize&resourceType&categoryId
// 接口的 deviceModel 对壁纸不起作用（会混进 480×800 的彩图），所以按本机屏幕尺寸（state.display）在设备上筛。
// 列表用图床的缩略图（x-oss-process=image/resize,w_200，7–40 KB）；点进去再取 684×1216 的灰度原图（8 位灰 PNG，设备直接能放）。
const COMM_CATS = [[0, "全部", "All"], [1, "风景", "Scenery"], [2, "动漫", "Anime"], [3, "简约", "Minimal"], [4, "插画", "Illustration"], [5, "暗黑", "Dark"], [6, "可爱", "Cute"], [7, "文字", "Text"], [8, "抽象", "Abstract"]];
const COMM_TITLES = ["芙莉莲", "有生之年", "雪夜", "远山", "猫和书", "海边", "一盏灯", "松风", "旧街", "晨雾", "落日", "小狐狸", "星空", "竹影", "纸鹤", "长亭"];
const COMM_USERS = ["麦辣鸡腿堡", "豆豆", "阿青", "木子", "小满", "Lin"];
function commItems() {
  // 假数据：按类型和分类生成一串，id 递减（新的在前）
  const c = state.comm, total = c.type === "reading" ? 51 : c.cat ? 40 + c.cat * 3 : 120;
  return Array.from({ length: total }, (_, i) => {
    const id = 1308 - i * 3 - c.cat * 7 - (c.type === "reading" ? 500 : 0);
    const cat = c.cat || (id % 8) + 1;
    return { id, title: COMM_TITLES[id % COMM_TITLES.length], user: COMM_USERS[id % COMM_USERS.length], cat, likes: id % 13, image: COMMUNITY_WALL_IMAGES[id % COMMUNITY_WALL_IMAGES.length] };
  });
}
function commCatName(id) {
  const c = COMM_CATS.find(([k]) => k === id) || COMM_CATS[0];
  return L(c[1], c[2]);
}
function v2Community() {
  const c = state.comm, all = commItems(), list = all.slice(0, c.shown);
  const cells = list.map((x) => `<button class="v-wcell" data-cw="${x.id}"><i class="v-wimg" data-wall-image="${x.image}">${c.got.includes(x.id) ? `<em>${L("已下载", "Saved")}</em>` : ""}</i><span>${esc(x.title)}</span></button>`).join("");
  const more = c.shown < all.length ? `<p class="v-comm-more">${L("往下翻，接着加载", "Keep scrolling for more")}</p>` : `<p class="v-comm-more">${L("到底了", "That's all")}</p>`;
  const picker = c.picking ? `<div class="v-mask" data-cm-close><div class="v-sheet"><p><b>${L("分类", "Category")}</b></p>
      <div class="v-slant-stack">${[0, 1, 2].map((r) => {
        const row = COMM_CATS.slice(r * 3, r * 3 + 3);
        // 选东西的面板：只填选中的那格（不黑白相间，不然看不出选了哪个）；三排斜线一正一反一正
        return v2Slant(row.map(([id]) => [`data-cm-cat="${id}"`, commCatName(id)]), row.findIndex(([id]) => id === c.cat), false, false);
      }).join("")}</div></div></div>` : "";
  // 一个斜切框三格：壁纸 / 阅读背景（选中的填黑）/ 分类
  return `<div class="v-comm-bar">${v2Slant([['data-cm-type="wallpaper"', L("壁纸", "Wallpaper")], ['data-cm-type="reading"', L("阅读背景", "Reading")], ["data-cm-pick", `${commCatName(c.cat)} ▾`]], c.type === "reading" ? 1 : 0)}</div>
    <div class="v-pane v-comm-pane"><div class="v-wgrid">${cells}</div>${more}</div>${picker}`;
}
// 社区里的一张：大图 + 谁传的；先下载到「我的」，下载后可以直接设为待机 / 关机 / 阅读背景
function v2CommWall() {
  const c = state.comm, x = commItems().find((it) => it.id === c.open) || commItems()[0];
  const got = c.got.includes(x.id);
  const mine = WALLS.find((w) => w[3] === x.id);
  const use = (id, name) => mine && mine[1] === id ? `${ic("check")}${name}` : name;
  const acts = got
    ? `<div class="v-wbtns">${wallKind(mine) === "reading" ? v2Slant([['data-cw-use="reading"', use("reading", L("设为阅读背景", "Use for reading"))]]) : v2Slant([['data-cw-use="standby"', use("standby", L("设为待机", "Standby"))], ['data-cw-use="shutdown"', use("shutdown", L("设为关机", "Power-off"))]])}</div>`
    : `<div class="v-acts"><button class="v-block" data-cw-get>${L("下载到我的壁纸", "Save to my wallpapers")}</button></div>`;
  return `${bar()}<main class="v-page">${v2Head(esc(x.title), `${commCatName(x.cat)} · ${esc(x.user)}`)}
    <div class="v-pane"><i class="v-wimg big" data-wall-image="${x.image}">${got ? `<em>${L("已在我的壁纸里", "In my wallpapers")}</em>` : ""}</i></div>
    ${acts}${v2Foot()}</main>`;
}
function v2CommAfterRender() {
  const pane = panel.querySelector(".v-comm-pane");
  if (!pane) return;
  pane.scrollTop = state.comm.scroll;
  // 瀑布流：滚到离底部不到一屏就再加载 12 张（设备上是翻到最后一屏时在后台取下一页）
  pane.addEventListener("scroll", () => {
    state.comm.scroll = pane.scrollTop;
    if (pane.scrollTop + pane.clientHeight > pane.scrollHeight - 40 && state.comm.shown < commItems().length && !state.comm.loading) {
      state.comm.loading = true;
      later("comm", 350, () => { state.comm.shown += 12; state.comm.loading = false; log(`社区：再取一页（pageNum=${Math.ceil(state.comm.shown / 12)}）。`); render(); });
    }
  }, { passive: true });
}
function v2Walls() {
  const used = WALLS.map(([name, use], i) => [name, use, i]).filter(([name]) => name !== "空");
  const community = state.wallTab === "community";
  const tabs = v2Pick([["mine", L(`我的 ${used.length}`, `Mine ${used.length}`)], ["community", L("社区", "Community")]], state.wallTab, "data-wtab");
  const kind = state.mineKind;
  const ofKind = used.filter(([, , i]) => wallKind(WALLS[i]) === kind);
  const count = (k) => used.filter(([, , i]) => wallKind(WALLS[i]) === k).length;
  const cells = ofKind.map(([name, use, i]) => {
    const tag = wallTag(use);
    const item = WALLS[i];
    return `<button class="v-wcell" data-wall="${i}"><i class="v-wimg"${wallImage(item)}>${tag ? `<em>${tag}</em>` : ""}</i><span>${esc(name)}</span></button>`;
  }).join("");
  // 斜切切换：选中的那格填黑
  const mineBar = `<div class="v-comm-bar">${v2Slant([['data-mk="wallpaper"', L(`壁纸 ${count("wallpaper")}`, `Wallpapers ${count("wallpaper")}`)], ['data-mk="reading"', L(`阅读背景 ${count("reading")}`, `Reading ${count("reading")}`)]], kind === "reading" ? 1 : 0)}</div>`;
  const mineBody = cells ? `<div class="v-wgrid">${cells}</div>` : v2Empty(kind === "reading" ? L("还没有阅读背景", "No reading backgrounds") : L("还没有壁纸", "No wallpapers"),
    kind === "reading" ? L("去「社区」挑一张，或把一张壁纸改成阅读背景。", "Pick one in Community, or turn a wallpaper into one.") : L("去「社区」挑，或用上面的以文生图。", "Pick one in Community, or draw one."));
  return `${bar()}<main class="v-page" style="position:relative">${v2Head(names().wallpaper, community ? "" : L(`${used.length} 张`, `${used.length}`), `<div class="v-lhead-acts v-lpair"><button class="v-ltag-btn" data-wgen="words">${ic("spark")}${L("以文生图", "Words to picture")}</button><button class="v-ltag-btn" data-wgen="picture">${ic("cam")}${L("以图改图", "Picture to picture")}</button></div>`)}
    ${tabs}${community ? v2Community() : `${mineBar}<div class="v-pane">${mineBody}</div>`}${v2Foot(community ? `${Math.min(state.comm.shown, commItems().length)} / ${commItems().length}` : "1 / 1")}</main>`;
}
// 一张图：页头是名字和大小，大图，下面两排斜切按钮拼成一块（黑白相间）。
// 壁纸：设为关机 / 待机；阅读背景：设为阅读背景 + 看看效果（大图上叠一段正文）。两边都能改类型。
function v2Wall() {
  const item = WALLS[state.wallIndex] || WALLS[0];
  const reading = wallKind(item) === "reading";
  const tag = wallTag(item[1]);
  const use = (id, name) => item[1] === id ? `${ic("check")}${name}` : name;
  const peek = reading && state.wallPeek ? `<div class="v-wpeek"><b>${L("第一回", "Chapter 1")}</b>${L("滚滚长江东逝水，浪花淘尽英雄。是非成败转头空。", "Wave upon wave the river flows east, washing away the heroes of old.")}</div>` : "";
  const rows = reading
    ? `${v2Slant([['data-wuse="reading"', use("reading", L("设为阅读背景", "Use for reading"))], ["data-wadjust", L("调整", "Adjust")], ['data-wkind="wallpaper"', L("改成壁纸", "Make wallpaper")]], [1])}${v2Slant([["data-wpeek", state.wallPeek ? L("收起效果", "Hide preview") : L("看看效果", "Preview")], ["data-wredo", `${ic("spark")}${L("改这张", "Rework")}`], ["data-wdel", L("删除", "Delete")]], [0, 2], false, false)}`
    : `${v2Slant([['data-wuse="shutdown"', use("shutdown", L("设为关机", "Power-off"))], ['data-wuse="standby"', use("standby", L("设为待机", "Standby"))], ["data-wadjust", L("调整", "Adjust")]], [1])}${v2Slant([['data-wkind="reading"', L("改成阅读背景", "Make reading bg")], ["data-wredo", `${ic("spark")}${L("改这张", "Rework")}`], ["data-wdel", L("删除壁纸", "Delete")]], [0, 2], false, false)}`;
  return `${bar()}<main class="v-page">${v2Head(esc(item[0]), `${reading ? L("阅读背景", "Reading") : L("壁纸", "Wallpaper")} · 47 KB`)}
    <div class="v-pane"><i class="v-wimg big"${wallImage(item)}>${tag ? `<em>${tag}</em>` : ""}${peek}</i></div>
    <div class="v-wbtns v-slant-stack">${rows}</div>
    ${v2Foot()}</main>`;
}

// ── 画壁纸：说一句（或点一个例子），选个画法，让自己的助理画；也可以照一张已有的壁纸改。
// 要的尺寸和灰度从设备读（state.display），跟着请求一起送过去，助理那边按它出图、转灰度。
const WGEN_STYLES = [["ink", "水墨", "Ink"], ["print", "版画", "Woodcut"], ["line", "线描", "Line"], ["photo", "照片", "Photo"]];
const WGEN_EXAMPLES = [["雪夜里一间小木屋，窗户亮着", "A cabin on a snowy night, one window lit"], ["宋画里的远山和小舟", "Distant hills and a boat, Song style"], ["一只猫睡在一摞书上", "A cat asleep on a pile of books"]];
function wgenAssistant() {
  return state.assistants.find((item) => item.id === state.activeAssistant);
}
function wgenSrcName() {
  const g = state.wgen;
  if (g.src === "last") return L("刚画的这张", "the last one");
  if (g.src === "photo") return L("刚拍的照片", "the photo");
  return g.src >= 0 ? (WALLS[g.src] || [""])[0] : "";
}
function wgenSpec() {
  const d = state.display;
  return `${d.w} × ${d.h} · ${L(`${d.grays} 级灰`, `${d.grays} greys`)}`;
}
function v2WallGen() {
  const g = state.wgen;
  const who = wgenAssistant();
  const head = (sub, right = "") => v2Head(g.mode === "picture" ? L("以图改图", "Picture to picture") : L("以文生图", "Words to picture"), sub, right);
  // 两个一级入口做成斜切页签（同每日清单「待办 / 做完了」），在这一页也能来回切
  const tabs = v2Pick([["words", L("以文生图", "Words to picture")], ["picture", L("以图改图", "Picture to picture")]], g.mode, "data-wg-mode");
  // 画图只走自己的助理；官方云和还没配对时说清楚去哪儿开
  if (state.provider !== "agent" || !agentReady()) {
    return `${bar()}<main class="v-page">${head("")}<div class="v-pane">${v2Empty(L("画壁纸要用自己的助理", "Drawing needs your own assistant"),
      L("设置 → 谁来回答，选「自建」并配对 OpenClaw 或 Hermes。官方云不画图。", "Settings → Assistant: choose Custom and pair OpenClaw or Hermes."))}</div>
      <div class="v-acts"><button class="v-block" data-wg-settings>${L("去设置", "Open settings")}</button></div>${v2Foot()}</main>`;
  }
  if (who && who.caps && who.caps.img === false) {
    return `${bar()}<main class="v-page">${head(esc(who.name))}<div class="v-pane">${v2Empty(L(`「${esc(who.name)}」还不会画图`, `${esc(who.name)} can't draw yet`),
      L(`${esc(who.backend)} 那边装上带画图的插件就能用；也可以在设置里换一个会画的助理。`, `Update the ${esc(who.backend)} plugin, or switch to an assistant that can draw.`))}</div>
      <div class="v-acts"><button class="v-line wide" data-wg-settings>${L("换助理", "Switch assistant")}</button></div>${v2Foot()}</main>`;
  }
  const src = wgenSrcName();
  if (g.phase === "drawing") {
    // 墨水屏不放动画：三步，走到哪一步把那一行换成黑块
    const steps = [L(`送给 ${who.name}：${src ? `照「${src}」改，` : ""}要 ${wgenSpec()}`, `Sent to ${who.name}: ${wgenSpec()}`),
      L("在画，一般 20–40 秒", "Drawing, usually 20–40 s"), L(`缩到 ${state.display.w} × ${state.display.h}，转成 ${state.display.grays} 级灰`, `Fit and convert to ${state.display.grays} greys`)];
    return `${bar()}<main class="v-page">${head(esc(who.name))}<div class="v-pane">
      <div class="v-wgen-q">${esc(wgenSaid())}<em>${wgenStyleName()}</em></div>
      <ol class="v-wgen-steps">${steps.map((s, i) => `<li class="${i < g.step ? "done" : i === g.step ? "on" : ""}"><i>${i < g.step ? ic("check") : i + 1}</i><span>${s}</span></li>`).join("")}</ol></div>
      <div class="v-acts"><button class="v-line wide" data-wg-stop>${L("不画了", "Stop")}</button></div>${v2Foot()}</main>`;
  }
  if (g.phase === "done") {
    return `${bar()}<main class="v-page">${head(L("画好了", "Done"), `<span class="v-wgen-spec">${wgenSpec()}</span>`)}
      <div class="v-pane"><i class="v-wimg big" data-wall-image="${generatedWallImage(g.made)}"><em>${L("还没存", "Not saved")}</em></i><p class="v-tip v-wgen-said">${esc(wgenSaid())} · ${wgenStyleName()}</p></div>
      <div class="v-wbtns">${v2Slant([["data-wg-save", L("存下来", "Save")], ["data-wg-again", L("再画一张", "Again")], ["data-wg-more", `${ic("spark")}${L("接着改", "Refine")}`]], 0)}</div>
      ${v2Foot()}</main>`;
  }
  // 起草：上面是要画什么（说的话或点的例子），照哪张改，画法；最下面「按住说 / 画」
  const said = g.phase === "listening" ? `<b class="v-wgen-hint">${L("在听……松开就填进来", "Listening… release to fill in")}</b>`
    : g.prompt ? esc(g.prompt) : g.mode === "picture"
      ? `<b class="v-wgen-hint">${L("想怎么改就说一句（比如「换成雪天」）；不说就按下面的画法重画。", "Say how to change it, or just pick a style below.")}</b>`
      : `<b class="v-wgen-hint">${L("按住下面的「按住说」或 AI 键，说想要什么样的。", "Hold the button below or the AI key and describe it.")}</b>`;
  // 从哪画起：只凭描述 / 拍一张（有摄像头才有）/ 选一张已有的图。选了图，下面一条写着照哪张、能换能去掉。
  const from = g.src === "photo" ? "photo" : g.src === -1 ? "" : "pick";
  const fromItems = [...(state.hasCamera ? [["photo", L("拍一张", "Take photo")]] : []), ["pick", L("选一张", "Pick one")]];
  const thumbClass = g.src === "photo" ? " photo" : "";
  const thumbImage = g.src === "last" ? ` data-wall-image="${generatedWallImage(g.made)}"` : wallImage(WALLS[g.src]);
  const again = g.src === "photo" ? `<button class="v-line sm" data-wg-from="photo">${L("重拍", "Retake")}</button>` : g.src !== "last" ? `<button class="v-line sm" data-wg-from="pick">${L("换一张", "Change")}</button>` : "";
  const srcRow = src ? `<div class="v-wgen-src"><i class="v-wimg${thumbClass}"${thumbImage}></i><span>${L(`照「${esc(src)}」画`, `From “${esc(src)}”`)}<em>${L("保留构图，按描述改", "Keeps the layout, changes what you say")}</em></span>${again}<button data-wg-src-drop aria-label="${L("不照这张", "Drop")}">${ic("x")}</button></div>` : "";
  // 以图改图：先有一张图。还没有时只给两个大按钮，别的都不出现
  // 没有摄像头：拍一张的位置换成「从手机传」（去传输页，传进来的图就在壁纸里，回来能选）
  const phoneTip = state.hasCamera ? "" : `<p class="v-tip">${L("手机里的照片用「传输」传进来，回到这里就能选。", "Send photos from your phone with Transfer, then pick them here.")}</p>`;
  const fromRow = g.mode !== "picture" ? "" : src ? "" : `<div class="v-wgen-pick0">${v2Slant([...fromItems.map(([id, name]) => [`data-wg-from="${id}"`, `${ic(id === "photo" ? "cam" : "wall")}${name}`]), ...(state.hasCamera ? [] : [['data-go="transfer"', `${ic("upload")}${L("从手机传", "From phone")}`]])], -1, true)}</div>
      <p class="v-tip">${L("照它的构图改：换季节、换画法、把照片变成画。", "Keeps its layout: change the season, the style, or turn a photo into a painting.")}</p>${phoneTip}`;
  const picker = g.picking ? `<div class="v-mask" data-wg-pick-close><div class="v-sheet"><p><b>${L("照哪一张画", "Start from which")}</b></p>
      <div class="v-wgrid v-wgen-pick">${WALLS.map((w, i) => [w, i]).filter(([w]) => w[0] !== "空").map(([w, i]) => `<button class="v-wcell" data-wg-pick="${i}"><i class="v-wimg"${wallImage(w)}></i><span>${esc(w[0])}</span></button>`).join("")}</div>
      <button class="v-line wide" data-wg-pick-close>${L("算了", "Cancel")}</button></div></div>` : "";
  // 刚拍完：墨水屏没有取景，拍完先放大给人看一眼，不对就重拍。照片只在这一页用，不存进壁纸。
  if (g.checking) {
    return `${bar()}<main class="v-page">${head(L("刚拍的", "Just taken"))}
      <div class="v-pane"><i class="v-wimg big photo"></i><p class="v-tip">${L("只拿来改图，不存进壁纸。", "Only used for this drawing, not saved.")}</p></div>
      <div class="v-wbtns">${v2Slant([['data-wg-from="photo"', `${ic("cam")}${L("重拍", "Retake")}`], ["data-wg-use-photo", L("用这张", "Use it")]], 1)}</div>
      ${v2Foot()}</main>`;
  }
  const examples = g.prompt || src ? "" : `<div class="v-wgen-ex">${WGEN_EXAMPLES.map(([zh, en], i) => `<button class="v-line sm" data-wg-ex="${i}">${L(zh, en)}</button>`).join("")}</div>`;
  return `${bar()}<main class="v-page" style="position:relative">${head(esc(who.name), `<span class="v-wgen-spec">${wgenSpec()}</span>`)}
    ${tabs}<div class="v-pane">${fromRow}${srcRow}${g.mode === "picture" && !src ? "" : `<div class="v-wgen-q${g.phase === "listening" ? " rec" : ""}">${said}</div>${g.mode === "words" ? examples : ""}`}
      ${g.mode === "picture" && !src ? "" : v2Fld(L("画法", "Style"), v2Slant(WGEN_STYLES.map(([id, zh, en]) => [`data-wg-style="${id}"`, L(zh, en)]), WGEN_STYLES.findIndex(([id]) => id === g.style)))}</div>
    ${g.mode === "picture" && !src ? "" : `<div class="v-wgen-go"><div class="v-talk${g.phase === "listening" ? " rec" : ""}"><i></i><span data-hold>${g.phase === "listening" ? L("松开填进去", "Release") : L("按住说", "Hold to say")}</span>${(g.mode === "picture" ? src : g.prompt) ? `<button class="tolive" data-wg-draw>${ic("spark")}${L("画", "Draw")}</button>` : ""}</div></div>`}
    ${v2Foot()}${picker}</main>`;
}
function wgenStyleName() {
  const s = WGEN_STYLES.find(([id]) => id === state.wgen.style) || WGEN_STYLES[0];
  return L(s[1], s[2]);
}
// 以图改图不说话也行：就按画法照原图重画
function wgenSaid() {
  const g = state.wgen;
  return g.prompt || L(`照「${wgenSrcName()}」重画`, `Redraw “${wgenSrcName()}”`);
}
function wgenOpen(src, mode = src === -1 ? "words" : "picture") {
  Object.assign(state.wgen, { mode, src, prompt: "", phase: "idle", step: 0, picking: false, checking: false });
  if (state.screen !== "wgen") go("wgen"); else render();
}
function wgenListen() {
  cancel("wgen");
  state.wgen.phase = "listening";
  log("以文生图 / 以图改图：在听想要什么样的。");
  render();
}
function wgenHeard() {
  if (state.wgen.phase !== "listening") return;
  const g = state.wgen;
  g.prompt = g.src === -1 ? L("雪夜里一间小木屋，窗户亮着", "A cabin on a snowy night, one window lit")
    : g.src === "photo" ? L("把这张照片画成一幅水墨画", "Turn this photo into an ink painting")
    : L("换成秋天，叶子都黄了", "Make it autumn, leaves turned yellow");
  g.phase = "idle";
  log(`以文生图 / 以图改图：听到「${g.prompt}」。`);
  render();
}
function wgenDraw() {
  const g = state.wgen;
  if (g.mode === "picture" ? g.src === -1 : !g.prompt) return;
  g.phase = "drawing";
  g.step = 0;
  const d = state.display;
  log(`以文生图 / 以图改图：valet.image.generate { prompt: "${g.prompt}", style: ${g.style}, ${g.src === -1 ? "" : g.src === "photo" ? "source: 刚拍的 JPEG, " : "source: 壁纸 PNG, "}target: ${d.w}×${d.h}, ${d.grays} 级灰 }`);
  render();
  later("wgen", 900, () => { g.step = 1; render();
    later("wgen", 2600, () => { g.step = 2; render();
      later("wgen", 900, () => { g.phase = "done"; g.made += 1; log("以文生图 / 以图改图：收到一张灰度 PNG，没存。"); render(); }); }); });
}
function wgenSave() {
  const g = state.wgen;
  // 名字就是说的那句（去掉句末标点），网格里放不下自己省略
  const name = wgenSaid().replace(/[，,。.！!\s]+$/, "") || L("新壁纸", "New");
  const slot = WALLS.findIndex(([n]) => n === "空");
  const item = [name, "", g.made];
  if (slot >= 0) WALLS[slot] = item; else WALLS.push(item);
  state.wallIndex = slot >= 0 ? slot : WALLS.length - 1;
  state.wallUse = "";
  log(`以文生图 / 以图改图：存成「${name}」，放进壁纸。`);
  // 存好直接看这一张：设为待机 / 关机都在那一页；返回回到壁纸网格
  while (stack.length && stack[stack.length - 1] !== "wallpaper") stack.pop();
  if (!stack.length) stack.push("home", "wallpaper");
  state.screen = "wall";
  Object.assign(g, { phase: "idle", prompt: "", src: -1 });
  toast(L("存进壁纸了", "Saved to Wallpaper"));
}


// ── 2.0.91 短信应用（sms_thread_view.cc）
// 功能：会话列表、会话详情/收发、搜索（姓名/号码/内容）、新建短信、来电通知浮层
// Valet 适配：斜切 tab 筛选（全部/未读），会话行用 v-row 风格，头像用斜切色块，未读用实心方块角标
const V2_SMS_THREADS = [
  {name: "张明", number: "13812345678", last: "明天见，别忘了带那份材料", time: "10:48", unread: 2,
   messages: [{me: true, text: "明天开会几点？", time: "10:41"}, {me: false, text: "十点，老地方", time: "10:44"}, {me: false, text: "明天见，别忘了带那份材料", time: "10:48"}]},
  {name: "李欣", number: "13900000001", last: "好的，收到！", time: "昨天", unread: 0,
   messages: [{me: true, text: "文件收到了吗？", time: "昨天 14:02"}, {me: false, text: "好的，收到！", time: "昨天 14:05"}]},
  {name: "快递通知", number: "10000", last: "您的快递已派送至丰巢快递柜", time: "周一", unread: 0,
   messages: [{me: false, text: "您的快递已派送至丰巢快递柜", time: "周一 09:12"}]},
  {name: "王建国", number: "13600000002", last: "到了叫我", time: "周日", unread: 0,
   messages: [{me: false, text: "到了叫我", time: "周日 18:30"}]},
];

function smsThreadView() {
  const thread = V2_SMS_THREADS.find(t => t.number === state.smsThread);
  if (!thread) { state.smsThread = null; return smsList(); }
  thread.unread = 0;
  const msgs = thread.messages.map(m => `<div class="v-sms-msg ${m.me ? "me" : "them"}">
      <p>${esc(m.text)}</p><small>${esc(m.time)}</small></div>`).join("");
  const sub = thread.name ? thread.number : "";
  return `${bar()}<main class="v-page v-sms-thread">${v2Head(esc(thread.name || thread.number), sub, "", true)}
    <div class="v-pane v-sms-msgs">${msgs}</div>
    <form class="v-sms-bar" data-sms-form>
      <input type="text" data-sms-input placeholder="${L("短信", "Message")}" autocomplete="off">
      <button type="submit" class="v-sms-send">${L("发送", "Send")}</button>
    </form></main>`;
}

function smsList() {
  if (state.smsThread) return smsThreadView();
  const SMS_THREADS = V2_SMS_THREADS;
  if (state.smsCompose) {
    const to = state.smsDraftTo || "";
    const body = state.smsBody || "";
    return `${bar()}<main class="v-page v-sms-compose-page">${v2Head(L("新信息", "New message"), "", "", true)}
      <div class="v-pane v-sms-compose">
        <label class="v-fld v-sms-to"><span>${L("收件人", "To")}</span>
          <div class="v-sms-to-row"><input type="tel" data-sms-to placeholder="${L("手机号码", "Phone number")}" value="${esc(to)}"><button type="button" class="v-line sm" data-sms-pick>${L("通讯录", "Contacts")}</button></div>
        </label>
        <label class="v-fld v-sms-msg"><span>${L("内容", "Message")}<em data-sms-count>${body.length} / 70</em></span>
          <textarea data-sms-body maxlength="70" placeholder="${L("输入短信内容", "Type a message")}">${esc(body)}</textarea>
        </label>
      </div>
      <div class="v-sms-compose-foot">${v2Slant([["data-sms-compose-close", L("取消", "Cancel")], ["data-sms-send", L("发送", "Send")]], 1)}</div>
    </main>`;
  }
  const tab = state.smsTab || "all";
  const q = state.smsQuery || "";
  const list = SMS_THREADS
    .filter(({name, number, last, unread}) =>
      (tab === "unread" ? unread > 0 : true) &&
      (!q || name.includes(q) || number.includes(q) || last.includes(q)));
  // 会话行：名字/摘要 + 右侧时间+未读方块（不放首字头像，黑块占地方又看不出是谁）
  const rows = list.map(({name, number, last, time, unread}) => {
    const badge = unread ? `<i class="v-sms-badge">${unread}</i>` : "";
    return `<button class="v-sms-row${unread ? " unread" : ""}" data-sms-thread="${esc(number)}">
      <span class="v-sms-body"><b>${esc(name)}</b><em>${esc(last)}</em></span>
      <span class="v-sms-meta">${badge}<small>${esc(time)}</small></span>
    </button>`;
  }).join("");
  const tabBar = v2Pick([["all", L("全部", "All")], ["unread", L("未读", "Unread")]], tab, "data-sms-tab");
  const unreadTotal = SMS_THREADS.filter(t => t.unread).length;
  const headRight = `${unreadTotal ? `<span class="v-sms-count">${unreadTotal}</span>` : ""}<button class="v-sms-add" data-sms-new>${L("＋ 新信息", "+ New")}</button>`;
  return `${bar()}<main class="v-page">${v2Head(L("短信", "SMS"), "", headRight)}
    ${tabBar}
    <div class="v-pane"><nav class="v-sms-list">${rows || `<p class="v-tip">${tab === "unread" ? L("没有未读短信", "No unread messages") : L("暂无短信", "No messages")}</p>`}</nav></div>
    <footer class="v-foot v-pfoot">
      <button data-back>${ic("back")}${v2BackName()}</button>
    </footer></main>`;
}

// ── 2.0.92 文件管理器（files_screen.cc）
// 功能：目录浏览、面包屑导航、多选、删除确认、重命名、移动、新建文件夹、搜索、排序
// Valet 适配：路径面包屑在副标题、文件夹/文件用斜切格（和应用页一致）、长按多选用斜切 checkbox
// 文件管理的演示数据按完整路径存（"" 是根目录），方便演示深目录。
const V2_FILES = {
  "": [
    {name: "阅读字体", type: "dir", modified: "12-15"},
    {name: "壁纸", type: "dir", modified: "12-10"},
    {name: "阅读计时.elf", type: "file", size: "128 KB", modified: "12-01"},
    {name: "extended-fonts.fontpack", type: "file", size: "12.4 MB", modified: "11-20"},
  ],
  "阅读字体": [
    {name: "MiSans-Regular.ttf", type: "file", size: "4.2 MB", modified: "12-15"},
    {name: "MiSans-Bold.ttf", type: "file", size: "4.1 MB", modified: "12-15"},
  ],
  "壁纸": [
    {name: "旅行", type: "dir", modified: "12-10"},
    {name: "山水.png", type: "file", size: "1.1 MB", modified: "12-10"},
    {name: "水墨.png", type: "file", size: "0.9 MB", modified: "12-08"},
  ],
  "壁纸/旅行": [
    {name: "2024", type: "dir", modified: "12-10"},
    {name: "西湖.png", type: "file", size: "1.3 MB", modified: "12-09"},
  ],
  "壁纸/旅行/2024": [
    {name: "西湖冬雪.png", type: "file", size: "1.2 MB", modified: "12-09"},
    {name: "灵隐.png", type: "file", size: "0.8 MB", modified: "12-07"},
  ],
};

// 面包屑：和固件 screen_breadcrumb.cc 一样，放不下时保留根目录和当前目录，中间的从旧的开始折成 …。
// 宽度按字估（中文 9px、其余 5px，分隔符 12px），页头里「文件管理」右边大约 124px。
function v2FilesCrumb(path) {
  const all = ["metalio", "e-ink", ...path];
  const w = (t) => Array.from(t).reduce((n, c) => n + (c.charCodeAt(0) > 0x2e7f ? 9 : 5), 0);
  const sep = 12, avail = 124;
  const total = (list) => list.reduce((n, t) => n + w(t), 0) + sep * (list.length - 1);
  // 片段下标 → 要跳到的目录深度（path 的前几段）；根目录的 metalio / e-ink 都算 0
  const depthOf = (i) => (i <= 1 ? 0 : i - 1);
  const seg = (i, text) => `<button class="v-crumb" data-files-jump="${depthOf(i)}">${esc(text)}</button>`;
  const sep_html = `<i> / </i>`;
  if (total(all) > avail && all.length > 2) {
    // 根目录 + … + 尽可能多的末尾目录（当前目录一定在）
    let keepStart = all.length - 1;
    for (let i = all.length - 2; i >= 1; --i) {
      if (total([all[0], "…", ...all.slice(i)]) > avail) break;
      keepStart = i;
    }
    // 折起来的目录：相同跳转深度的只留一项（metalio 和 e-ink 都是根目录）
    const hidden = [];
    for (let i = 1; i < keepStart; ++i) {
      const depth = depthOf(i);
      if (!hidden.some((h) => h.depth === depth)) hidden.push({name: depth === 0 ? "metalio / e-ink" : all[i], depth});
    }
    const parts = [seg(0, all[0]), `<button class="v-crumb v-crumb-more${hidden.length ? "" : " none"}" data-files-crumb-more>…</button>`];
    for (let i = keepStart; i < all.length; ++i) parts.push(seg(i, all[i]));
    return {html: parts.join(sep_html), hidden};
  }
  return {html: all.map((t, i) => seg(i, t)).join(sep_html), hidden: []};
}

function fileManager() {
  const path = state.filesPath || [];
  const curKey = path.join("/");
  const files = V2_FILES[curKey] || [];
  const {html: breadcrumb, hidden: crumbHidden} = v2FilesCrumb(path);
  // 行式列表：图标 + 完整文件名（省得截断）+ 大小/修改时间；文件夹右侧箭头进下一级
  const folderIcon = `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M3 8a2 2 0 0 1 2-2h3.17a2 2 0 0 1 1.42.59l1 1A2 2 0 0 0 11.99 8H19a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/></svg>`;
  const fileIcon = `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"/><polyline points="14 2 14 8 20 8"/></svg>`;
  const upRow = path.length
    ? `<button class="v-file-row" data-file-up><i class="v-file-ic">${ic("back")}</i><span class="v-file-copy"><b>${L("上一级", "Parent folder")}</b></span></button>`
    : "";
  const rows = files.map(({name, type, size, modified}) => `<button class="v-file-row" data-file="${esc(name)}">
      <i class="v-file-ic">${type === "dir" ? folderIcon : fileIcon}</i>
      <span class="v-file-copy"><b>${esc(name)}</b><em>${type === "dir" ? L("文件夹", "Folder") : `${size} · ${modified}`}</em></span>
      ${type === "dir" ? `<i class="v-file-go">${ic("go")}</i>` : ""}
    </button>`).join("");
  const body = rows || upRow ? `${upRow}${rows}` : `<p class="v-tip">${L("空文件夹", "Empty folder")}</p>`;
  const crumbSheet = state.filesCrumbMenu && crumbHidden.length
    ? `<div class="v-mask" data-files-crumb-close><div class="v-sheet"><p><b>${L("跳到上层目录", "Go to folder")}</b></p>
        <nav class="v-rows">${crumbHidden.map((h) => `<button class="v-row" data-files-jump="${h.depth}"><span><b>${esc(h.name)}</b></span></button>`).join("")}</nav></div></div>`
    : "";
  return `${bar()}<main class="v-page" style="position:relative">${v2Head(L("文件管理", "Files"), breadcrumb)}
    <div class="v-pane"><nav class="v-files-list">${body}</nav></div>
    <footer class="v-foot v-pfoot">
      <button data-back>${ic("back")}${v2BackName()}</button>
    </footer>${crumbSheet}</main>`;
}

// ── 整屏通话页（Valet 设计）：只有来电用。振铃时「拒接 | 接听」，接通后「拨号键盘 | 结束」。
// 黑底斜切头像块 + 大字姓名/号码 + 居中状态，底部斜切两格操作条（接听 / 结束是黑格）。
function v2CallPage() {
  const d = phoneDemo;
  const contact = d.contacts.find(({number}) => number === d.number);
  const name = contact ? esc(contact.name) : "";
  const number = d.number ? esc(phoneNumberText(d.number)) : L("未知号码", "Unknown number");
  const title = d.ringing ? L("来电", "Incoming call") : L("通话", "Call");
  const letters = ["", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", ""];
  const acts = d.ringing
    ? v2Slant([[`data-call="reject"`, L("拒接", "Decline")], [`data-call="answer"`, L("接听", "Answer")]], 1)
    : v2Slant([[`data-call="keypad"`, d.keypad ? L("收起键盘", "Hide keypad") : L("拨号键盘", "Keypad")], [`data-call="end"`, L("结束", "End")]], 1);
  const info = d.keypad
    ? `<div class="v-call-who compact"><b class="sim-call-name">${name || number}</b><p role="status" data-call-status>${phoneCallStatus()}</p></div>
       <div class="sim-call-pad v-call-pad"><output>${esc(d.dtmf)}</output><div class="sim-phone-keys">${[..."123456789*0#"].map((digit, i) => `<button data-call-dtmf="${digit}" aria-label="${digit}"><span>${digit}</span>${letters[i] ? `<small>${letters[i]}</small>` : ""}</button>`).join("")}</div></div>`
    : `<div class="v-call-who">
        <b class="sim-call-name">${name || number}</b>${name ? `<span class="sim-call-number">${number}</span>` : ""}
        <p class="v-call-state" role="status" data-call-status>${d.ringing ? L("正在响铃", "Ringing") : phoneCallStatus()}</p>
        ${d.ringing ? `<em class="v-call-hint">${L("按电源键拒接", "Power key declines")}</em>` : ""}</div>`;
  return `${bar()}<main class="v-page v-phone v-callpage${d.keypad ? " is-pad" : ""}">${v2Head(title)}
    ${info}
    <div class="v-call-acts">${acts}</div>
  </main>`;
}

// ── 应用商店
function v2Store() {
  const all = [["阅读计时", "1.0.2", "tool"], ["词典", "0.4.0", "reading"], ["天气", "1.2.1", "tool"]]
    .map(([name, ver, cat]) => [name, ver, state.storeInstalled.includes(name), cat]);
  const mine = state.storeTab === "mine";
  const list = all.filter(([, , on]) => !mine || on);
  const rows = list.map(([name, ver, on, cat]) => `<button class="v-row" data-app="${name}"><i class="v-appic">${name[0]}</i><span><b>${name}</b><em>${t(cat)} · ${state.storeUpdated[name] || ver}</em></span>${on ? `<i class="v-installed">${state.storeUpdates[name] ? L("可更新", "Update") : L("已装", "Installed")}</i>` : `<i class="v-line sm">${L("安装", "Install")}</i>`}</button>`).join("");
  const sheet = state.appName ? `<div class="v-mask"><div class="v-sheet"><p><b>${state.appName}</b></p><p class="v-tip">${L("假壳子不会真的下载。", "The sim does not download anything.")}</p>
      ${state.storeInstalled.includes(state.appName)
        ? `${storeInstalledButtons(state.appName)}<button class="v-line wide" data-app-remove>${L("卸载", "Uninstall")}</button>`
        : `<button class="v-block" data-app-install>${t("install")}</button>`}<button class="v-line wide" data-app-close>${t("close")}</button></div></div>` : "";
  return `${bar()}<main class="v-page" style="position:relative">${v2Head(names().store, L(`${all.length} 个`, `${all.length}`))}
    ${storeFeedbackHtml()}${v2Pick([["all", L("全部", "All")], ["mine", L("装好的", "Installed")]], mine ? "mine" : "all", "data-store-tab")}
    <div class="v-pane"><nav class="v-rows">${rows}</nav></div>${v2Foot("1 / 1")}${sheet}</main>`;
}


panel.addEventListener("input", (e) => {
  if (!isV2()) return;
  if (e.target.matches("[data-sms-to]")) state.smsDraftTo = e.target.value;
  if (e.target.matches("[data-sms-body]")) {
    state.smsBody = e.target.value;
    const count = panel.querySelector("[data-sms-count]");
    if (count) count.textContent = `${e.target.value.length} / 70`;
  }
});
panel.addEventListener("submit", (e) => {
  if (!isV2() || !e.target.matches("[data-sms-form]")) return;
  e.preventDefault();
  const input = e.target.querySelector("[data-sms-input]");
  const text = (input.value || "").trim();
  const thread = V2_SMS_THREADS.find(t => t.number === state.smsThread);
  if (!text || !thread) return;
  thread.messages.push({me: true, text, time: L("刚刚", "just now")});
  thread.last = text; thread.time = L("刚刚", "now");
  render();
});
panel.addEventListener("click", (e) => {
  if (!isV2() || blocked()) return;
  const hit = (sel) => e.target.closest(sel);
  let el;
  // 快捷面板：开着时只处理面板里的点按，点面板外收起
  if (state.quick) {
    if (hit("[data-quick-close]") || hit("[data-quick-open]")) { state.quick = false; return render(); }
    if ((el = hit("[data-quick]"))) {
      const k = el.dataset.quick;
      if (k === "link") {
        // 和设置页同一套：自动 → 4G → Wi-Fi → 自动
        state.linkMode = { auto: "4G", "4G": "wifi", wifi: "auto" }[state.linkMode];
        settleLink(L(`快捷面板：上网方式改成「${{ auto: "自动", "4G": "4G", wifi: "Wi-Fi" }[state.linkMode]}」`, "Quick panel"));
      } else if (k === "proxy") {
        if (!state.proxyAddr || (proxyPasswordOnly() && !state.proxySsPass)) { state.quick = false; return openSetting("proxy"); }
        const key = state.link === "wifi" ? "proxyWifi" : "proxyCell";
        state[key] = !state[key];
        toast(state[key] ? L("代理已开启", "Proxy on") : L("代理已关闭", "Proxy off"));
        log(`快捷面板：${state.link === "wifi" ? "连 Wi-Fi 时" : "用 4G 时"}${state[key] ? "走代理" : "直连"}（另一条网的开关不动）。`);
      }
      return render();
    }
    // 刷新模式 均衡 → 清晰 → 快速；全刷 10 → 15 → 20；白天 ↔ 黑夜。面板不收起
    if ((el = hit("[data-quick-screen]"))) {
      const k = el.dataset.quickScreen;
      if (k === "refresh") state.refresh = { balanced: "clear", clear: "fast", fast: "balanced" }[state.refresh];
      else if (k === "count") state.refreshCount = { 10: 15, 15: 20, 20: 10 }[Number(state.refreshCount)];
      else {
        state.night = state.night === "night" ? "day" : "night";
        if (state.night === "night") toast(L("黑夜模式建议搭配清晰模式使用，且可能加重残影", "Night mode works best with Clear refresh; more ghosting."));
      }
      log(`快捷面板：${{ refresh: "刷新模式", count: "全刷间隔", night: "显示模式" }[k]}换到下一档。`);
      return render();
    }
    // 一排左边的图标：前光关 / 开、静音 / 有声。关掉时记着原来的档位，打开时回到那一档。
    if ((el = hit("[data-level-off]"))) {
      if (el.dataset.levelOff === "bright") {
        const off = state.light === "off" || state.brightness === 0;
        if (off) { state.light = "both"; if (state.brightness === 0) state.brightness = state.brightnessBefore || 40; }
        else state.light = "off";
        log(off ? `快捷面板：前光打开，回到 ${state.brightness}。` : "快捷面板：前光关掉（档位记着）。");
      } else {
        if (state.volume === 0) state.volume = state.volumeBefore || 60;
        else { state.volumeBefore = state.volume; state.volume = 0; }
        log(state.volume ? `快捷面板：取消静音，回到 ${state.volume}。` : "快捷面板：静音（档位记着）。");
      }
      return render();
    }
    if (hit("[data-level]")) {
      el = hit("[data-level]");
      const [key, n] = el.dataset.level.split(":");
      const value = Number(n) * 10;
      if (key === "bright") {
        if (state.light === "off") state.brightness = value;   // 关着时点格子：直接开到那一档
        else state.brightness = state.brightness === value ? value - 10 : value;
        if (state.brightness > 0) state.brightnessBefore = state.brightness;
        state.light = state.brightness > 0 ? (state.light === "off" ? "both" : state.light) : "off";
      }
      else if (key === "warm") state.warmth = state.warmth === value ? value - 10 : value;
      else { state.volume = state.volume === value ? value - 10 : value; if (state.volume > 0) state.volumeBefore = state.volume; }
      return render();
    }
    if (hit(".q-panel")) return;
    state.quick = false; return render();
  }
  if (hit("[data-quick-open]")) { state.quick = true; log("点了状态栏（真机上是从顶上往下拉）：出快捷面板。"); return render(); }
  if ((el = hit("[data-use-assistant]"))) {
    const id = el.dataset.useAssistant;
    if (id === "__official__") {
      state.provider = officialProvider();
      state.pendingProvider = state.provider;
      log(`切换到${PROVIDERS[state.provider]}（官方订阅）。`);
    } else {
      state.provider = "agent";
      state.pendingProvider = "agent";
      useAssistant(id);
    }
    return render();
  }
  if ((el = hit("[data-detail-assistant]"))) {
    state.assistantDetail = el.dataset.detailAssistant;
    state.assistantUnpair = false;
    return render();
  }
  if ((el = hit("[data-remove-assistant]"))) {
    removeAssistant(el.dataset.removeAssistant);
    return render();
  }
  if ((el = hit("[data-assistant-action]"))) {
    const action = el.dataset.assistantAction;
    if (action === "rename") {
      SetupPage.reset();
      state.assistantDetail = null;
      state.assistantSetup = true;
      state.assistantRename = true;
      state.localService = state.link === "wifi";
      state.localServiceMode = "wifi";
      state.localServiceUrl = "http://192.168.1.86";
    }
    if (action === "start") state.assistantRename = false;
    if (action === "start") {
      SetupPage.reset();
      state.assistantDetail = null;
      state.assistantSetup = true;
      state.assistantAdvanced = false;
      state.localService = state.link === "wifi";
      state.localServiceMode = "wifi";
      state.localServiceUrl = "http://192.168.1.86";
    }
    if (action === "hotspot") {
      state.localService = true;
      state.localServiceMode = "ap";
      state.localServiceUrl = "http://192.168.4.1";
    }
    if (action === "cancel" || action === "finish") {
      SetupPage.reset();
      state.assistantRename = false;
      state.assistantSetup = false;
      state.assistantUnpair = false;
      state.localService = false;
    }
    if (action === "muse-pair" || action === "muse-add") {
      log(action === "muse-add" ? "打开 Muse 蓝牙配对添加（模拟）。" : "在 Muse 配置中触发蓝牙配对（模拟）。");
      toast(L("请在 Muse App 中配对", "Pair in the Muse App"));
    }
    if (action === "retry") state.setupPhase = SetupPage.isOpen() ? "opened" : "waiting";
    if (action === "confirm-unpair") state.assistantUnpair = true;
    if (action === "cancel-remove") state.assistantUnpair = false;
    if (action === "list") { state.assistantDetail = null; state.assistantUnpair = false; }
    if (action === "unpair") {
      state.paired = false;
      state.pair = "";
      state.assistantUnpair = false;
      state.pairStatus = "";
    }
    if (action === "advanced") state.assistantAdvanced = !state.assistantAdvanced;
    if (action === "preview") { SetupPage.open(); return render(); }
    return render();
  }
  if (hit("[data-back]")) return back();
  if ((el = hit("[data-xfer]"))) { state.xferView = el.dataset.xfer; return render(); }
  if ((el = hit("[data-store-tab]"))) { state.storeTab = el.dataset.storeTab; return render(); }
  if ((el = hit("[data-sms-tab]"))) { state.smsTab = el.dataset.smsTab; return render(); }
  if ((el = hit("[data-sms-thread]"))) { state.smsThread = el.dataset.smsThread; return render(); }
  if (hit("[data-sms-new]")) { state.smsCompose = true; state.smsDraftTo = ""; state.smsBody = ""; return render(); }
  if (hit("[data-sms-compose-close]")) { state.smsCompose = false; return render(); }
  if (hit("[data-sms-pick]")) { state.smsDraftTo = "13812345678"; return render(); }
  if (hit("[data-sms-send]")) {
    const to = (state.smsDraftTo || "").trim();
    const body = (state.smsBody || "").trim();
    if (!to || !body) { toast(L("填好收件人和内容再发送", "Add a number and a message first")); return render(); }
    let thread = V2_SMS_THREADS.find(t => t.number === to);
    if (!thread) { thread = {name: "", number: to, last: body, time: L("刚刚", "now"), unread: 0, messages: []}; V2_SMS_THREADS.unshift(thread); }
    thread.messages.push({me: true, text: body, time: L("刚刚", "just now")});
    thread.last = body; thread.time = L("刚刚", "now");
    state.smsCompose = false; state.smsDraftTo = ""; state.smsBody = ""; state.smsThread = to;
    return render();
  }
  if ((el = hit("[data-file]"))) {
    const name = el.dataset.file;
    const entry = (V2_FILES[(state.filesPath || []).join("/")] || []).find((f) => f.name === name);
    if (entry && entry.type === "dir") {
      state.filesPath = [...state.filesPath, name]; state.filesCrumbMenu = false; return render();
    }
    log(L(`文件：${name}（真机上可以打开或长按多选）`, `File: ${name} (open or long-press to select)`));
    return render();
  }
  if ((el = hit("[data-files-jump]"))) { state.filesPath = (state.filesPath || []).slice(0, Number(el.dataset.filesJump)); state.filesCrumbMenu = false; return render(); }
  if (hit("[data-files-crumb-more]")) { if (!hit(".none")) { state.filesCrumbMenu = true; return render(); } return; }
  if (hit("[data-files-crumb-close]") && !hit(".v-sheet")) { state.filesCrumbMenu = false; return render(); }
  if (hit("[data-file-up]")) { state.filesPath = state.filesPath.slice(0, -1); state.filesCrumbMenu = false; return render(); }
  if ((el = hit("[data-wgen]"))) return wgenOpen(-1, el.dataset.wgen);
  if ((el = hit("[data-wtab]"))) { state.wallTab = el.dataset.wtab; return render(); }
  if ((el = hit("[data-mk]"))) { state.mineKind = el.dataset.mk; return render(); }
  if (hit("[data-wpeek]")) { state.wallPeek = !state.wallPeek; return render(); }
  if ((el = hit("[data-wkind]"))) {
    const w = WALLS[state.wallIndex], to = el.dataset.wkind;
    w[4] = to === "reading" ? "reading" : "";
    // 用途跟着类型走：改成阅读背景就不再当待机 / 关机，反过来也一样
    if ((to === "reading" && w[1] && w[1] !== "reading") || (to === "wallpaper" && w[1] === "reading")) w[1] = "";
    state.mineKind = to;
    state.wallPeek = false;
    toast(to === "reading" ? L("改成阅读背景了", "Now a reading background") : L("改成壁纸了", "Now a wallpaper"));
    return;
  }
  if ((el = hit("[data-rbg]"))) {
    WALLS.forEach((w) => { if (w[1] === "reading") w[1] = ""; });
    if (el.dataset.rbg !== "none") WALLS[Number(el.dataset.rbg)][1] = "reading";
    log(`排版：阅读背景换成「${el.textContent}」。`);
    return render();
  }
  if ((el = hit("[data-cm-type]"))) { Object.assign(state.comm, { type: el.dataset.cmType, shown: 12, scroll: 0 }); return render(); }
  if (hit("[data-cm-pick]")) { state.comm.picking = true; return render(); }
  if ((el = hit("[data-cm-cat]"))) { Object.assign(state.comm, { cat: Number(el.dataset.cmCat), shown: 12, scroll: 0, picking: false }); return render(); }
  if ((el = hit("[data-cm-close]")) && e.target === el) { state.comm.picking = false; return render(); }
  if ((el = hit("[data-cw]"))) { state.comm.open = Number(el.dataset.cw); return go("cwall"); }
  if (hit("[data-cw-get]")) {
    const c = state.comm, x = commItems().find((it) => it.id === c.open);
    log(`社区：下载 ${x.title}（${state.display.w}×${state.display.h} 灰度 PNG）到 SD 卡壁纸目录。`);
    toast(L("下载中……", "Saving…"));
    later("cwget", 900, () => {
      c.got.push(x.id);
      const slot = WALLS.findIndex(([n]) => n === "空");
      const item = [x.title, "", 0, x.id, c.type === "reading" ? "reading" : ""];
      if (slot >= 0) WALLS[slot] = item; else WALLS.push(item);
      toast(L("存进我的壁纸了", "Saved to my wallpapers"));
    });
    return;
  }
  if ((el = hit("[data-cw-use]"))) {
    const w = WALLS.find((it) => it[3] === state.comm.open);
    if (w) { WALLS.forEach((it) => { if (it[1] === el.dataset.cwUse) it[1] = ""; }); w[1] = el.dataset.cwUse; }
    log(`社区：设为${el.textContent}。`);
    return render();
  }
  if ((el = hit("[data-wg-mode]"))) { Object.assign(state.wgen, { mode: el.dataset.wgMode, src: -1, prompt: "", picking: false }); return render(); }
  if (hit("[data-wredo]")) return wgenOpen(state.wallIndex);
  if ((el = hit("[data-wg-ex]"))) { state.wgen.prompt = L(...WGEN_EXAMPLES[Number(el.dataset.wgEx)]); return render(); }
  if ((el = hit("[data-wg-style]"))) { state.wgen.style = el.dataset.wgStyle; return render(); }
  if (hit("[data-wg-src-drop]")) { state.wgen.src = -1; return render(); }
  if ((el = hit("[data-wg-pick]"))) { Object.assign(state.wgen, { src: Number(el.dataset.wgPick), picking: false }); return render(); }
  if ((el = hit("[data-wg-pick-close]")) && (el.tagName === "BUTTON" || e.target === el)) { state.wgen.picking = false; return render(); }
  if ((el = hit("[data-wg-from]"))) {
    const to = el.dataset.wgFrom;
    if (to === "photo") { state.wgen.checking = true; log("以图改图：拍了一张（Camera::CaptureStillJpeg），放大给人看；只在内存里，不进壁纸。"); }
    if (to === "pick") state.wgen.picking = true;
    return render();
  }
  if (hit("[data-wg-use-photo]")) { Object.assign(state.wgen, { src: "photo", checking: false }); return render(); }
  if (hit("[data-wg-draw]")) return wgenDraw();
  if (hit("[data-wg-stop]")) { cancel("wgen"); state.wgen.phase = "idle"; log("以文生图 / 以图改图：不画了，告诉助理停下。"); return render(); }
  if (hit("[data-wg-save]")) return wgenSave();
  if (hit("[data-wg-again]")) return wgenDraw();
  if (hit("[data-wg-more]")) { Object.assign(state.wgen, { mode: "picture", src: "last", prompt: "", phase: "idle" }); return render(); }
  if (hit("[data-wg-settings]")) { stack.length = 0; stack.push("home"); state.screen = "settings"; return render(); }
  if (hit("[data-wadjust]")) { toast(L("左转 · 右转 · 镜像", "Rotate · mirror")); return; }
  if (hit("[data-wdel]")) { toast(L("假壳子不会真的删", "The sim does not delete")); return; }
  if (hit("[data-trefresh]")) { toast(L("已刷新", "Refreshed")); return; }
  if (hit("[data-crefresh]")) { toast(L("没有新东西", "Nothing new")); return; }
  if (hit("[data-task-cancel]") && !hit("[data-task-do]") && (!hit(".v-sheet") || hit("button[data-task-cancel]"))) { state.taskOpen = -1; return render(); }
  if ((el = hit("[data-setting]"))) return openSetting(el.dataset.setting);
  if (hit("[data-float-close]")) return void v2CloseFloat("点了 ✕");
  if (hit("[data-float-toggle]")) return v2ExpandFloat();
  if (hit("[data-float-expand]")) return v2ExpandFloat(true);
  if (hit("[data-float-tts]")) return v2ToggleTts();
  if (hit("[data-ask]")) return v2Ask();
  if (hit("[data-live]")) return state.float ? v2OpenFloat(true) : v2GoLive();
  if ((el = hit("[data-subject]"))) return v2SwitchSubject(el.dataset.subject);
  if ((el = hit("[data-homepage]"))) return void v2HomeGo(Number(el.dataset.homepage));
  if (hit("[data-app-install]")) {
    state.storeInstalled = [...state.storeInstalled, state.appName];
    toast(L(`装好了，放在全部应用最后`, `Installed. It is at the end of All apps`));
    state.appName = "";
    return render();
  }
  if (hit("[data-app-remove]")) {
    state.storeInstalled = state.storeInstalled.filter((name) => name !== state.appName);
    state.appName = "";
    return render();
  }
  if ((el = hit("[data-sug]"))) {
    v2.pending = Number(el.dataset.sug);
    startListening();
    return stopListeningAndSend();
  }
  if ((el = hit("[data-answer]"))) {
    const n = state.answerPage + Number(el.dataset.answer);
    if (n < 0 || n >= nowTalk().a.length) return;
    state.answerPage = n;
    flash();
    return render();
  }
  if (hit("[data-new]")) {
    const live = state.live;
    stopSession();
    Object.assign(nowTalk(), blankTalk());
    v2Load();
    if (live) startLive();
    log(onBook() ? `第 ${state.fromPage + 1} 页的注清掉了，重新问。` : "随口问重新开始。");
    return render();
  }
  if (hit("[data-interrupt]")) return interruptLive();
  if (hit("[data-quote]")) return state.aiBack === "reader" ? back() : go("reader");
  if (hit("[data-v2photo]")) {
    state.photo = true;
    log("拍好一张。下一句连照片一起发。");
    return render();
  }
  if (hit("[data-v2photo-remove]")) {
    state.photo = false;
    log("已移除照片。");
    return render();
  }
  if (hit("[data-fontfix]")) {
    state.sheet = true;
    state.sheetTab = "type";
    log("点了页脚的缺字提示：打开排版。");
    return render();
  }
  // 听书页
  if ((el = hit("[data-ab-on]"))) { state.audiobookOn = el.dataset.abOn === "on"; log(state.audiobookOn ? "听书：开始念这一页。" : "听书：停了。"); return render(); }
  if ((el = hit("[data-ab-level]"))) { const v = (state.audiobookLevel ?? 5) + (el.dataset.abLevel === "+" ? 1 : -1); state.audiobookLevel = Math.max(0, Math.min(15, v)); return render(); }
  if ((el = hit("[data-ab-timer2]"))) {
    const v = el.dataset.abTimer2;
    state.audiobookTimerCustom = v === "custom";
    state.audiobookTimer = v === "custom" ? 0 : Number(v);
    if (v === "custom") state.audiobookCustomMin = state.audiobookCustomMin || 45;
    return render();
  }
  if (hit("[data-ab-voices]")) { state.sheetTab = "voices"; return render(); }
  if ((el = hit("[data-ab-pick]"))) { state.audiobookVoice = el.dataset.abPick; state.sheetTab = "listen"; log(`音色：${state.audiobookVoice}。`); return render(); }
  if ((el = hit("[data-ab-try]"))) { log(`试听：${el.dataset.abTry}。`); return toast(L("试听一句（假壳子不出声）", "Preview (silent in the mock-up)")); }
  // 排版子页（固件 BuildSheetSettings）：「更多」方格进子页，返回回排版首页
  if ((el = hit("[data-type-page]"))) { state.typePage = el.dataset.typePage || null; return render(); }
  if (hit("[data-type-reset]")) {
    if (state.typePage !== "tap") {
      Object.assign(state, { margin: "standard", spacing: "standard", textAlign: "justify", inlineImages: true, footerMask: 49, footerLayout: "bottom", writing: "horizontal", turnStyle: "slide", shakeTurn: false, shakeLevel: 3 });
      state.rs = { ...state.rs, orient: "portrait", bg: 0, aa: false, aaStrength: 1, underline: 0, underlineOffset: 0, autoTurn: false, autoTurnSec: 10, paraGap: 56, letterGap: 0, lineGap: 6, margin: { top: 24, bottom: 16, left: 24, right: 24 }, indent: 2, textDir: "ltr" };
    }
    log(state.typePage === "tap" ? "触摸分区恢复默认。" : "排版恢复默认。");
    return render();
  }
  if (state.screen === "reader" && state.sheet && state.sheetTab === "type") {
    const r = state.rs;
    const pick = (sel, fn) => { const x = hit(sel); if (!x) return false; fn(x.getAttribute(sel.slice(1, -1))); render(); return true; };
    if (pick("[data-rs-orient]", (v) => { r.orient = v; })) return;
    if (pick("[data-rs-bg]", (v) => { r.bg = Number(v); })) return;
    if (pick("[data-rs-footbit]", (v) => { state.footerMask ^= Number(v); })) return;
    if (pick("[data-rs-footlayout]", (v) => { state.footerLayout = v; })) return;
    if (pick("[data-rs-align]", (v) => { state.textAlign = v; })) return;
    if (pick("[data-writing]", (v) => { state.writing = v; })) return;
    if (pick("[data-rs-dir]", (v) => { r.textDir = v; })) return;
    if (pick("[data-rs-aastr]", (v) => { r.aaStrength = Number(v); })) return;
    if (pick("[data-rs-side]", (v) => { r.marginSide = v; })) return;
    if (pick("[data-rs-indent]", (v) => { r.indent = Number(v); })) return;
    if (pick("[data-rs-underline]", (v) => { r.underline = Number(v); })) return;
    if (pick("[data-type-aa]", (v) => { r.aa = v === "on"; })) return;
    if (pick("[data-type-shake]", (v) => { state.shakeTurn = v === "on"; })) return;
    if (pick("[data-type-auto]", (v) => { r.autoTurn = v === "on"; })) return;
    if (pick("[data-rs-num]", (v) => {
      const [key, sign] = v.split(":");
      const [mn, mx, st] = RS_LIMITS[key];
      const clamp = (x) => Math.max(mn, Math.min(mx, x + (sign === "+" ? st : -st)));
      if (key === "margin") r.margin[r.marginSide] = clamp(r.margin[r.marginSide]);
      else if (key === "shakeLevel") state.shakeLevel = clamp(state.shakeLevel);
      else r[key] = clamp(r[key]);
    })) return;
  }
  if ((el = hit("[data-tool]"))) {
    const id = el.dataset.tool;
    if (id === "type" || id === "home") state.typePage = null;
    if (id === "ask") return v2Ask();
    if (id === "talk") return v2OpenFloat(true);
    state.sheetTab = id;
    log(id === "home" ? "回到工具首页。" : `打开${{ toc: "目录", marks: "书签", type: "排版", fonts: "字体", listen: "听书" }[id]}。`);
    return render();
  }
  if ((el = hit("[data-pager-auto]"))) { state.pagerAuto = el.dataset.pagerAuto === "on"; return render(); }
  // 恢复出厂（固件 settings_test_tab.cc）：先问一句，确定才清；模拟器里只提示，不真清
  if (hit("[data-factory-reset]")) {
    if (confirm(L("恢复出厂设置并重启？", "Restore factory settings and restart?"))) toast(L("正在恢复设置…（假壳子不真清）", "Restoring settings… (not in the mock-up)"));
    return;
  }
  if (hit("[data-fake]")) return toast(L("假壳子里这一步不做", "Not done in the mock-up"));
  // 代理页。设备上地址和账号用屏幕键盘输入（账号、密码各一个框）；这里点一下填上示例，再点一下清空。
  if ((el = hit("[data-proxy-wifi]")) || (el = hit("[data-proxy-cell]"))) {
    const wifi = "proxyWifi" in el.dataset;
    const on = (wifi ? el.dataset.proxyWifi : el.dataset.proxyCell) === "on";
    if (on && !state.proxyAddr) return toast(L("先填代理的地址", "Enter the proxy address first"));
    if (on && proxyPasswordOnly() && !state.proxySsPass) return toast(state.proxyKind === "ss" ? L("先填 SS 的密码", "Enter the SS password first") : L("先填 Trojan 的密码", "Enter the Trojan password first"));
    state[wifi ? "proxyWifi" : "proxyCell"] = on;
    state.proxyTest = "";
    return render();
  }
  if ((el = hit("[data-proxy-choose]"))) {
    const v = el.dataset.proxyChoose;
    if (state.proxyPicker === "proto") state.proxyKind = state.proxyMore = v; else state.proxyMethod = v;
    state.proxyPicker = false; state.proxyTest = ""; return render();
  }
  if ((el = hit("[data-proxy-pick]"))) { state.proxyPicker = el.dataset.proxyPick; return render(); }
  // 点「关闭」或点面板外面（遮罩本身）都关掉列表。
  if (hit("[data-pick-close]") || e.target.matches("[data-pick-mask]")) { state.proxyPicker = false; return render(); }
  if (hit(".v-pick")) return;
  // 「更多协议」回到上次用的那种（没用过时是 SS）；具体哪种在「协议」那一行里换。
  if ((el = hit("[data-proxy-kind]"))) { const k = el.dataset.proxyKind; state.proxyKind = k === "more" ? state.proxyMore : k; state.proxyTest = ""; return render(); }
  if (hit("[data-wifi-asleep]")) {
    state.wifiAsleep = !state.wifiAsleep;
    log(state.wifiAsleep ? "假的：30 秒没用网，Wi-Fi 省电睡下。状态栏扇形变灰，下拉栏写「休眠中」；一用网会自己连上。" : "假的：用了一下网，Wi-Fi 醒来连上。");
    return render();
  }
  if (hit("[data-wifi-near]")) {
    state.wifiAsleep = false;
    state.wifiNearby = !state.wifiNearby;
    if (state.linkMode !== "auto") {
      log(state.wifiNearby ? "假的：回到有存过的 Wi-Fi 的地方。没选「自动」，不换。" : "假的：出门了。没选「自动」，不换。");
      return render();
    }
    settleLink(state.wifiNearby ? "空闲时扫到存过的 Wi-Fi（Metalio-Home）" : "Wi-Fi 连不上了");
    return render();
  }
  if ((el = hit("[data-proxy-cert]"))) { state.proxyInsecure = el.dataset.proxyCert === "skip"; state.proxyTest = ""; return render(); }
  if (hit("[data-proxy-sni]")) {
    state.proxySni = state.proxySni ? "" : "cdn.example.com";
    state.proxyTest = "";
    log(state.proxySni ? "假的：当作在键盘上输入了 Trojan 的服务器名（SNI）。" : "假的：清空了服务器名，TLS 里用地址。");
    return render();
  }
  if (hit("[data-proxy-addr]")) {
    state.proxyAddr = state.proxyAddr ? "" : "192.168.1.20:7890";
    if (!state.proxyAddr) state.proxyWifi = state.proxyCell = false;
    state.proxyTest = "";
    log(state.proxyAddr ? "假的：当作在键盘上输入了代理地址。" : "假的：清空了代理地址，两个开关跟着关掉。");
    return render();
  }
  if (hit("[data-proxy-user]") && proxyPasswordOnly()) {
    state.proxySsPass = !state.proxySsPass;
    state.proxyTest = "";
    const name = state.proxyKind === "ss" ? "SS" : "Trojan";
    log(state.proxySsPass ? `假的：当作在密码框里输入了 ${name} 的密码（只有一个框，没有账号）。` : `假的：清空了 ${name} 的密码。`);
    return render();
  }
  if (hit("[data-proxy-user]")) {
    state.proxyUser = state.proxyUser ? "" : "valet";
    state.proxyTest = "";
    log(state.proxyUser ? "假的：当作在两个框里输入了账号和密码。" : "假的：清空了账号和密码。");
    return render();
  }
  if (hit("[data-proxy-test]")) {
    if (!state.proxyAddr) return toast(L("先填代理的地址", "Enter the proxy address first"));
    state.proxyTest = state.link === "4G"
      ? L("连不上代理。看看地址和端口对不对，代理有没有允许别的设备来连。", "Cannot reach the proxy. Check the address and port, and that it accepts other devices.")
      : L("通了：经代理连到 GitHub 用了 1.1 秒。", "Works: reached GitHub through the proxy in 1.1 s.");
    return render();
  }
  if (hit("[data-fontpack-dl]")) {
    if (state.fontpackBusy || state.fontpack) return;
    state.fontpackBusy = true;
    state.fontpackPct = 12;
    log("开始通过 Wi-Fi 下载扩展字库（模拟）。");
    render();
    later("fontpack-dl-1", 700, () => { state.fontpackPct = 58; render(); });
    later("fontpack-dl-2", 1400, () => { state.fontpackPct = 100; state.fontpackBusy = false; state.fontpack = true; log("扩展字库下载并安装完成（模拟）。"); render(); });
    return;
  }
  if (hit("[data-fontpack]")) {
    state.fontpackBusy = false;
    state.fontpack = !state.fontpack;
    log(state.fontpack ? "假的：当作扩展字库已经在 SD 卡上。正文里的方框换成了字。" : "假的：当作没装扩展字库。");
    return render();
  }
  if ((el = hit("[data-v2-align]"))) { state.textAlign = el.dataset.v2Align; return render(); }
  if ((el = hit("[data-v2-img]"))) { state.inlineImages = el.dataset.v2Img === "on"; return render(); }
  if ((el = hit("[data-v2-flayout]"))) { state.footerLayout = el.dataset.v2Flayout; return render(); }
  if ((el = hit("[data-v2-standby-off]"))) { state.standbyOff = Number(el.dataset.v2StandbyOff); return render(); }
  if ((el = hit("[data-v2-gestures]"))) { state.gestures = el.dataset.v2Gestures === "on"; return render(); }
  if ((el = hit("[data-v2-sysfont]"))) {
    state.systemFont = el.dataset.v2Sysfont === "__default__" ? "" : el.dataset.v2Sysfont;
    toast(L("字体已应用", "Font applied"));
    return render();
  }
  if ((el = hit("[data-v2-keyedit]"))) {
    state.keyEdit = el.dataset.v2Keyedit;
    state.keyEditLong = false;
    return openSetting("keyedit");
  }
  if ((el = hit("[data-v2-keypress]"))) {
    state.keyEditLong = el.dataset.v2Keypress === "long";
    return render();
  }
  if ((el = hit("[data-v2-keyact]"))) {
    const key = state.keyEdit || "boot", long = Boolean(state.keyEditLong), a = Number(el.dataset.v2Keyact);
    const res = keyToggle(key, long, a, false);
    if (!res.ok) toast(res.msg);
    else if (res.conflict) { keyToggle(key, long, a, true); }
    return render();
  }
  if (hit("[data-v2-keyreset]")) {
    keyReset();
    toast(L("已恢复默认", "Defaults restored"));
    return render();
  }
  if ((el = hit("[data-level]"))) {
    const [key, n] = el.dataset.level.split(":");
    const value = Number(n) * 10;
    if (key === "bright") {
      // 关着时点格子：直接开到那一档（和下拉栏、真机一致）
      if (state.light === "off") state.brightness = value;
      else state.brightness = state.brightness === value ? value - 10 : value;
      if (state.brightness > 0 && state.light === "off") state.light = "both";
    } else {
      state.volume = state.volume === value ? value - 10 : value;
    }
    return render();
  }
  if ((el = hit("[data-gwkind]"))) {
    state.gatewayKind = el.dataset.gwkind;
    state.pairStatus = "";
    return render();
  }
  if (hit("[data-pair-check]")) {
    state.pairStatus = agentReady()
      ? L(`假的：${state.gatewayKind} 应答了，配对码对得上。`, "Fake: gateway answered, code accepted.")
      : L("地址要以 ws:// 或 wss:// 开头，配对码不能空。", "Address must start with ws:// or wss://.");
    log(`测试连接：${state.pairStatus}`);
    return render();
  }
  if ((el = hit("[data-hapt]"))) {
    state.haptic = el.dataset.hapt === "off" ? "off" : "on";
    if (state.haptic === "on") state.hapticLevel = el.dataset.hapt;
    return render();
  }
});

// 快捷面板里长按开关进对应设置（模拟界面里用右键代替长按）
panel.addEventListener("contextmenu", (e) => {
  const tile = isV2() && state.quick && e.target.closest("[data-quick]");
  if (!tile) return;
  e.preventDefault();
  state.quick = false;
  const target = { link: "net", proxy: "proxy" }[tile.dataset.quick];
  log(`长按快捷面板的开关：进设置 → ${target}。`);
  openSetting(target);
});


// ── 选字：长按正文选中一个词（词表里最长的那个；没有就是这个字），可以换成整句。
// 选中后底下出卡片，几个现成的问题直接问 AI：查字典（读音、意思）、解读（结合上下文），或者自己问。
// 都走自己的助理，正文这一页一起带上；设备上不放词典。划线和笔记以后再做。
// 下面这些词：模拟界面里分词用，也是「查字典」的假回答。
const DICT = {
  "大势": ["dà shì", "名", ["事情发展的总的趋势；局势。", "「天下大势」：整个天下分合的走向。"]],
  "分久必合": ["fēn jiǔ bì hé", "成语", ["分裂久了必定会统一。常和「合久必分」连用。"]],
  "合久必分": ["hé jiǔ bì fēn", "成语", ["统一久了又会分裂。"]],
  "周末": ["zhōu mò", "名", ["① 一个星期的末尾。", "② 周朝末年（这里是这个意思）。"]],
  "七国": ["qī guó", "名", ["战国时的七个大国：齐、楚、燕、韩、赵、魏、秦。"]],
  "分争": ["fēn zhēng", "动", ["分裂开来互相争斗。"]],
  "起义": ["qǐ yì", "动", ["为反抗统治而发动武装斗争。"]],
  "一统": ["yī tǒng", "动", ["统一（全国）。"]],
  "中兴": ["zhōng xīng", "动", ["衰落以后重新兴盛。「光武中兴」指刘秀重建汉朝。"]],
  "献帝": ["xiàn dì", "名", ["汉献帝刘协，东汉最后一个皇帝。"]],
  "望日": ["wàng rì", "名", ["农历每月十五。"]],
  "骤起": ["zhòu qǐ", "动", ["突然刮起、突然发生。"]],
  "蟠": ["pán", "动", ["盘曲；环绕。"]],
  "须臾": ["xū yú", "名", ["极短的时间；片刻。"]],
  "冰雹": ["bīng báo", "名", ["夏天随雷雨落下的冰块。"]],
  "泛溢": ["fàn yì", "动", ["（水）漫出来。"]],
  "雌鸡化雄": ["cí jī huà xióng", "成语", ["母鸡变成公鸡。古人看作阴阳颠倒的凶兆。"]],
  "朔": ["shuò", "名", ["农历每月初一。"]],
  "玉堂": ["yù táng", "名", ["宫殿的美称。"]],
  "崩裂": ["bēng liè", "动", ["（山石等）塌下来裂开。"]],
};
const SEL_STOP = /[，。、；：！？「」『』（）]/;
const SEL_END = /[。！？；]/;
v2.sel = null;     // {page, para, start, end, at, mode: "word"|"sentence"|"free"}（free = 手指拖出来的范围）
v2.drag = null;    // 正在拖：{para, a, b, which: "grow"|"s"|"e"}
v2.quote = null;   // 问 AI 时带上的那个词或句子：{text, mode, sentence, page, para, start, end}；悬窗开着时正文里还反显着

function v2ReadBody() {
  const on1 = v2.sel || (state.float && v2.quote);
  const sel = on1 && on1.page === state.page ? on1 : null;
  return pages[state.page].map((text, pi) => {
    let html = "";
    [...text].forEach((ch, ci) => {
      const on = sel && sel.para === pi && ci >= sel.start && ci < sel.end;
      // 长按后手指还按着、正在往外扩时不画把手（和设备一样），免得把手挡住旁边的字
      const hdl = v2.sel === sel && sel && sel.para === pi && !(v2.drag && v2.drag.which === "grow");   // 只有正在选的时候带两个把手，问的时候只反显
      // 把手放在两头那个字里面（绝对定位），不占位置，不让这一段重新排行
      const h = hdl ? (ci === sel.start ? `<i class="v-hdl s" data-hdl="s"></i>` : "") + (ci === sel.end - 1 ? `<i class="v-hdl e" data-hdl="e"></i>` : "") : "";
      html += `<span data-ch="${pi}:${ci}"${on ? ' class="sel"' : ""}>${glyphs(ch)}${h}</span>`;
    });
    return `<p>${html}</p>`;
  }).join("");
}
// 长按选中的范围：和设备一样，中文只选按到的那一个字，英文选整个单词。要选词就接着滑或拖把手。
// （设备上没有词表；以后 SD 卡上有了词表，两边再一起改成选整个词。DICT 只用来给假回答。）
function v2WordAt(text, i) {
  const word = (c) => /[A-Za-z0-9'\u00C0-\u024F]/.test(c || "");
  if (!word(text[i])) return [i, i + 1];
  let a = i, b = i + 1;
  while (a > 0 && word(text[a - 1])) a--;
  while (b < text.length && word(text[b])) b++;
  return [a, b];
}
function v2SentenceAt(text, i) {
  let a = i, b = i;
  while (a > 0 && !SEL_END.test(text[a - 1])) a--;
  while (b < text.length && !SEL_END.test(text[b])) b++;
  return [a, Math.min(text.length, b + 1)];
}
function v2SelText() {
  const sel = v2.sel;
  return [...pages[sel.page][sel.para]].slice(sel.start, sel.end).join("");
}
function v2SelectAt(ref) {
  const [pi, ci] = ref.split(":").map(Number);
  const text = [...pages[state.page][pi]].join("");
  if (SEL_STOP.test(text[ci])) return;
  if (state.float) v2CloseFloat("长按正文换一处问");   // 悬窗开着：先收起，再选这一处
  const [start, end] = v2WordAt(text, ci);
  v2.drag = null;   // 新的一次选择：上一次没收到的松手不留着
  v2.sel = { page: state.page, para: pi, start, end, at: ci, mode: "word" };
  state.sheet = false;
  log(`长按「${text[ci]}」：选中「${v2SelText()}」。`);
  render();
}
// 卡片里的现成问题：[按钮上的字, 一句说明, 问的那句]。整句不查字典。
// 拖出来的范围：四个字以内当词（能查字典），再长当一句来解读
function v2SelKind(text, mode) {
  return mode === "word" || (mode === "free" && [...text].length <= 4) ? "word" : "sentence";
}
// 卡片上面那几行：预设好的问题，点一下就问，不用自己说。固定句式（和设备一样）：卡片一出来就有，不用联网、不花用量。
// 以后可以加一个开关，让助理按上下文生成更贴切的问题。
function v2SelPresets(q) {
  if (q.mode === "sentence") return [
    [L("没看懂，解释一下这句", "Explain this sentence"), q.sentence.includes("汉朝")
      ? ["这一句把汉朝四百年一笔带过：高祖起兵，光武中兴，到献帝分成三国。", "交代完这个大背景，下面才开始讲具体的人和事。"]
      : ["这一句在交代背景：天下分久了会合，合久了会分。", "后面一百二十回，都照着这个走向写。"]],
    [L("这句在书里起什么作用？", "Why is it here?"), ["这是开篇的总纲，先把天下分合的大势摆出来。", "后面每一段兴亡，都是这个走向里的一环。"]],
    [L("讲讲这句的背景", "What's the background?"), ["东汉末年朝政腐败，天灾不断，黄巾起义后各地军阀割据。", "这就是三国故事开场时的局面。"]],
  ];
  const entry = DICT[q.text];
  const out = [[`「${q.text}」${L("在这里是什么意思？", " — what does it mean here?")}`,
    [`「${q.text}」在这里：${entry ? entry[2][0] : "照字面理解就行。"}`, `放回这句「${q.sentence}」里，是在交代时势。`]]];
  out.push([L("没看懂这句，解释一下", "Explain the sentence"), ["这一句在交代背景：天下分久了会合，合久了会分。", "后面一百二十回，都照着这个走向写。"]]);
  return out;
}
// 底下「查字典」问的那句和假回答（读音和词典意思一页，在这一句里取哪个意思一页）
function v2SelLook(q) {
  const entry = DICT[q.text];
  return [L("查字典", "Dictionary"), `「${q.text}」怎么读，是什么意思？`, entry
    ? [`${entry[0]}（${entry[1]}）：${entry[2][0]}`, entry[2][1] || "这一句里就是这个意思。"]
    : [`「${q.text}」是常用字词，照字面理解就行。`, "这一句里没有特别的用法。"]];
}
function v2SelQuote() {
  const sel = v2.sel, text = v2SelText();
  const para = [...pages[sel.page][sel.para]].join(""), [a, b] = v2SentenceAt(para, sel.at);
  return { text, mode: v2SelKind(text, sel.mode), sentence: para.slice(a, b), page: sel.page, para: sel.para, start: sel.start, end: sel.end };
}

// 选中后在选中的字旁边浮出一条小菜单（像手机上的复制粘贴条）：上面放得下就在上面，不然在下面，
// 不管选的是页首还是页尾都不挡字。拖把手的时候先收起，松手再出来。
function v2SelPop() {
  const sel = v2.sel, q = v2SelQuote(), word = q.mode === "word";
  const agent = bookProvider() !== "agent" || agentReady();
  // 上面：预设问题，一行一条；没连上自己的助理时换成一句说明和去连接
  const top = agent
    ? v2SelPresets(q).map(([text], i) => `<button data-sel-ask="${i}">${ic("quest")}<span>${glyphs(esc(text))}</span></button>`).join("")
    : `<p class="v-pop-tip">${glyphs(L("查字典、问 AI 要连上自己的助理。", "Needs your own assistant."))}</p><button data-setting="talk">${ic("go")}<span>${L("去连接", "Connect")}</span></button>`;
  // 下面一排：查字典 / 整句 / 问 AI。整句是开关：按下去斜切反白，再按回到原来那个词
  const tools = `<div class="v-pop-tools">
    <button data-sel-look ${agent && word ? "" : "disabled"}>${ic("book")}<span>${L("查字典", "Dictionary")}</span></button>
    <button data-sel-mode="${sel.mode === "sentence" ? "word" : "sentence"}" class="${sel.mode === "sentence" ? "on" : ""}">${ic("sentence")}<span>${L("整句", "Sentence")}</span></button>
    <button data-sel-own ${agent ? "" : "disabled"}>${ic("mic")}<span>${L("问 AI", "Ask AI")}</span></button>
    <i class="v-pop-cut" style="left:33.333%"></i><i class="v-pop-cut" style="left:66.667%"></i></div>`;
  return `<div class="v-selpop" data-selpop><div class="v-pop-qs">${top}</div>${tools}<i class="v-pop-arrow"></i></div>`;
}
// 菜单放在选中范围的上方或下方，横向对着选中的字，不出屏
function v2PlaceSelPop() {
  const pop = document.querySelector(".v-selpop"), read = document.querySelector(".v-read");
  const on = [...document.querySelectorAll(".read-body .sel")];
  if (!pop || !read || !on.length) return;
  const box = read.getBoundingClientRect(), scale = box.height / read.offsetHeight || 1;
  const rect = (el) => { const r = el.getBoundingClientRect(); return { l: (r.left - box.left) / scale, r: (r.right - box.left) / scale, t: (r.top - box.top) / scale, b: (r.bottom - box.top) / scale }; };
  const first = rect(on[0]), last = rect(on[on.length - 1]);
  const topLine = on.filter((el) => Math.abs(rect(el).t - first.t) < 2).map(rect);
  const botLine = on.filter((el) => Math.abs(rect(el).t - last.t) < 2).map(rect);
  const gap = 16;   // 让出把手的圆点
  const w = pop.offsetWidth, h = pop.offsetHeight, W = read.offsetWidth, headH = 30;
  const above = first.t - gap - h >= headH;
  const line = above ? topLine : botLine;
  const cx = (Math.min(...line.map((r) => r.l)) + Math.max(...line.map((r) => r.r))) / 2;
  const x = Math.max(8, Math.min(W - 8 - w, cx - w / 2));
  pop.style.left = `${x}px`;
  const H = read.offsetHeight;
  pop.style.top = `${Math.max(headH, Math.min(H - h - 8, above ? first.t - gap - h : last.b + gap))}px`;
  pop.classList.toggle("below", !above);
  pop.querySelector(".v-pop-arrow").style.left = `${Math.max(10, Math.min(w - 10, cx - x))}px`;
}
// 悬窗里带着选中的字：上面几条预设问题照样能点，选词时最后一条是查字典
function v2QuoteSugs(q) {
  const out = v2SelPresets(q).map(([text, answer]) => [text, text, answer]);
  if (q.mode === "word") out.push(v2SelLook(q));
  return out;
}

// 长按：设备上按住约半秒；模拟界面里按住或右键都行
let selTimer = null, selFired = false;
panel.addEventListener("pointerdown", (e) => {
  selFired = false;   // 只吞掉长按松手后紧跟的那一下点按
  // 拖把手：一头固定，另一头跟着手指（按离上圆点或下圆点更近来选哪一头，单字选区也不怕两个热区重叠）
  const hdl = isV2() && v2.sel && e.target.closest("[data-hdl]");
  if (hdl) {
    e.preventDefault();
    const sel = v2.sel;
    let which = hdl.dataset.hdl;
    const sh = panel.querySelector('.read-body [data-hdl="s"]');
    const eh = panel.querySelector('.read-body [data-hdl="e"]');
    if (sh && eh) {
      const sr = sh.getBoundingClientRect(), er = eh.getBoundingClientRect();
      const sx = (sr.left + sr.right) / 2, sy = sr.top + sr.height * 0.45;
      const ex = (er.left + er.right) / 2, ey = er.top + er.height * 0.55;
      const ds = (e.clientX - sx) ** 2 + (e.clientY - sy) ** 2;
      const de = (e.clientX - ex) ** 2 + (e.clientY - ey) ** 2;
      which = ds <= de ? "s" : "e";
    }
    v2.drag = { para: sel.para, a: sel.start, b: sel.end, which };
    try { panel.setPointerCapture(e.pointerId); } catch {}
    return render();
  }
  if (!isV2() || state.screen !== "reader" || state.sheet) return;
  const ch = e.target.closest(".read-body [data-ch]");
  if (!ch) return;
  clearTimeout(selTimer);
  const id = e.pointerId;
  selTimer = setTimeout(() => {
    selFired = true;
    v2SelectAt(ch.dataset.ch);
    if (!v2.sel) return;
    // 手指不抬起接着滑：从这个词往两边扩
    v2.drag = { para: v2.sel.para, a: v2.sel.start, b: v2.sel.end, which: "grow" };
    try { panel.setPointerCapture(id); } catch {}
    render();   // 手指还按着：只反显，菜单等松手
  }, 500);
});
// 手指下面是第几个字：同一段里取那个字；滑出这一段就停在段头或段尾
function v2CharAt(x, y, para) {
  const el = document.elementsFromPoint(x, y).find((e) => e.matches(".read-body [data-ch]"));   // 跳过把手
  if (el) {
    const [pi, ci] = el.dataset.ch.split(":").map(Number);
    if (pi === para) return ci;
    return pi < para ? 0 : [...pages[state.page][para]].length - 1;
  }
  const p = document.querySelectorAll(".read-body p")[para];
  if (!p) return null;
  const r = p.getBoundingClientRect();
  return y < r.top ? 0 : y > r.bottom ? [...pages[state.page][para]].length - 1 : null;
}
panel.addEventListener("pointermove", (e) => {
  const d = v2.drag, sel = v2.sel;
  if (!d || !sel) return;
  const ci = v2CharAt(e.clientX, e.clientY, d.para);
  if (ci === null) return;
  let start, end;
  if (d.which === "grow") [start, end] = [Math.min(d.a, ci), Math.max(d.b, ci + 1)];
  else if (d.which === "s") [start, end] = [Math.min(ci, d.b - 1), d.b];
  else [start, end] = [d.a, Math.max(ci + 1, d.a + 1)];
  if (start === sel.start && end === sel.end) return;
  [sel.start, sel.end] = [start, end];
  sel.mode = "free";
  render();
});
for (const type of ["pointerup", "pointercancel"]) panel.addEventListener(type, () => {
  if (!v2.drag) return;
  v2.drag = null;
  selFired = true;   // 松手后那一下点按不算「点正文收起」
  if (v2.sel) log(`选中「${v2SelText()}」。`);
  render();
});
for (const type of ["pointerup", "pointercancel", "pointermove"]) panel.addEventListener(type, (e) => {
  if (type === "pointermove" && !(e.movementX || e.movementY)) return;
  clearTimeout(selTimer);
});
panel.addEventListener("contextmenu", (e) => {
  const ch = isV2() && state.screen === "reader" && !state.sheet && e.target.closest(".read-body [data-ch]");
  if (!ch) return;
  e.preventDefault();
  clearTimeout(selTimer);
  v2SelectAt(ch.dataset.ch);   // 右键后面没有点按，不用吞
});
// 选字卡片的点按先在这里处理，不让正文的「点左右翻页、点中间出卡片」接着走
panel.addEventListener("click", (e) => {
  if (!isV2() || state.screen !== "reader") return;
  const stop = () => { e.stopPropagation(); e.preventDefault(); };
  if (selFired) { selFired = false; return stop(); }
  const hit = (q) => e.target.closest(q);
  let el;
  if (!v2.sel) return;
  const sel = v2.sel;
  if (hit(".read-body")) { stop(); v2.sel = null; log("点正文：收起选字卡片。"); return render(); }
  if (!hit(".v-selpop")) return;
  stop();
  if ((el = hit("[data-setting]"))) { v2.sel = null; return openSetting(el.dataset.setting); }
  if ((el = hit("[data-sel-mode]"))) {
    const text = [...pages[sel.page][sel.para]].join("");
    sel.mode = el.dataset.selMode;
    [sel.start, sel.end] = sel.mode === "sentence" ? v2SentenceAt(text, sel.at) : v2WordAt(text, sel.at);
    return render();
  }
  const ask = hit("[data-sel-ask]"), look = hit("[data-sel-look]");
  if (ask || look || hit("[data-sel-own]")) {
    v2.quote = v2SelQuote();
    v2.sel = null;
    v2OpenFloat(false);
    // 问 AI：停在悬窗等按住说话。这一页以前的问答照样留着，标题栏写着问的是哪几个字
    if (!ask && !look) return log(`问 AI「${v2.quote.text}」：悬窗等你按住说话。`);
    const pick = look ? v2QuoteSugs(v2.quote).length - 1 : Number(ask.dataset.selAsk);
    log(`${(look || ask).textContent.trim()}：「${v2.quote.text}」连同这一页发给助理。`);
    v2.pending = pick;
    startListening();
    return stopListeningAndSend();
  }
}, true);
