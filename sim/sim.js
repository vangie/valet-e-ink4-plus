const IS_OFFICIAL_COMPARISON = simRoot !== document;
const IS_PLAY = !IS_OFFICIAL_COMPARISON && document.body.classList.contains("is-play");
const IS_INLINE = document.body.hasAttribute("data-sim-inline");
// 把按键、屏幕和页面右侧的说明接起来。
const nowEl = simRoot.querySelector("#now");
const aboutEl = simRoot.querySelector("#about");
const jumpEl = simRoot.querySelector("#jump");
const keyLabels = simRoot.querySelectorAll("[data-key-label]");
const menuHoldLabel = simRoot.querySelector("[id$='menu-key-hold']");
const keyButtons = new Map(Array.from(simRoot.querySelectorAll(".shell [data-key]"), (el) => [el.dataset.key, el]));

function keyHelp() {
  const v = isV2();
  const askName = v ? "提问" : "百问";
  if (state.off) return [["电源", "短按开机"]];
  if (state.booting) return [["", "开机中"]];
  if (state.standby) return [["AI 唤醒", `长按：醒来直接进${askName}`], ["电源", "短按醒来；长按 3 秒关机"], ["其他键", "不响应"]];
  const s = state.screen;
  const live = s === "ai" && state.provider === "agent" && state.live;
  let ai = v ? "长按：从这一屏直接提问" : "不响应";
  if (s === "home" || s === "detail") ai = `长按进${askName}，不松手直接开始听`;
  if (s === "reader") ai = state.float
    ? (state.speaking ? "短按打断" : "短按收起悬窗") + (state.live ? "" : "；长按在悬窗里说话")
    : v ? `短按${state.sheet ? "收起" : "打开"}工具面板；长按在页面下方的悬窗里问这一页`
      : `短按${state.sheet ? "收起" : "弹出"}阅读卡片；长按带这一页进${askName}`;
  if (v && (s === "wallpaper" || s === "wall")) ai = s === "wall" ? "长按：以图改图，说怎么改这张" : "长按：以文生图，说想要什么样的壁纸";
  if (v && s === "wgen") ai = "按住说想要什么样的，松开填进去";
  if (s === "ai") ai = live ? "短按打断助手说话" : "按住说话，松开发送；短按停下回答";
  const vol = readingActive() ? "加 = 上一页，减 = 下一页，长按连翻" : "调音量，长按到最大或静音";
  let menu = "返回上一级；长按回首页";
  if (s === "home") menu = state.homePage ? "回到首页第一屏" : "已在首页";
  if (s === "reader") menu = state.float ? "收起悬窗" : state.sheet ? (v && state.sheetTab !== "home" ? "回到工具首页" : "收起面板") : "离开正文；长按回首页";
  if (s === "ai" && state.aiBack === "reader") menu = `回第 ${state.page + 1} 页${state.floatExpanded ? "的悬窗" : ""}；长按回首页`;
  let gray = "左键返回";
  if (s === "home") gray = v ? "在「今天」和「全部应用」之间翻" : "翻首页的两屏应用";
  if (s === "reader") gray = state.sheet ? (v ? "左键收起面板" : "左键收起卡片") : (state.float && state.floatExpanded) ? "翻回答；第一页再往前就收起悬窗" : state.float ? "照样翻书，悬窗跟着到那一页" : "翻页，长按连翻";
  if (s === "ai") gray = live ? "左键返回" : "翻回答；第一页再往前就返回";
  if (s === "settings") gray = "内容超出一屏时上下翻；到顶后再按左键返回";
  return [["AI 唤醒", ai], ["加 / 减音量", vol], ["电源", "短按待机；长按 3 秒关机"], ["菜单（橙点）", menu], ["两颗灰键", gray]];
}

function menuLabel() {
  if (state.screen === "home") return state.homePage ? L("回到首页", "Home") : "";
  if (state.screen === "reader") {
    if (state.float) return L("收起悬窗", "Close pop-up");
    if (!state.sheet) return L("退出阅读", "Exit book");
    if (isV2()) return state.sheetTab === "home" ? L("收起工具", "Close tools") : L("回到阅读工具", "Reading tools");
    if (state.sheetTab === 4 && state.readerSettingsPage && state.readerSettingsPage !== "home") return L("回到阅读设置", "Reading settings");
    return L("收起阅读卡片", "Close reading card");
  }
  if (state.screen === "ai" && stack[stack.length - 1] === "reader") return L("回到正文", "Back to book");
  return L("返回", "Back");
}

function chinLabels() {
  if (state.screen === "home" && isV2()) {
    return v2HomeKeys();
  }
  if (state.screen === "home") return state.homePage ? [L("回到今天", "Today"), ""] : ["", L("打开全部应用", "All apps")];
  if (state.screen === "reader") {
    if (state.float && state.floatExpanded && !state.live) {
      return [state.answerPage > 0 ? L("上页回答", "Prev. answer") : L("收起悬窗", "Close pop-up"), state.answerPage + 1 < nowTalk().a.length ? L("下页回答", "Next answer") : ""];
    }
    if (state.sheet) return [L("收起工具", "Close tools"), ""];
    return [isV2() || state.page > 0 ? L("上一页", "Prev. page") : L("返回", "Back"), state.page + 1 < pages.length ? L("下一页", "Next page") : ""];
  }
  if (state.screen === "ai" && state.answered && !state.live) {
    return [state.answerPage > 0 ? L("上页回答", "Prev. answer") : L("返回", "Back"), state.answerPage + 1 < answerFor().length ? L("下页回答", "Next answer") : ""];
  }
  if (state.screen === "settings") {
    const pane = settingsPaneEl();
    if (pane && pane.scrollHeight > pane.clientHeight + 8) {
      const previous = state.diagnostic || state.wifiTest ? L("返回", "Back") : pane.scrollTop > 0 ? L("向上翻", "Scroll up") : "";
      const next = pane.scrollHeight - pane.clientHeight - pane.scrollTop > 1 ? L("向下翻", "Scroll down") : "";
      return [previous, next];
    }
  }
  return [L("返回", "Back"), ""];
}

function currentKeyLabels() {
  if (state.booting) return {};
  if (state.off) return { power: L("开机", "Power on") };
  if (state.standby) return { ai: L("长按唤醒", "Hold to wake"), power: L("退出待机", "Wake") };

  let ai = L("长按提问", "Hold to ask");
  if (state.screen === "reader") {
    if (state.float && state.speaking) ai = L("打断播报", "Interrupt");
    else if (state.float) ai = state.live ? L("收起悬窗", "Close pop-up") : L("按住说话", "Hold to talk");
    else ai = state.sheet ? L("收起工具", "Close tools") : L("阅读工具", "Reading tools");
  }
  if (state.screen === "ai") ai = state.live ? L("打断播报", "Interrupt") : L("按住说话", "Hold to talk");
  if (state.screen === "wallpaper") ai = L("长按画壁纸", "Hold to draw");
  if (state.screen === "wall") ai = L("长按改壁纸", "Hold to edit");
  if (state.screen === "wgen") ai = state.wgen.phase === "drawing" ? "" : L("按住说话", "Hold to talk");

  const [prev, next] = chinLabels();
  return {
    ai, power: L("待机", "Standby"), menu: menuLabel(), prev, next,
    "vol-up": readingActive() ? (isV2() || state.page > 0 ? L("上一页", "Prev. page") : L("返回", "Back")) : L("加音量", "Volume up"),
    "vol-down": readingActive() ? (state.page + 1 < pages.length ? L("下一页", "Next page") : "") : L("减音量", "Volume down"),
  };
}

function renderKeyLabels() {
  if (!keyLabels.length) return;
  const labels = currentKeyLabels();
  if (menuHoldLabel) {
    const canHoldMenu = Boolean(labels.menu) && state.screen !== "home";
    menuHoldLabel.hidden = !canHoldMenu;
    menuHoldLabel.textContent = L("长按回首页", "Hold for home");
    const button = keyButtons.get("menu");
    if (canHoldMenu) button.setAttribute("aria-describedby", menuHoldLabel.id);
    else button.removeAttribute("aria-describedby");
  }
  for (const el of keyLabels) {
    const label = labels[el.dataset.keyLabel];
    const text = label || L("无操作", "No action");
    if (el.textContent !== text) el.textContent = text;
    el.parentElement.classList.toggle("is-unavailable", !label);
    const button = keyButtons.get(el.dataset.keyLabel);
    if (button && button.title !== text) button.title = text;
  }
}

if (IS_INLINE) panel.addEventListener("scroll", renderKeyLabels, { capture: true });

function screenHtml() {
  if (state.off) return `<img class="full" src="${SIM_IMAGES["bg_shutdown_zh.png"]}" alt="关机画面：按键说明" />`;
  if (state.booting) return `<div class="boot">Metalio</div>`;
  if (state.standby) return isV2() ? v2Standby() : standbyScreen();
  if (isV2()) return v2Screen() + (state.quick ? v2QuickPanel() : "");
  return { home, detail, reader, ai, settings, keyedit, wallpaper, wall, tasks, transfer, store, shelf, book, buddy, wifi, pager, phone, sms, files }[state.screen]();
}

let _applyingHash = false;
function syncRouteHash() {
  if (IS_INLINE || _applyingHash) return;
  const p = new URLSearchParams();
  if (state.design !== "v2") p.set("design", state.design);
  if (state.standby) p.set("standby", "1");
  else if (state.screen && state.screen !== "home") p.set("screen", state.screen);
  if (state.screen === "home" && state.homePage > 0) p.set("homePage", String(state.homePage));
  if (state.screen === "settings" && state.settingsScreen && state.settingsScreen !== "list") p.set("sub", state.settingsScreen);
  if (state.settingsScreen === "talk" && state.assistantDetail) p.set("detail", state.assistantDetail);
  if (state.settingsScreen === "talk" && state.assistantSetup) p.set("setup", "1");
  if (state.provider && state.provider !== "agent") p.set("provider", state.provider);
  if (state.provider === "agent" && state.activeAssistant) p.set("active", state.activeAssistant);
  if (state.screen === "ai" && state.live) p.set("live", "1");
  const next = p.toString() ? `#${p.toString()}` : "";
  if (location.hash !== next) history.replaceState(null, "", next || location.pathname + location.search);
}

function applyRouteHash() {
  if (!location.hash || location.hash.length < 2) return;
  _applyingHash = true;
  try {
    const p = new URLSearchParams(location.hash.slice(1));
    if (p.get("design") && !IS_PLAY) state.design = p.get("design") === "classic" ? "classic" : "v2";
    state.standby = p.get("standby") === "1";
    state.screen = p.get("screen") || "home";
    state.homePage = Number(p.get("homePage") || 0);
    if (p.get("sub")) state.settingsScreen = p.get("sub");
    state.assistantDetail = p.get("detail") || null;
    state.assistantSetup = p.get("setup") === "1";
    if (p.get("provider")) {
      state.provider = p.get("provider");
      state.pendingProvider = state.provider;
    }
    if (p.get("active")) state.activeAssistant = p.get("active");
    if (p.get("live") === "1") state.live = true;
  } finally {
    _applyingHash = false;
  }
}

function render() {
  syncRouteHash();
  let html = screenHtml();
  if (state.wifiPasswordSsid && !state.off && !state.standby) html += wifiPasswordHtml();
  if (state.toast && !state.off && !state.booting) html += `<div class="toast">${esc(state.toast)}</div>`;
  panel.lang = L("zh-CN", "en");
  panel.classList.toggle("v2", isV2());
  panel.classList.toggle("night", isV2() && state.night === "night");   // 黑夜模式：整屏反色，图片不反
  panel.innerHTML = html;
  // 官方设计：设置里换了系统字体，整个界面跟着换（正文用阅读字体，不受影响）。
  panel.style.fontFamily = !isV2() && state.systemFont ? systemFontFamily() : "";
  if (!isV2()) classicAfterRender();
  if (isV2() && state.float) v2SnapFloatSoon();
  if (isV2() && v2.sel && !v2.drag) v2PlaceSelPop();
  if (isV2() && state.screen === "wallpaper" && state.wallTab === "community") v2CommAfterRender();
  if (IS_INLINE) renderKeyLabels();
  if (nowEl) {
    const where = state.off ? "关机" : state.booting ? "开机中" : state.standby ? "待机" : names()[state.screen];
    nowEl.innerHTML = `<p>现在在「${where}」，按键是：</p><dl>${keyHelp()
      .map(([k, v]) => `<dt>${k}</dt><dd>${v}</dd>`).join("")}</dl>`;
  }
}

// 页头的页签：同一台假机器，两套界面。状态（读到哪一页、设置）是共用的。
const ABOUT = {
  v2: ["新设计 · Valet 随行", "斜切、黑白、整页翻，这些官方的画法没换。换的是助手在哪一层，以及设置怎么找。", [
    "首页永远是两块斜切。连上自己的助理是「提问」和「通话」，下面接着读和待办；没连上时没有通话，右边那块换成「接着读」，下面是今天的待办列表。别的应用在第二屏。",
    "「这一页 / 随口问」决定谈什么，提问和通话只是怎么说。每一页的问答各自留着。",
    "正文像一页纸书：页眉只写章节，页码在页脚正中。点屏幕中间打开工具面板（问这一页、目录、书签、排版），一次只露一项。问过的页右上角有「注」。",
    "问这一页不用切出去：问答在页面下方的悬窗里，书页不动，侧键照样翻书，悬窗跟着到那一页。回答长时点右上角展开图标原地拉满全屏看全部内容，再点缩回半屏，或点 ✕ 直接关掉回到当前页；左侧喇叭图标可切换回答朗读/静音并持续保持。",
    "设置按要做的事分六项，每一项直接写着现在的值。前光和音量在最上面。",
    "第 2 页的「蟠」当作机内字库没有的字（假数据），画成方框，页脚会提示。设置 → 阅读与字库里装上扩展字库就能显示。",
  ]],
  classic: [`官方设计 · ${UPSTREAM.prototypeVersion} 原型`, "参照官方 2.0.90 的公开源码。电话应用演示外置 SIM 拨号和来电，Valet 的助理语音通话在新设计里。", [
    "首页右侧灰键翻到第二屏，点「电话」可体验 4G 拨号、联系人和通话记录。右边「直接跳到 → 来电」模拟一个打进来的电话：整屏通话页，接听 / 拒接，电源键也能拒接。",
    "百问按住说话，回答分页。设置 → 对话里云服务只显示当前那一家，不能换。",
    "正文里短按 AI 唤醒键出阅读卡片，长按才进百问。卡片底部四个页签：目录、字体、书签、设置；设置里文字排版有对齐方式和页内插图，底栏信息可以上下分栏。",
    "设置首页分四组：连接、显示、使用偏好、系统。2.0.90 多了「来电」（铃声、震动）和「日期与时间」（自动校准、手动改、时区）。按键与手势里可以给七个键的短按、长按换功能；改过的键在这里真的按新功能走。",
    "书架顶上的搜索框搜全部书，弹出官方的拼音键盘。页头「输入法」可以单独看键盘的每个状态。",
  ]],
};
const JUMPS = [["home", "首页"], ["home-call", "有通话首页"], ["home-nocall", "无通话首页"], ["shelf", "书架"], ["reader", "正文"], ["ask", "提问"], ["call", "助理通话"], ["phone", "电话"], ["incoming", "来电"], ["sms", "短信"], ["files", "文件管理"], ["settings", "设置"], ["standby", "待机"], ["setup", "配置页"]];

function renderAbout() {
  if (IS_INLINE) return;
  document.querySelector("#upstream-status").textContent = `公开源码 ${UPSTREAM.sourceVersion} · 官方固件 ${UPSTREAM.releaseVersion} · 原型 ${UPSTREAM.prototypeVersion}（界面已按源码复核，底层硬件行为仍需实机验证）${UPSTREAM.awaitingSource.length ? `；${UPSTREAM.awaitingSource.join("、")} 只有固件包，等官方公开源码后再合入，这里没有画` : ""}`;
  const [title, lede, points] = ABOUT[state.design];
  aboutEl.innerHTML = `<h2>${title}</h2><p class="lede">${lede}</p><ul class="points">${points.map((p) => `<li>${p}</li>`).join("")}</ul>`;
  jumpEl.innerHTML = JUMPS.filter(([id]) => (id !== "setup" && id !== "call" && id !== "home-call" && id !== "home-nocall") || isV2()).map(([id, name]) => `<button data-jump="${id}">${id === "ask" && !isV2() ? "百问" : name}</button>`).join("");
  document.querySelectorAll("[data-design]").forEach((b) => {
    const on = b.dataset.design === state.design;
    b.classList.toggle("on", on);
    b.setAttribute("aria-selected", on);
  });
}

function setDesign(design) {
  if (design === state.design) return;
  if (state.screen === "ai") {
    if (isV2()) v2LeaveAi();
    stopSession();
  }
  state.design = design;
  state.homePage = 0;
  state.settingsScreen = "list";
  v2.direct = null;
  if (state.screen === "ai") enterAi(state.aiBack);
  log(`切到${isV2() ? "新设计" : "官方设计"}。读到第 ${state.page + 1} 页和各项设置都没动。`);
  renderAbout();
  flash();
  render();
}

function jumpTo(id) {
  state.off = false;
  state.booting = false;
  state.standby = false;
  cancel("boot");
  if (IS_INLINE) {
    if (state.assistantSetup || SetupPage.isOpen()) SetupPage.reset();
    state.assistantDetail = null;
    state.assistantSetup = false;
    state.assistantUnpair = false;
    state.assistantAdvanced = false;
    state.assistantRename = false;
  }
  goHome();
  if (id === "home-call" && isV2()) {
    state.provider = "agent";
    state.pendingProvider = "agent";
    log("切到有通话首页（自建助理）。");
    return render();
  }
  if (id === "home-nocall" && isV2()) {
    state.provider = "baiwen";
    state.pendingProvider = "baiwen";
    log("切到无通话首页（百问 / 无通话能力）。");
    return render();
  }
  if (id === "standby") {
    state.standby = true;
    return render();
  }
  if (id === "shelf") {
    state.libBook = null;
    state.libOpds = false;
    return go("shelf");
  }
  if (id === "reader") {
    if (isV2()) return go("reader");
    go("detail");
    return go("reader");
  }
  if (id === "reader-ask" && isV2()) {
    go("reader");
    return v2OpenFloat(false);
  }
  if (id === "wallpaper" && isV2()) return go("wallpaper");
  if (id === "phone") {
    if (isV2()) state.homePage = 1;
    return go("phone");
  }
  if (id === "incoming") return phoneIncomingDemo();
  if (id === "sms") { return go("sms"); }      // 2.0.91 短信应用
  if (id === "files") { return go("files"); }  // 2.0.92 文件管理
  if (id.startsWith("settings/") && isV2()) return openSetting(id.slice("settings/".length));
  if (id === "ask") return go("ai");
  if (id === "call") {
    if (isV2()) return v2GoLive();
    return go("ai"); // 官方设计的百问没有助理通话；蜂窝电话单独使用 phone。
  }
  if (id === "settings") go("settings");
  // 配置页：设备停在「添加助理」，在 Wi-Fi 上就走同一个 Wi-Fi，否则开临时热点；浏览器小窗直接打开
  if (id === "setup" && isV2()) {
    openSetting("talk");
    SetupPage.reset();
    const wifi = state.link === "wifi";
    Object.assign(state, { assistantDetail: null, assistantSetup: true, assistantAdvanced: false, assistantRename: false,
      localService: true, localServiceMode: wifi ? "wifi" : "ap", localServiceUrl: wifi ? "http://192.168.1.86" : "http://192.168.4.1" });
    log(`直接打开配置页（设备在「添加助理」，${wifi ? "同一个 Wi-Fi" : "临时热点"}）。`);
    SetupPage.open();
    return render();
  }
}

simRoot.querySelector(".design-tabs")?.addEventListener("click", (e) => {
  const b = e.target.closest("[data-design]");
  if (b) setDesign(b.dataset.design);
});
jumpEl?.addEventListener("click", (e) => {
  const b = e.target.closest("[data-jump]");
  if (b) jumpTo(b.dataset.jump);
});
nowEl?.addEventListener("click", (e) => {
  const s = e.target.closest("[data-side-shelf]");
  if (s) {
    state.shelfStyle = s.dataset.sideShelf;
    flash();
    return render();
  }
  const t = e.target.closest("[data-side-tpl]");
  if (t) {
    state.coverTpl = t.dataset.sideTpl;
    flash();
    return render();
  }
  const p = e.target.closest("[data-side-list]");
  if (p) {
    state.shelfView = "list";
    state.shelfListStyle = p.dataset.sideList;
    flash();
    return render();
  }
});
simRoot.querySelector("[data-reset]")?.addEventListener("click", () => {
  sessionStorage.setItem("design", state.design);
  history.replaceState(null, "", location.pathname + location.search);
  location.reload();
});
if (!IS_INLINE) {
  if (sessionStorage.getItem("design") === "classic" && !IS_PLAY) state.design = "classic";
  sessionStorage.removeItem("design");
}
if (IS_PLAY) state.design = "v2";
if (IS_OFFICIAL_COMPARISON) {
  state.design = "classic";
  state.provider = state.pendingProvider = "baiwen";
  state.lang = initialLanguage === "en" ? "en" : "zh";
}
const urlParams = new URLSearchParams(IS_OFFICIAL_COMPARISON ? "" : location.search);
if (!IS_INLINE && urlParams.get("embed") === "1") document.body.classList.add("is-embed");
if (urlParams.get("screen")) state.screen = urlParams.get("screen");
if (urlParams.get("view")) state.shelfView = urlParams.get("view");
if (urlParams.get("list")) state.shelfListStyle = urlParams.get("list");
if (urlParams.get("style")) state.shelfStyle = urlParams.get("style");
if (urlParams.get("prog")) state.shelfProg = urlParams.get("prog");
if (urlParams.get("tpl")) state.coverTpl = urlParams.get("tpl");
if (urlParams.get("recent")) state.recentCount = Number(urlParams.get("recent"));
if (urlParams.get("demo") === "pdf") {
  state.screen = "shelf";
  state.libs.push("custom", "gutenberg");
  state.libOpds = true;
  state.libOpdsBrowse = "search";
  state.libOpdsQuery = "pdf";
}
if (urlParams.get("demo") === "ime" && !IS_PLAY) {
  state.design = urlParams.get("design") === "v2" ? "v2" : "classic";
  later("ime-demo", 0, () => ImeViewer.open(urlParams.get("state") || "empty"));
}
if (!IS_INLINE) {
  applyRouteHash();
  window.addEventListener("hashchange", () => { applyRouteHash(); renderAbout(); render(); });
  window.addEventListener("message", (e) => {
    const msg = e.data;
    if (!msg || typeof msg !== "object") return;
    if (msg.type === "valet-sim-jump" && msg.jump) {
      jumpTo(msg.jump);
      renderAbout();
    } else if (msg.type === "valet-sim-hash" && typeof msg.hash === "string") {
      location.hash = msg.hash;
      applyRouteHash();
      renderAbout();
      render();
    }
  });
}
renderAbout();
render();

// 物理键：按下开始计时，到点算长按；没到点松手算短按。
// 官方设计里改过绑定的键走 upstream.js 的 bindingDispatch（按键自定义），没改的照旧。
const bound = (name, long, fallback) => () => (rejectCallKey(name, long) || (bindingCustom(name, long) ? bindingDispatch(name, long) : fallback()));
const boundUp = (name, fallback) => () => {
  if (bindingCustom(name, true) && state.listening) aiUp();
  fallback?.();
};
const KEYS = {
  ai: { click: bound("ai", false, aiClick), long: bound("ai", true, aiLong), up: aiUp },
  "vol-up": { click: bound("vol-up", false, () => volume(1)), long: bound("vol-up", true, () => volumeLong(1)), up: boundUp("vol-up", stopRepeat) },
  "vol-down": { click: bound("vol-down", false, () => volume(-1)), long: bound("vol-down", true, () => volumeLong(-1)), up: boundUp("vol-down", stopRepeat) },
  power: { click: bound("power", false, powerClick), long: bound("power", true, powerLong), ms: POWER_LONG_MS },
  menu: { click: bound("menu", false, menuClick), long: bound("menu", true, menuLong), up: boundUp("menu") },
  prev: { click: bound("prev", false, () => chin(-1)), long: bound("prev", true, () => chinLong(-1)), up: boundUp("prev", stopRepeat) },
  next: { click: bound("next", false, () => chin(1)), long: bound("next", true, () => chinLong(1)), up: boundUp("next", stopRepeat) },
};
const pressed = {};

function held(name) {
  return Boolean(pressed[name]);
}
function keyEl(name) {
  return keyButtons.get(name);
}
function press(name) {
  const k = KEYS[name];
  if (!k || pressed[name]) return;
  const p = { long: false };
  pressed[name] = p;
  keyEl(name)?.classList.add("down");
  p.timer = setTimeout(() => {
    p.long = true;
    k.long();
  }, k.ms || LONG_MS);
}
function release(name, cancelled = false) {
  const p = pressed[name];
  if (!p) return;
  delete pressed[name];
  clearTimeout(p.timer);
  keyEl(name)?.classList.remove("down");
  const k = KEYS[name];
  if (!p.long && !cancelled) k.click();
  k.up?.();
}

const shell = simRoot.querySelector(".shell");
let keyPointer = null;
let lastKeyRelease = null;
function finishKeyInput(e, cancelled = false) {
  if (!keyPointer) return;
  const { name } = keyPointer;
  keyPointer = null;
  // 只有真正执行过动作才去重。取消 / 丢失捕获后，浏览器的 click 仍可兜底。
  if (!cancelled || pressed[name]?.long) lastKeyRelease = { name, at: e.timeStamp };
  release(name, cancelled);
}

// 手机用原生 Touch Events；不依赖浏览器 / 内嵌预览的 pointer capture。
shell.addEventListener("touchstart", (e) => {
  const el = e.target.closest("[data-key]");
  if (!el || keyPointer || e.touches.length !== 1) return;
  e.preventDefault();
  lastKeyRelease = null;
  keyPointer = { id: e.changedTouches[0].identifier, name: el.dataset.key, touch: true };
  press(el.dataset.key);
}, { passive: false });
for (const type of ["touchend", "touchcancel"]) {
  document.addEventListener(type, (e) => {
    if (!keyPointer?.touch || !Array.from(e.changedTouches).some((t) => t.identifier === keyPointer.id)) return;
    if (e.cancelable) e.preventDefault();
    finishKeyInput(e, type === "touchcancel");
  }, { passive: false });
}
shell.addEventListener("pointerdown", (e) => {
  const el = e.target.closest("[data-key]");
  if (!el || (e.pointerType === "mouse" && e.button !== 0) || keyPointer) return;
  if (e.pointerType === "touch" && "TouchEvent" in window) return;
  e.preventDefault();
  if (IS_INLINE) el.focus({ preventScroll: true });
  lastKeyRelease = null;
  keyPointer = { id: e.pointerId, name: el.dataset.key };
  press(el.dataset.key);
  // 文档级 pointerup 也会收尾，捕获不可用时仍可正常点按。
  try { el.setPointerCapture?.(e.pointerId); } catch {}
});
for (const type of ["pointerup", "pointercancel"]) {
  document.addEventListener(type, (e) => {
    if (!keyPointer || keyPointer.touch || keyPointer.id !== e.pointerId) return;
    finishKeyInput(e, type === "pointercancel");
  });
}
// 键盘 / 辅助功能生成的 click 也能操作；触摸松手后的合成 click 不能再翻一次。
shell.addEventListener("click", (e) => {
  const el = e.target.closest("[data-key]");
  if (!el) return;
  e.preventDefault();
  const name = el.dataset.key;
  if (e.detail !== 0 && lastKeyRelease?.name === name && e.timeStamp - lastKeyRelease.at < 1000) return;
  if (keyPointer?.name === name) finishKeyInput(e);
  else KEYS[name]?.click();
});
window.addEventListener("blur", () => {
  keyPointer = null;
  Object.keys(pressed).forEach((name) => release(name, true));
});

function setSimulatorLanguage(language) {
  if (state.lang === language) return;
  state.lang = language;
  withoutScreenFlash(render);
}

if (!IS_OFFICIAL_COMPARISON) {
  window.ValetSimulator = {
    setLanguage: setSimulatorLanguage,
    jumpTo(id, { flash: showFlash = true } = {}) {
      if (showFlash) return jumpTo(id);
      return withoutScreenFlash(() => jumpTo(id));
    },
  };
}
