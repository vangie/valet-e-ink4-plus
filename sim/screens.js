// 每个界面一个函数，返回面板里的 HTML。真屏 684×1216，这里缩到 246×438。
// 文案和结构对齐官方固件 2.0.90（6ef40d7c），视觉按官方设计的风格画。
function names() {
  return {
    home: t("home"), phone: L("电话", "Phone"), sms: L("短信", "SMS"), files: L("文件管理", "Files"), detail: t("detail"), reader: t("reader"), ai: t("ai"),
    settings: t("settings"), wallpaper: t("wallpaper"), tasks: t("tasks"),
    transfer: t("transfer"), store: t("store"), shelf: t("shelf"), book: t("book"),
    wall: t("wall"), cwall: L("社区壁纸", "Community"), wgen: state.wgen.mode === "picture" ? L("以图改图", "Picture to picture") : L("以文生图", "Words to picture"), buddy: "workbuddy", wifi: t("wifi"), pager: t("pager"), keyedit: L("按键编辑", "Key editor"),
    ...(isV2() ? { ai: L("助手", "Assistant"), detail: L("阅读", "Reading") } : {}),
  };
}

function esc(text) {
  return String(text).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
}

// 状态栏
function netIcon() {
  if (state.link === "4G") return `<i class="sig" data-net><b></b><b></b><b></b><b></b></i>`;
  return `<i class="wifi" data-net></i>`;
}
function battIcon() {
  const n = state.charging ? 4 : state.battery <= 10 ? 0 : state.battery <= 30 ? 1 : state.battery <= 60 ? 2 : state.battery <= 85 ? 3 : 4;
  return `<i class="batt${state.charging ? " bolt" : ""}" data-fill="${n}"></i>`;
}
function bar(center = "10:48") {
  // 切朗读的提示临时换掉状态栏中间的时间（固件 ShowNotification，用户 2026-12-10）
  if (state.ttsTip && center) center = state.ttsTip;
  if (isV2()) return v2Bar(center);
  const mute = state.volume === 0 ? `<i class="mute"></i>` : "";
  return `<div class="bar">${netIcon()}<span class="c">${center}</span><span class="right">${mute}<span class="pct">${state.battery}%</span>${battIcon()}</span></div>`;
}

// 斜切首页应用格
function tiles() {
  return [
    ["detail", t("books"), "book"],
    ["wallpaper", t("walls"), "wallpaper"],
    ["ai", t("ask"), "teacher"],
    ["tasks", t("todos"), "task"],
    ["transfer", t("cloud"), "cloud"],
    ["settings", t("gear"), "setting"],
    ["buddy", "workbuddy", "task"],
    ["phone", L("电话", "Phone"), "phone"],
    ["store", t("shop"), "cloud"],
  ];
}

function tilePoints(row, side) {
  const y0 = row * 70;
  const y1 = y0 + 64;
  const [top, bottom] = row === 1 ? [96, 140] : [140, 96];
  if (side === 0) return `12,${y0} ${top},${y0} ${bottom},${y1} 12,${y1}`;
  return `${top + 7},${y0} 234,${y0} 234,${y1} ${bottom + 7},${y1}`;
}

// 首页：斜切时钟和六格应用（官方 2.0.85）
function home() {
  if (state.theme === "pixel") return pixelHome();
  if (state.theme !== "slash") return classicHome();
  const start = state.homePage * 6;
  const pageTiles = tiles().slice(start, start + 6);
  const drawn = pageTiles.map(([go, name, icon], i) => {
    const row = Math.floor(i / 2);
    const side = i % 2;
    const dark = (row + side) % 2 === 0;
    const y = row * 70 + 32;
    const tight = side === 0 && name.length > 4;
    const iconX = side === 0 ? (tight ? 16 : 22) : 196;
    const text = side === 0
      ? `<text x="${iconX + 36}" y="${y + 4.5}" clip-path="url(#clip-${i})">${name}</text>`
      : `<text x="${iconX - 6}" y="${y + 4.5}" text-anchor="end" clip-path="url(#clip-${i})">${name}</text>`;
    const icon_ = `<image href="${SIM_IMAGES[`ic_app_home_${icon}.png`]}" x="${iconX}" y="${y - 16}" width="32" height="32"${dark ? ' filter="url(#invert)"' : ""} clip-path="url(#clip-${i})" />`;
    return `<g class="tile${dark ? " dark" : ""}" data-go="${go}">
      <clipPath id="clip-${i}"><polygon points="${tilePoints(row, side)}" /></clipPath>
      <polygon points="${tilePoints(row, side)}" />${icon_}${text}</g>`;
  }).join("");
  const pages = Math.ceil(tiles().length / 6);
  const dots = pages > 1 ? `<div class="dots">${Array.from({ length: pages }, (_, i) => `<i class="${i === state.homePage ? "on" : ""}"></i>`).join("")}</div>` : "";
  return `${bar()}<div class="hero">
    <span class="hh">10</span><i class="slash"></i><span class="mm">48</span>
    <div class="date"><i></i>2026.11.17${state.lang === "zh" ? "<b>十月初八</b>" : ""}<span>${t("tue")}</span></div>
  </div>
  <svg class="tiles" viewBox="0 0 246 206" width="246" height="206">
    <filter id="invert"><feColorMatrix type="matrix" values="-1 0 0 0 1 0 -1 0 0 1 0 0 -1 0 1 0 0 0 1 0" /></filter>
    ${drawn}
  </svg>${dots}`;
}

// 经典首页（非斜切主题）
function classicHome() {
  const start = state.homePage * 6;
  const page = tiles().slice(start, start + 6);
  const cells = page.map(([go, name, icon]) =>
    `<button class="cell ${state.theme}" data-go="${go}"><img src="${SIM_IMAGES[`ic_app_home_${icon}.png`]}" alt="" /><span>${name}</span></button>`).join("");
  const pages = Math.ceil(tiles().length / 6);
  const dots = pages > 1 ? `<div class="dots">${Array.from({ length: pages }, (_, i) => `<i class="${i === state.homePage ? "on" : ""}"></i>`).join("")}</div>` : "";
  const date = state.lang === "zh" ? "11月17日　十月初八" : "11/17";
  return `${bar()}<div class="classic">
    <p class="big-time">10:48</p>
    <p class="meta">${date}　${t("tue")}</p>
    <div class="grid3 cells">${cells}</div>${dots}
  </div>`;
}

function pixelHome() {
  const all = tiles();
  const start = state.homePage * 6;
  const cards = all.slice(start, start + 6).map((item, i) =>
    `<button class="px" data-go="${item[0]}"><i></i><b>${state.lang === "en" ? item[1] : ([t("read"), t("walls"), t("ask"), t("notes"), t("cloud"), t("gear"), "buddy", t("shop")][start + i] || item[1])}</b></button>`).join("");
  const wday = state.lang === "en" ? "Tuesday" : "星期二";
  return `${bar()}<div class="pixel">
    <p class="px-time">10:48</p>
    <p class="px-date">2026/11/17 &nbsp;|&nbsp; ${wday} &nbsp;|&nbsp; ${t("dayNote")}</p>
    <button class="px-card" data-go="detail"><b>${t("recent")}</b><span>三国演义</span><em>33%</em><i></i></button>
    <div class="px-card static"><b>${t("schedule")}</b>
      <span>${t("today")} 01</span><span>${t("doneTab")} 01</span><span>${t("pending")} 02</span></div>
    <div class="px-apps">${cards}</div>
  </div>`;
}

// 阅读应用首页
function detail() {
  const pct = Math.round(((state.page + 1) / pages.length) * 100);
  const days = t("days");
  const bars = [18, 28, 12, 40, 22, 8, 16].map((h) => `<i style="height:${h}%"></i>`).join("");
  const labels = days.map((d) => `<span>${d}</span>`).join("");
  return `${bar()}<div class="bookhome">
    <div class="dash">
      <div class="cont">
        <div>
          <p>${t("readPct")} ${pct}%</p>
          <div class="track"><b style="width:${pct}%"></b><i style="left:${pct}%"></i></div>
        </div>
        <button data-go="reader">${t("continue")}</button>
      </div>
      <div class="week">
        <p>${t("week")}</p>
        <b>42.0 ${t("minutes")}</b>
        <div class="chart">${bars}</div>
        <div class="days">${labels}</div>
      </div>
    </div>
    <div class="stats">
      <div><b>42.0m</b><span>${t("weekDur")}</span></div>
      <div><b>3.5h</b><span>${t("totalDur")}</span></div>
      <div><b>0${t("count")}</b><span>${t("finished")}</span></div>
    </div>
    <div class="recent-h"><span>${t("recent")}</span><button class="recent-btn${state.recentProgress ? " on" : ""}" data-recent-progress>${L("进度", "Progress")}</button>
      <button class="recent-btn recent-sync" data-read-sync><svg viewBox="0 0 16 12" aria-hidden="true"><path d="M4.5 11h7a3 3 0 0 0 .4-6A4.2 4.2 0 0 0 3.8 6a2.6 2.6 0 0 0 .7 5z"/></svg>${L("上传进度", "Sync progress")}</button></div>
    <div class="recent">
      <button class="cover" data-book="0">三国<br>演义${state.recentProgress ? `<em class="recent-pct">${pct}%</em>` : ""}</button>
      <div class="cover empty">${t("noRecent")}</div>
    </div>
    <button class="shelf-btn" data-go="shelf">${t("shelf")} &gt;</button>
  </div>${state.readSync ? `<div class="mask"><div class="dialog"><p>${L("本地进度上传云端中", "Syncing progress…")}</p><button data-read-sync-cancel>${L("取消", "Cancel")}</button></div></div>` : ""}`;
}

const BOOKS = [
  { title: "三国演义", author: "罗贯中", format: "TXT", size: "1.8 MB", seconds: "2.1h", hasText: true },
  { title: "红楼梦", author: "曹雪芹", format: "EPUB", size: "3.4 MB", seconds: "0m", hasText: false },
  { title: "西游记", author: "吴承恩", format: "TXT", size: "1.2 MB", seconds: "18m", hasText: false },
];

// ── 书架（官方设计，官方 2.0.85）──────────────────────────────────────────
// book_bookshelf.cc：标题「我的书架」+ 封面/列表；下面一条搜索框「搜索全部书籍」，点一下底部弹出拼音键盘
// （screen_pinyin_input.cc，键盘在 ime.js）。搜的是整个书库的文件名，子目录里的也算。
// 键盘开着时，搜索框以外的地方是透明遮罩：点一下收起、不搜；勾选才搜。上页键 / Home 键也是收起不搜。
// 子目录里按 Home 回上一级目录（2.0.84）。
const SHELF_DIRS = { "外国文学": [
  { title: "小王子", file: "小王子.epub", author: "圣埃克苏佩里", format: "EPUB", size: "1.6 MB" },
  { title: "Pride and Prejudice", file: "Pride and Prejudice.txt", author: "Jane Austen", format: "TXT", size: "720 KB" },
] };
Object.assign(state, { shelfDir: "", shelfQuery: "", shelfSearch: false });

function shelfEntries() {
  const root = [...Object.keys(SHELF_DIRS).map((name) => ({ dir: name })), ...BOOKS.map((b, i) => ({ ...b, index: i, file: `${b.title}.${b.format.toLowerCase()}` }))];
  const q = state.shelfQuery.trim().toLowerCase();  // 列表只在勾选后才按新词刷新
  if (q) {
    const all = [...BOOKS.map((b, i) => ({ ...b, index: i, file: `${b.title}.${b.format.toLowerCase()}` })), ...Object.values(SHELF_DIRS).flat()];
    return all.filter((b) => b.file.toLowerCase().includes(q));
  }
  return state.shelfDir ? SHELF_DIRS[state.shelfDir] : root;
}
function shelfLens() {
  return '<svg class="u-lens" viewBox="0 0 24 24" aria-hidden="true"><circle cx="9" cy="9" r="7"/><path d="M14 14l8 8"/></svg>';
}
function shelf() {
  const searching = state.shelfSearch;
  const text = searching ? classicIme.text : state.shelfQuery;
  const toggle = `<div class="seg">
    <button data-shelf="cover" class="${state.shelfView === "cover" ? "on" : ""}">${L("封面", "Covers")}</button>
    <button data-shelf="list" class="${state.shelfView === "list" ? "on" : ""}">${L("列表", "List")}</button></div>`;
  const title = state.shelfDir && !state.shelfQuery ? state.shelfDir : L("我的书架", "My bookshelf");
  const field = `<div class="u-search${searching ? " focus" : ""}" data-shelf-search-open>${shelfLens()}<span class="u-search-text">${text ? `${esc(text)}${searching ? '<i class="u-caret"></i>' : ""}` : `${searching ? '<i class="u-caret"></i>' : ""}<em>${L("搜索全部书籍", "Search all books")}</em>`}</span>${text ? '<button class="u-clear" data-shelf-clear aria-label="清空"></button>' : ""}</div>`;
  const items = shelfEntries();
  const open = (b) => (b.dir ? `data-shelf-dir="${esc(b.dir)}"` : b.index !== undefined ? `data-book="${b.index}"` : "data-nobook");
  const body = !items.length
    ? `<p class="empty">${state.shelfQuery || searching ? L("未找到匹配的书籍", "No matching books.") : L("文件夹为空", "Folder is empty")}</p>`
    : state.shelfView === "cover"
      ? `<div class="shelf-grid">${items.map((b) => b.dir ? `<button class="mini dir" ${open(b)}><i>▭</i><span>${esc(b.dir)}</span></button>` : `<button class="mini" ${open(b)}><i>${esc(b.title.slice(0, 2))}</i><span>${esc(b.title)}</span></button>`).join("")}</div>`
      : items.map((b) => b.dir ? `<button class="shelf-row" ${open(b)}><i class="dir"></i><span><b>${esc(b.dir)}</b><em>${L("文件夹", "Folder")} · ${SHELF_DIRS[b.dir].length}</em></span></button>` : `<button class="shelf-row" ${open(b)}><i></i><span><b>${esc(b.title)}</b><em>${b.format} · ${b.size}</em></span></button>`).join("");
  const ime = searching ? `<div class="u-dismiss" data-shelf-dismiss></div>${imeUpstreamHtml(classicIme, "shelf")}` : "";
  return `${bar()}<div class="shelf"><div class="shelf-head"><button class="shelf-back" data-shelf-back aria-label="${L("返回", "Back")}"><i></i></button><b>${title}</b>${toggle}</div>${field}${body}<p class="pager">1 / 1</p></div>${ime}`;
}

function openShelfSearch() {
  if (state.shelfSearch) return;
  classicIme.reset(state.shelfQuery);
  state.shelfSearch = true;
  log("点搜索框：底部弹出拼音键盘。" + (state.imeDict ? "" : "SD 卡里没有 fonts_ime 词库。"));
  render();
}
function closeShelfSearch(apply, silent) {
  if (!state.shelfSearch) return;
  state.shelfSearch = false;
  if (apply) {
    state.shelfQuery = classicIme.text;
    log(state.shelfQuery ? `搜全部书籍：「${state.shelfQuery}」。` : "搜索框空了，回到书架。");
  } else if (!silent) log("收起键盘，不搜，搜索框回到原来的字。");
  if (!silent) render();
}
// 上页 / Home：键盘开着先收起；在子目录里 Home 回上一级（菜单键在这里就是 Home 键）。
function classicShelfBack(home) {
  if (state.shelfSearch) { closeShelfSearch(false); return true; }
  if (home && state.shelfDir && !state.shelfQuery) { log(`Home：从「${state.shelfDir}」回到上一级目录。`); state.shelfDir = ""; flash(); render(); return true; }
  return false;
}
function classicShelfChin(dir) {
  if (state.shelfSearch) { if (dir < 0) closeShelfSearch(false); return true; }
  return false;
}

panel.addEventListener("click", (e) => {
  if (isV2() || state.screen !== "shelf") return;
  const t = e.target;
  let el;
  if (t.closest("[data-shelf-clear]")) {
    e.stopImmediatePropagation();
    if (state.shelfSearch) { classicIme.clear(); return render(); }
    state.shelfQuery = "";
    return render();
  }
  if (t.closest("[data-shelf-dismiss]")) { e.stopImmediatePropagation(); return closeShelfSearch(false); }
  // 2.0.90 标题左边的返回箭头 = Home 键：子目录里回上一级，否则离开书架
  if (t.closest("[data-shelf-back]")) { e.stopImmediatePropagation(); return void (classicShelfBack(true) || back()); }
  if (t.closest("[data-shelf-search-open]")) { e.stopImmediatePropagation(); return openShelfSearch(); }
  if ((el = t.closest("[data-shelf-dir]"))) { e.stopImmediatePropagation(); state.shelfDir = el.dataset.shelfDir; flash(); return render(); }
});

function book() {
  const b = BOOKS[state.bookIndex] || BOOKS[0];
  const pct = b.hasText ? Math.round(((state.page + 1) / pages.length) * 100) : 0;
  const label = pct > 0 ? t("continue") : t("start");
  return `${bar(t("book"))}<div class="book">
    <div class="cover tall">${b.title.slice(0, 2)}<br>${b.title.slice(2)}</div>
    <h3>${b.title}</h3>
    <p>${b.author}</p>
    <div class="meta"><span>${b.format}</span><span>${b.size}</span></div>
    <div class="stats two"><div><b>${b.seconds}</b><span>${t("readTime")}</span></div><div><b>${t("readPct")} ${pct}%</b><span>${t("progress")}</span></div></div>
    <button class="wide" ${b.hasText ? 'data-go="reader"' : "data-nobook"}>${label}</button>
  </div>`;
}

// ── 正文和阅读卡片（官方设计，官方 2.0.85）────────────────────────────────
// book_settings_sheet.cc：卡片顶上是标题（设置的子页有返回箭头，设置首页和字体页右边「恢复默认」），
// 底部四个页签：目录、字体、书签、设置。设置首页是 3×3 的卡片，每张写着现在的值，点进去才是那一项。
// 2.0.93 听书：tab 顺序改为 目录(0) / 字体(1) / 听书(2) / 书签(3) / 设置(4)
function sheetTabs() { return [L("目录", "Contents"), L("字体", "Font"), L("听书", "Listen"), L("书签", "Bookmarks"), L("设置", "Settings")]; }

function pick(items, current, attr) {
  return `<div class="choices">${items.map(([id, name]) =>
    `<button class="choice${current === id ? " on" : ""}" ${attr}="${id}">${name}</button>`).join("")}</div>`;
}

// 阅读设置里官方 2.0.85 才有、新设计暂时用不到的值，只在官方设计里用。
Object.assign(state, {
  readerSettingsPage: "home",
  rs: { orient: "portrait", bg: 0, aa: false, aaStrength: 1, underline: 0, underlineOffset: 0, autoTurn: false, autoTurnSec: 10,
    paraGap: 56, letterGap: 0, lineGap: 6, marginSide: "top", margin: { top: 24, bottom: 16, left: 24, right: 24 }, indent: 2, textDir: "ltr" },
});
const RS_PAGES = [["orient", "阅读方向", "Orientation"], ["footer", "底栏信息", "Footer info"], ["tap", "触摸分区", "Tap zones"],
  ["bg", "阅读背景", "Background"], ["writing", "文字排版", "Text layout"], ["aa", "抗锯齿", "Anti-aliasing"],
  ["spacing", "行距设置", "Line spacing"], ["underline", "下划线", "Underline"], ["turn", "翻页设置", "Page turn settings"]];
function rsSummary(id) {
  const r = state.rs;
  if (id === "orient") return { portrait: L("竖屏", "Port."), left: L("左横", "Left"), right: L("右横", "Right"), auto: L("自动", "Auto") }[r.orient];
  if (id === "footer") return state.footerLayout === "custom" ? L("自定义布局", "Custom layout") : state.footerLayout === "split" ? L("上下分栏", "Top and bottom") : L("全部底部", "All at bottom");
  if (id === "tap") return L("默认", "Default");
  if (id === "bg") return [L("关闭", "Off"), L("方格", "Grid"), L("点阵", "Dots"), L("自定义", "Custom")][r.bg];
  if (id === "writing") return state.writing === "vertical" ? L("竖排", "Vertical") : L("横排", "Horizontal");
  if (id === "aa") return r.aa ? [L("弱", "Low"), L("中", "Medium"), L("强", "High")][r.aaStrength] : L("关闭", "Off");
  if (id === "spacing") return L("自定义", "Custom");
  if (id === "underline") return [L("无", "None"), L("实线", "Solid"), L("虚线", "Dashed")][r.underline];
  return state.turnStyle === "wipe" ? L("推白翻页", "Wipe") : L("直接刷新", "Direct refresh");
}
// SettingsRow：左边一列标签，右边一排等宽选项，选中的反白。bits = 多选（底栏信息）。
function rsRow(label, items, isOn, attr) {
  return `<div class="rs-row"><span class="rs-cap">${label}</span><div class="rs-opts">${items.map(([v, name]) =>
    `<button class="rs-opt${isOn(v) ? " on" : ""}" ${attr}="${v}">${name}</button>`).join("")}</div></div>`;
}
function rsSwitch(label, on, attr) {
  return `<div class="rs-row"><span class="rs-cap">${label}</span><button class="rs-sw${on ? " on" : ""}" ${attr} role="switch" aria-checked="${on}"><i></i></button></div>`;
}
function rsNum(label, key, value, min, max, step) {
  return `<div class="rs-row"><span class="rs-cap">${label}</span><div class="rs-num"><button data-rs-num="${key}:${-step}" ${value <= min ? "disabled" : ""}>-</button><b>${value}</b><button data-rs-num="${key}:${step}" ${value >= max ? "disabled" : ""}>+</button></div></div>`;
}
const RS_LIMITS = { paraGap: [0, 104, 2], letterGap: [-2, 12, 1], lineGap: [0, 48, 1], margin: [0, 128, 2], underlineOffset: [-12, 12, 2], shakeLevel: [1, 5, 1], autoTurnSec: [5, 45, 1] };

function readerSettingsBody() {
  const p = state.readerSettingsPage || "home";
  const r = state.rs;
  if (p === "home") {
    return `<div class="rs-cards">${RS_PAGES.map(([id, zh, en]) => `<button class="rs-card" data-rs-page="${id}"><span>${L(zh, en)}</span><b>${rsSummary(id)}</b><i>&gt;</i></button>`).join("")}</div>`;
  }
  if (p === "orient") return rsRow("", [["portrait", L("竖屏", "Port.")], ["left", L("左横", "Left")], ["right", L("右横", "Right")], ["auto", L("自动", "Auto")]], (v) => r.orient === v, "data-rs-orient");
  if (p === "bg") return rsRow("", [[0, L("关闭", "Off")], [1, L("方格", "Grid")], [2, L("点阵", "Dots")], [3, L("自定义", "Custom")]], (v) => r.bg === v, "data-rs-bg");
  if (p === "footer") {
    const fields = [[1, L("章节名", "Chapter")], [16, L("进度", "Progress")], [32, L("页码", "Page number")], [8, L("时间", "Time")], [4, L("电量", "Battery")]];
    return rsRow(L("底栏信息", "Footer info"), fields, (v) => (state.footerMask & v) !== 0, "data-rs-footbit")
      + rsRow(L("信息布局", "Information layout"), [["bottom", L("全部底部", "All at bottom")], ["split", L("上下分栏", "Top and bottom")], ["custom", L("自定义", "Custom")]], (v) => state.footerLayout === v, "data-rs-footlayout")
      + (state.footerLayout === "custom" ? readerFooterSelectors() : "");
  }
  if (p === "writing") {
    return rsRow(L("对齐方式", "Alignment"), [["left", L("左对齐", "Left")], ["justify", L("两端对齐", "Justified")]], (v) => state.textAlign === v, "data-rs-align")
      + rsRow(L("文字排版", "Text layout"), [["horizontal", L("横排", "Horizontal")], ["vertical", L("竖排", "Vertical")]], (v) => state.writing === v, "data-writing")
      + (state.writing === "vertical" ? rsRow(L("文字方向", "Text direction"), [["ltr", L("从左往右", "Left to right")], ["rtl", L("从右往左", "Right to left")]], (v) => r.textDir === v, "data-rs-dir") : "")
      + rsSwitch(L("页内插图", "Illustrations"), state.inlineImages, "data-rs-images");
  }
  if (p === "aa") return rsSwitch(L("抗锯齿", "Anti-aliasing"), r.aa, "data-rs-aa") + rsRow(L("强度", "Strength"), [[0, L("弱", "Low")], [1, L("中", "Medium")], [2, L("强", "High")]], (v) => r.aaStrength === v, "data-rs-aastr");
  if (p === "spacing") {
    const [mn, mx, st] = RS_LIMITS.margin;
    return rsNum(L("段距设置", "Paragraph gap"), "paraGap", r.paraGap, ...RS_LIMITS.paraGap)
      + rsNum(L("字间距", "Letter spacing"), "letterGap", r.letterGap, ...RS_LIMITS.letterGap)
      + rsNum(L("行距", "Line spacing"), "lineGap", r.lineGap, ...RS_LIMITS.lineGap)
      + rsRow(L("边距", "Margin"), [["top", L("上", "Top")], ["bottom", L("下", "Bottom")], ["left", L("左", "Left")], ["right", L("右", "Right")]], (v) => r.marginSide === v, "data-rs-side")
      + rsNum("", "margin", r.margin[r.marginSide], mn, mx, st)
      + rsRow(L("首行缩进", "First-line indent"), [[0, L("无", "None")], [1, L("1字", "1 char")], [2, L("2字", "2 chars")], [3, L("3字", "3 chars")]], (v) => r.indent === v, "data-rs-indent");
  }
  if (p === "underline") return rsRow(L("下划线", "Underline"), [[0, L("无", "None")], [1, L("实线", "Solid")], [2, L("虚线", "Dashed")]], (v) => r.underline === v, "data-rs-underline") + rsNum(L("上下位置", "Line position"), "underlineOffset", r.underlineOffset, ...RS_LIMITS.underlineOffset);
  if (p === "turn") {
    return rsRow(L("翻页设置", "Page turn settings"), [["slide", L("直接刷新", "Direct refresh")], ["wipe", L("推白翻页", "Wipe")]], (v) => state.turnStyle === v, "data-turnstyle")
      + rsSwitch(L("晃动翻页", "Shake to turn"), state.shakeTurn, "data-rs-shake") + rsNum(L("灵敏度", "Sensitivity"), "shakeLevel", state.shakeLevel, ...RS_LIMITS.shakeLevel)
      + rsSwitch(L("定时翻页", "Auto turn"), r.autoTurn, "data-rs-auto") + rsNum(L("间隔", "Interval"), "autoTurnSec", r.autoTurnSec, ...RS_LIMITS.autoTurnSec);
  }
  // 触摸分区：默认左边上一页、中间菜单、右边下一页。
  return `<div class="rs-tap">${[L("上一页", "Previous page"), L("阅读设置", "Reading settings"), L("下一页", "Next page")].map((n) => `<span>${n}</span>`).join("")}</div>`;
}

function sheetBody() {
  if (state.sheetTab === 0) return `<button class="row on" data-toc="0">第一回　宴桃园豪杰三结义</button><button class="row" data-toc="1">第二回　张翼德怒鞭督邮</button>`;
  if (state.sheetTab === 1) {
    const fonts = ["MiSans", "Source Han", "Song"].map((name) =>
      `<button class="row${state.fontName === name ? " on" : ""}" data-font="${name}">${name}</button>`).join("");
    return `<div class="row-btns"><button data-size="-">${L("减小字号", "Smaller text")}</button><b class="rs-size">${state.fontSize}</b><button data-size="+">${L("增加字号", "Larger text")}</button></div>${fonts}`;
  }
  if (state.sheetTab === 2) {
    // 2.0.93 听书 tab：开关、语速、音色（演示用假数据）、定时
    const voices = ["云希", "云扬", "晓晓", "晓伊", "晓悠", "晓墨"];
    const voiceList = state.audiobookVoicePicker
      ? `<div class="mask"><div class="dialog"><b>${L("选择音色", "Choose voice")}</b><p class="note">${L("共 77 种", "77 voices")}</p>${voices.map((v) => `<button class="rs-row${state.audiobookVoice === v ? " on" : ""}" data-ab-voice="${v}">${v}</button>`).join("")}<button data-ab-voice-close>${L("取消", "Cancel")}</button></div></div>`
      : "";
    return `<label class="rs-row"><span class="rs-cap">${L("听书", "Narration")}</span><input type="checkbox" data-ab-toggle${state.audiobookOn ? " checked" : ""}></label>
      <label class="rs-row"><span class="rs-cap">${L("语速", "Speed")}</span><div class="rs-step"><button data-ab-speed="-">−</button><b>${state.audiobookSpeed || 1.0}×</b><button data-ab-speed="+">＋</button></div></label>
      <button class="rs-row" data-ab-voice-open><span class="rs-cap">${L("音色", "Voice")}</span><span>${esc(state.audiobookVoice || L("云希", "Yunxi"))}</span></button>
      <button class="rs-row" data-ab-timer><span class="rs-cap">${L("定时", "Timer")}</span><span>${state.audiobookTimer ? `${state.audiobookTimer}${L("分钟", "min")}` : L("关", "Off")}</span></button>${voiceList}`;
  }
  if (state.sheetTab === 3) {
    const rows = state.bookmarks.length
      ? state.bookmarks.map((p, i) => `<button class="row" data-mark="${i}">${t("book")} ${p + 1}</button>`).join("")
      : `<p class="note">${L("暂无书签", "No bookmarks")}</p>`;
    return `${rows}<button class="choice" data-addmark>${t("addMark")}</button>`;
  }
  return readerSettingsBody();
}

function sheetTitle() {
  if (state.sheetTab === 4) {
    const p = RS_PAGES.find(([id]) => id === state.readerSettingsPage);
    return p ? L(p[1], p[2]) : L("阅读设置", "Reading settings");
  }
  return [L("目录", "Contents"), L("选择字体", "Choose font"), L("听书", "Listen"), L("书签", "Bookmarks")][state.sheetTab];
}

// 底栏：照 book_toc_footer.cc UpdateReadFooter。页码是本章的第几页 / 本章总页数，进度一位小数。
const READ_CHAPTER = "第一回　宴桃园豪杰三结义";
function readerFooterPositions() {
  return [["tl", L("左上", "Top left")], ["tc", L("上中", "Top center")], ["tr", L("右上", "Top right")],
    ["bl", L("左下", "Bottom left")], ["bc", L("下中", "Bottom center")], ["br", L("右下", "Bottom right")]];
}
function readerFooterSelectors() {
  const fields = [[1, L("章节名", "Chapter")], [16, L("进度", "Progress")], [32, L("页码", "Page number")],
    [8, L("时间", "Time")], [4, L("电量", "Battery")]];
  return fields.filter(([bit]) => state.footerMask & bit).map(([bit, name]) =>
    `<label class="rs-row"><span class="rs-cap">${name}</span><select data-rs-position="${bit}">${readerFooterPositions().map(([id, label]) =>
      `<option value="${id}" ${state.footerPositions[bit] === id ? "selected" : ""}>${label}</option>`).join("")}</select></label>`).join("");
}
panel.addEventListener("change", (event) => {
  const bit = event.target.dataset.rsPosition;
  if (bit) { state.footerPositions[bit] = event.target.value; render(); }
});
function readerFooter() {
  const m = state.footerMask;
  const pct = `${(((state.page + 1) / pages.length) / 120 * 100).toFixed(1)}%`;
  const pageNo = `${state.page + 1}/${pages.length}`;
  const time = m & 8 ? "10:48" : "";
  const batt = m & 4 ? `${state.battery}%${state.charging ? "+" : ""}` : "";
  const title = m & 1 ? READ_CHAPTER : "";
  if (state.footerLayout === "custom") {
    const values = {1: title, 16: m & 16 ? pct : "", 32: m & 32 ? pageNo : "", 8: time, 4: batt};
    const row = (side, cls) => `<div class="read-info ${cls}">${["l", "c", "r"].map((col) =>
      `<span>${Object.entries(values).filter(([bit, value]) => value && state.footerPositions[bit] === side + col).map(([, value]) => value).join(" · ")}</span>`).join("")}</div>`;
    return {head: row("t", "top"), foot: row("b", "")};
  }
  if (state.footerLayout === "split") {
    const lowerLeft = [time, batt].filter(Boolean).join(" · ");
    return {
      head: `<div class="read-info top"><span>${title}</span><span>${m & 16 ? pct : ""}</span></div>`,
      foot: `<div class="read-info"><span>${lowerLeft}</span><span>${m & 32 ? pageNo : ""}</span></div>`,
    };
  }
  const suffix = [time, m & 16 ? pct : "", m & 32 ? pageNo : "", batt].filter(Boolean).join(" · ");
  return { head: "", foot: `<div class="read-info one"><span>${[title, suffix].filter(Boolean).join(" · ")}</span></div>` };
}
// 第 1 页第一段后面有一张插图（假数据）。2.0.83：页内插图关掉后，居中写「[插图]」。
function readFigure() {
  if (!state.inlineImages) return `<p class="read-fig-off">[${L("插图", "Illustration")}]</p>`;
  return `<figure class="read-fig" aria-label="${L("插图", "Illustration")}"><svg viewBox="0 0 120 54" preserveAspectRatio="none"><defs><pattern id="rfd" width="2" height="2" patternUnits="userSpaceOnUse"><rect width="1" height="1" fill="#111"/></pattern></defs>
    <rect x="0.5" y="0.5" width="119" height="53" fill="none" stroke="#111"/><path d="M0 44 L22 22 L36 34 L58 10 L82 38 L96 26 L120 44 V54 H0Z" fill="url(#rfd)" stroke="#111"/><circle cx="96" cy="12" r="5" fill="none" stroke="#111"/></svg></figure>`;
}

function reader() {
  const align = state.textAlign === "left" ? "left" : "justify";
  const paras = pages[state.page].map((p) => `<p style="text-align:${align}">${glyphs(p)}</p>`);
  if (state.page === 0) paras.splice(1, 0, readFigure());
  const tabs = sheetTabs().map((name, i) =>
    `<button data-sheet="${i}" class="${state.sheetTab === i ? "on" : ""}"><i class="rs-ic rs-ic-${i}"></i>${name}</button>`).join("");
  const sub = state.sheetTab === 4 && state.readerSettingsPage !== "home";
  const reset = state.sheetTab === 1 || (state.sheetTab === 4 && !sub) ? `<button class="rs-reset" data-rs-reset>${L("恢复默认", "Reset")}</button>` : "";
  const sheet = state.sheet ? `<div class="sheet rs-sheet"><div class="rs-head">${sub ? '<button class="rs-back" data-rs-back aria-label="返回"><i></i></button>' : ""}<b>${sheetTitle()}</b>${reset}</div>
    <div class="rs-body">${sheetBody()}</div><nav class="rs-nav">${tabs}</nav></div>` : "";
  const f = readerFooter();
  return `<div class="read${state.footerLayout === "split" ? " split" : ""}">
    ${f.head}
    <div class="read-body">${paras.join("")}</div>
    ${f.foot}
    ${sheet}
  </div>`;
}

// 阅读卡片里 2.0.85 的点按。
panel.addEventListener("click", (e) => {
  if (isV2() || state.screen !== "reader" || !state.sheet) return;
  const t = e.target;
  let el;
  const done = () => { e.stopImmediatePropagation(); render(); };
  const r = state.rs;
  if ((el = t.closest("[data-rs-page]"))) { state.readerSettingsPage = el.dataset.rsPage; return done(); }
  if (t.closest("[data-rs-back]")) { state.readerSettingsPage = "home"; return done(); }
  // 2.0.93 听书 tab 控件
  if (t.closest("[data-ab-toggle]")) { state.audiobookOn = !state.audiobookOn; log(state.audiobookOn ? "听书：开启。" : "听书：关闭。"); return done(); }
  if ((el = t.closest("[data-ab-speed]"))) {
    const spd = Math.round(((state.audiobookSpeed || 1.0) + (el.dataset.abSpeed === "+" ? 0.1 : -0.1)) * 10) / 10;
    state.audiobookSpeed = Math.max(0.5, Math.min(2.0, spd));
    log(`语速：${state.audiobookSpeed}×`); return done();
  }
  if (t.closest("[data-ab-voice-open]")) { state.audiobookVoicePicker = true; return done(); }
  if (t.closest("[data-ab-voice-close]")) { state.audiobookVoicePicker = false; return done(); }
  if ((el = t.closest("[data-ab-voice]"))) { state.audiobookVoice = el.dataset.abVoice; state.audiobookVoicePicker = false; log(`音色：${state.audiobookVoice}。`); return done(); }
  if (t.closest("[data-ab-timer]")) {
    const opts = [0, 15, 30, 60]; const i = opts.indexOf(state.audiobookTimer || 0);
    state.audiobookTimer = opts[(i + 1) % opts.length];
    log(state.audiobookTimer ? `定时 ${state.audiobookTimer} 分钟后停止。` : "定时关闭。"); return done();
  }
  if (t.closest("[data-rs-reset]")) {
    if (state.sheetTab === 1) { state.fontName = "MiSans"; state.fontSize = 30; }
    else {
      Object.assign(state, { textAlign: "justify", inlineImages: true, footerMask: 49, footerLayout: "bottom", writing: "horizontal", turnStyle: "slide", shakeTurn: false, shakeLevel: 3 });
      state.rs = { ...state.rs, orient: "portrait", bg: 0, aa: false, aaStrength: 1, underline: 0, underlineOffset: 0, autoTurn: false, autoTurnSec: 10, paraGap: 56, letterGap: 0, lineGap: 6, margin: { top: 24, bottom: 16, left: 24, right: 24 }, indent: 2, textDir: "ltr" };
    }
    log("阅读设置恢复默认。");
    return done();
  }
  if ((el = t.closest("[data-rs-orient]"))) { r.orient = el.dataset.rsOrient; return done(); }
  if ((el = t.closest("[data-rs-bg]"))) { r.bg = Number(el.dataset.rsBg); return done(); }
  if ((el = t.closest("[data-rs-footbit]"))) { state.footerMask ^= Number(el.dataset.rsFootbit); return done(); }
  if ((el = t.closest("[data-rs-footlayout]"))) { state.footerLayout = el.dataset.rsFootlayout; log(state.footerLayout === "split" ? "底栏信息上下分栏：章节和进度在顶上，时间电量和页码在底下。" : "底栏信息全部放在底部一行。"); return done(); }
  if ((el = t.closest("[data-rs-align]"))) { state.textAlign = el.dataset.rsAlign; return done(); }
  if ((el = t.closest("[data-rs-dir]"))) { r.textDir = el.dataset.rsDir; return done(); }
  if (t.closest("[data-rs-images]")) { state.inlineImages = !state.inlineImages; log(state.inlineImages ? "页内插图开：插图画在正文里。" : "页内插图关：插图的位置居中写「[插图]」。"); return done(); }
  if (t.closest("[data-rs-aa]")) { r.aa = !r.aa; return done(); }
  if ((el = t.closest("[data-rs-aastr]"))) { r.aaStrength = Number(el.dataset.rsAastr); return done(); }
  if ((el = t.closest("[data-rs-side]"))) { r.marginSide = el.dataset.rsSide; return done(); }
  if ((el = t.closest("[data-rs-indent]"))) { r.indent = Number(el.dataset.rsIndent); return done(); }
  if ((el = t.closest("[data-rs-underline]"))) { r.underline = Number(el.dataset.rsUnderline); return done(); }
  if (t.closest("[data-rs-shake]")) { state.shakeTurn = !state.shakeTurn; return done(); }
  if (t.closest("[data-rs-auto]")) { r.autoTurn = !r.autoTurn; return done(); }
  if ((el = t.closest("[data-rs-num]"))) {
    const [key, delta] = el.dataset.rsNum.split(":");
    const [mn, mx] = RS_LIMITS[key];
    const clamp = (v) => Math.max(mn, Math.min(mx, v + Number(delta)));
    if (key === "margin") r.margin[r.marginSide] = clamp(r.margin[r.marginSide]);
    else if (key === "shakeLevel") state.shakeLevel = clamp(state.shakeLevel);
    else r[key] = clamp(r[key]);
    return done();
  }
});

function simple(title, lines) {
  return `${bar()}<div class="simple"><h3>${title}</h3>${lines.map((l) => `<p>${l}</p>`).join("")}</div>`;
}

// 一项 = [名字, 用在哪, 画出来的第几张, 社区 id, 类型, 内置示例图片]。类型 "reading" = 阅读背景，空 = 壁纸
// （设备上图都在同一个壁纸文件夹，类型记在同名 .meta.json 小文件里；没有的算壁纸）
const WALLS = [
  ["山雾", "standby", 0, 0, "", "mist"], ["素纸", "", 0, 0, "", "paper"],
  ["松", "shutdown", 0, 0, "", "pine"], ["远舟", "", 0, 0, "", "boat"],
  ["素笺", "reading", 0, 0, "reading", "letter"], ["花边", "", 0, 0, "reading", "border"],
  ["空", ""], ["空", ""], ["空", ""],
];

const COMMUNITY_WALL_IMAGES = ["river", "moon", "wave", "mist", "boat"];
const GENERATED_WALL_IMAGES = ["mist", "moon", "wave"];

function generatedWallImage(number) {
  return GENERATED_WALL_IMAGES[number % GENERATED_WALL_IMAGES.length];
}

function wallImage(item) {
  if (!item) return "";
  const [, , generated, community, , sample] = item;
  let image = sample;
  if (community) image = COMMUNITY_WALL_IMAGES[community % COMMUNITY_WALL_IMAGES.length];
  if (generated) image = generatedWallImage(generated);
  return image ? ` data-wall-image="${image}"` : "";
}

function wallpaper() {
  const cells = WALLS.map(([name, use], i) => {
    const tag = use === "standby" ? t("standby") : use === "shutdown" ? t("shutdown") : "";
    return `<button class="wall" data-wall="${i}" ${name === "空" ? "disabled" : ""}><i${wallImage(WALLS[i])}></i>${tag ? `<em>${tag}</em>` : ""}<span>${name === "空" ? t("empty") : esc(name)}</span></button>`;
  }).join("");
  return `${bar()}<div class="walls"><div class="grid3">${cells}</div><p class="pager">1 / 1</p></div>`;
}

function wall() {
  const item = WALLS[state.wallIndex] || WALLS[0];
  const uses = [["shutdown", t("setOff")], ["standby", t("setStandby")], ["reading", t("setReading")]];
  const buttons = uses.map(([id, name]) =>
    `<button class="choice${state.wallUse === id ? " on" : ""}" data-wuse="${id}">${name}</button>`).join("");
  return `${bar()}<div class="wallview">
    <div class="preview"${wallImage(item)}></div>
    <p>${esc(item[0])}.png</p>
    <p class="note">壁纸 · 1.2 MB</p>
    <div class="choices">${buttons}</div>
    <button class="choice" data-wclear>${t("clearSet")}</button>
  </div>`;
}

function tasks() {
  const list = state.todos.filter((t) => state.taskTab === "done" ? t.done : !t.done);
  const rows = list.length
    ? list.map((t) => {
        const i = state.todos.indexOf(t);
        return `<button class="todo" data-task="${i}"><i class="${t.done ? "on" : ""}"></i><span>${esc(t.text)}</span></button>`;
      }).join("")
    : `<p class="empty">${state.taskTab === "done" ? t("noDone") : t("noTodo")}</p>`;
  const open = state.taskOpen >= 0 ? state.todos[state.taskOpen] : null;
  const dialog = open ? `<div class="mask"><div class="dialog"><p>${t("choose")}</p>
      ${open.done ? "" : `<button data-task-do="done">${t("complete")}</button>`}
      <button data-task-do="del">${t("deleteTodo")}</button></div></div>` : "";
  return `${bar()}<div class="tasks">
    <div class="seg pill">
      <button data-ttab="todo" class="${state.taskTab === "todo" ? "on" : ""}">${t("todo")}</button>
      <button data-ttab="done" class="${state.taskTab === "done" ? "on" : ""}">${t("done")}</button>
    </div>
    <div class="thead"><i>★</i><b>${state.taskTab === "done" ? t("done") : t("schedule")}</b></div>
    <div class="frame">${rows}<div class="frame-foot"><span>1 / 1</span><button data-trefresh>${t("refresh")}</button></div></div>
    ${dialog}
  </div>`;
}

const PUSH = [["三国演义.txt", "书籍"], ["山雾.png", "壁纸"], ["misans_30_2.ef", "字体"]];

function transfer() {
  const tabs = [["local", L("本地服务", "Local")], ["app", t("appPush")], ["ap", t("ap")], ["wifi", t("wifiXfer")], ["usb", t("usbXfer")]]
    .map(([id, name]) => `<button data-ctab="${id}" class="${state.cloudTab === id ? "on" : ""}">${name}</button>`).join("");
  let body = "";
  if (state.cloudTab === "local") {
    const running = state.localService;
    body = `<div class="local-service-card ${running ? "on" : ""}">
      <div class="local-service-head"><b>${L(running ? "本地传输已开启" : "本地传输", running ? "Local transfer on" : "Local transfer")}</b></div>
      <p>${L("用手机或电脑上传书籍、字库和壁纸。", "Upload books, fonts and wallpapers from your phone or computer.")}</p>
      ${running ? `<code>${esc(state.localServiceUrl)}</code><p>${state.localServiceMode === "ap" ? L(`热点：${state.localServiceSsid} · 密码：${state.localServicePassword}`, `Hotspot: ${state.localServiceSsid} · Password: ${state.localServicePassword}`) : L("连接 Metalio-Home，在同一 Wi-Fi 下打开。", "Join Metalio-Home and open this address.")}</p>` : `<p>${L("优先使用当前 Wi-Fi；只有 4G 时，请连接 Wi-Fi 或使用临时热点。", "Use your current Wi-Fi, or start a temporary hotspot.")}</p>`}
      <button class="choice" data-local-service>${running ? L("关闭本地传输", "Stop local transfer") : L("开启本地传输", "Start local transfer")}</button>
    </div>`;
  } else if (state.cloudTab === "app") {
    const filters = [["all", t("all")], ["book", t("books2")], ["wall", t("walls2")], ["font", t("fonts")]]
      .map(([id, name]) => `<button data-cfilter="${id}" class="${state.cloudFilter === id ? "on" : ""}">${name}</button>`).join("");
    const rows = PUSH.filter(([, kind]) => state.cloudFilter === "all" || (state.cloudFilter === "book" && kind === "书籍") || (state.cloudFilter === "wall" && kind === "壁纸") || (state.cloudFilter === "font" && kind === "字体"))
      .map(([name, kind]) => `<div class="app-row"><i></i><span><b>${name}</b><em>${kind === "书籍" ? t("books2") : kind === "壁纸" ? t("walls2") : t("fonts")}</em></span><button>${t("saveLocal")}</button></div>`).join("");
    body = `<div class="thead"><b>${t("incoming")}</b><span data-crefresh>${t("refresh")}</span></div><div class="seg tiny">${filters}</div><div class="frame">${rows || `<p class="empty">${t("nothing")}</p>`}</div>`;
  } else if (state.cloudTab === "ap") {
    body = `<div class="step"><b>${t("step1")}</b><p>${t("join")}</p><div class="qr"><span>QR</span></div><p>WiFi: Metalio-EINK</p></div>
      <div class="step"><b>${t("step2")}</b><p>${t("openAddr")}</p><p><code>http://192.168.4.1</code></p><p class="note">${t("orScan")}</p></div>`;
  } else if (state.cloudTab === "wifi") {
    body = state.link === "4G" ? `<p class="empty">${t("needWifi")}</p>` : `<p class="empty">${t("preparing")}</p>`;
  } else {
    body = `<div class="step"><b>${t("method")}</b><p>${state.usb ? t("usbOnHint") : t("usbOffHint")}</p>
      <button class="choice" data-usb>${state.usb ? t("usbOn") : t("usbOff")}</button></div>`;
  }
  return `${bar()}<div class="xfer"><div class="seg wrap">${tabs}</div>${body}</div>`;
}

function buddy() {
  if (!state.buddyBound) {
    return `${bar("workbuddy")}<div class="buddy">
      <p>${t("scanLogin")}</p>
      <div class="qr"><span>QR</span><b>5 min</b></div>
      <p class="note">${t("scanHint")}</p>
      <button class="choice" data-buddy-ok>${t("pretend")}</button>
    </div>`;
  }
  const menu = state.buddyMenu ? `<div class="wb-menu"><button data-buddy-sync>${t("sync")}</button><button data-buddy-relink>${t("relink")}</button></div>` : "";
  return `${bar("workbuddy")}<div class="buddy chat">
    <div class="wb-top"><b>workbuddy (${t("online")})</b><button data-buddy-menu>⋯</button></div>
    ${menu}
    <p><b>${t("assistant")}</b>${t("ready")}</p>
    <p class="note">${t("todayWork")}</p>
    <p class="note hold">${t("hold")}</p>
  </div>`;
}

function store() {
  const apps = [["阅读计时", "1.0.2", false, "tool"], ["词典", "0.4.0", false, "reading"], ["天气", "1.2.1", true, "tool"]]
    .map(([name, ver, on, cat]) => `<button class="app-row" data-app="${name}"><i></i><span><b>${name}</b><em>${t(cat)} · ${state.storeUpdated[name] || ver}</em></span><em class="st">${on ? (state.storeUpdates[name] ? L("可更新", "Update") : t("installed")) : t("notInstalled")}</em></button>`).join("");
  // 2.0.90 详情页：装了的应用是「反馈」+「打开 / 更新」，没装的只有「安装」
  const installed = state.appName === "天气";
  const detail = state.appName ? `<div class="mask"><div class="dialog">
      <b>${state.appName}</b><p class="note">当前版本见列表。假壳子不会下载。</p>
      ${installed ? storeInstalledButtons(state.appName) : `<button>${t("install")}</button>`}<button data-app-close>${t("close")}</button></div></div>` : "";
  return `${bar(t("store"))}<div class="store">
    <div class="thead"><b>${t("allApps")}</b><span>${t("filter")}</span></div>
    <div class="frame">${apps}</div>${detail}${storeFeedbackHtml()}</div>`;
}

const WIFI = [{ ssid: "Metalio-Home", saved: true }, { ssid: "Cafe", saved: false }, { ssid: "Guest", saved: false }];

function wifi() {
  const saved = WIFI.filter((w) => w.saved);
  const fresh = WIFI.filter((w) => !w.saved);
  const row = (w) => `<div class="app-row"><span><b>${w.ssid}</b></span>${w.saved ? `<button>${t("pin")}</button><button data-wdel="${w.ssid}">${t("del")}</button>` : `<button data-wjoin="${w.ssid}">${t("connect")}</button>`}</div>`;
  return `${bar(t("wifi"))}<div class="wifi">
    <div class="thead"><b>${t("saved")} (${saved.length})</b><button data-wscan>${t("refresh2")}</button></div>
    <div class="frame">${saved.map(row).join("") || `<p class="empty">${t("noneSaved")}</p>`}</div>
    <div class="thead"><b>${t("nearby")} (${fresh.length})</b></div>
    <div class="frame">${fresh.map(row).join("") || `<p class="empty">${t("noneNearby")}</p>`}</div>
  </div>`;
}

function pager() {
  return `${bar(t("pager"))}<div class="pager-page">
    <h3>${t("autoPager")}</h3>
    <p class="cur">${t("enabled")}</p>
    <p class="note">${t("autoHint")}</p>
    <h3>${t("current")}</h3>
    <p class="cur">${state.pagerOn ? "PageTurner-A · " + t("connected") : t("notConnected")}</p>
    <div class="thead"><b>${t("savedDev")} (1)</b><button data-pscan>${t("refresh2")}</button></div>
    <div class="app-row"><span><b>PageTurner-A</b><em>${state.pagerOn ? t("connected") : t("away")}</em></span><button data-pconn>${state.pagerOn ? t("disconnect") : t("connect")}</button></div>
    <p class="note">${t("noNew")}</p>
  </div>`;
}

function standbyScreen() {
  if (state.standbyStyle === "wallpaper") {
    const wallpaper = WALLS.find((item) => item[1] === "standby");
    return `<div class="standby wallbg"${wallImage(wallpaper)}><p>10:48</p><span>${t("tue")}</span></div>`;
  }
  const todo = state.todos.find((item) => !item.done);
  return `<div class="standby classic">
    <p class="hm">10:48</p>
    <p class="date">${state.lang === "zh" ? "11月17日　十月初八" : "Nov 17"}　${t("tue")}</p>
    <div class="wx"><b>${t("weather")}</b><span>${t("temp")}</span></div>
    <button class="todo-line" data-go="tasks"><b>${t("standbyTodo")}</b><span>${todo ? esc(todo.text) : t("noTodo")}</span></button>
  </div>`;
}

// ── 官方 2.0.93：短信（record_list_view.cc CellularListMode::Messages）
const OFFICIAL_SMS = [
  {name: "张明", number: "13812345678", last: "明天见，别忘了带那份材料", time: "10:48", unread: 2,
   messages: [{me: true, text: "明天开会几点？", time: "10:41"}, {me: false, text: "十点，老地方", time: "10:44"}, {me: false, text: "明天见，别忘了带那份材料", time: "10:48"}]},
  {name: "李欣", number: "13900000001", last: "好的，收到！", time: "昨天", unread: 0,
   messages: [{me: true, text: "文件收到了吗？", time: "14:02"}, {me: false, text: "好的，收到！", time: "14:05"}]},
  {name: "快递通知", number: "10000", last: "您的快递已派送至丰巢快递柜", time: "周一", unread: 0,
   messages: [{me: false, text: "您的快递已派送至丰巢快递柜", time: "09:12"}]},
  {name: "王建国", number: "13600000002", last: "到了叫我", time: "周日", unread: 1,
   messages: [{me: false, text: "到了叫我", time: "18:30"}]},
];
function sms() {
  if (state.smsThread) {
    const thread = OFFICIAL_SMS.find(t => t.number === state.smsThread);
    if (!thread) { state.smsThread = null; return sms(); }
    thread.unread = 0;
    const msgs = thread.messages.map(m => `<div class="sim-sms-msg${m.me ? " me" : ""}"><p>${esc(m.text)}</p><small>${esc(m.time)}</small></div>`).join("");
    return `${bar()}<main class="sim-phone" aria-label="${L("短信", "SMS")}">
      <header class="sim-phone-heading"><button class="sim-phone-icon-button" data-sms-thread-close aria-label="${L("返回", "Back")}">${ic("back")}</button><b>${esc(thread.name || thread.number)}</b></header>
      <div class="sim-phone-list sim-sms-thread-list">${msgs}</div>
      <form class="sim-sms-bar" data-official-sms-form><input type="text" data-official-sms-input placeholder="${L("输入短信", "Type a message")}" autocomplete="off"><button type="submit">${L("发送", "Send")}</button></form>
    </main>`;
  }
  const filter = state.smsTab === "unread" || state.smsTab === "read" ? state.smsTab : "all";
  const q = state.smsQuery || "";
  const list = OFFICIAL_SMS.filter(({name, number, last, unread}) =>
    (filter === "all" || (filter === "unread" ? unread > 0 : unread === 0)) &&
    (!q || name.includes(q) || number.includes(q) || last.includes(q)));
  const rows = list.map(({name, number, last, time, unread}) => `<div class="sim-phone-row" data-sms-row="${esc(name)}|${esc(number)}|${esc(last)}">
      <button class="sim-phone-row-label" data-sms-thread="${esc(number)}"><span class="sim-phone-avatar">${esc(Array.from(name)[0])}</span>
      <span class="sim-phone-row-copy"><b>${esc(name)}</b><small>${esc(last)}</small></span></button>
      <small class="sim-phone-day">${unread ? "• " : ""}${esc(time)}</small>
    </div>`).join("");
  const filters = [["all", L("全部", "All")], ["unread", L("未读", "Unread")], ["read", L("已读", "Read")]]
    .map(([id, label]) => `<button data-sms-filter="${id}" aria-pressed="${(state.smsTab || "all") === id}">${label}</button>`).join("");
  return `${bar()}<main class="sim-phone" aria-label="${L("短信", "SMS")}">
    <header class="sim-phone-heading"><button class="sim-phone-icon-button" data-back aria-label="${L("返回", "Back")}">${ic("back")}</button><b>${L("短信", "SMS")}</b></header>
    <div class="sim-phone-search"><label>${ic("search")}<input type="search" data-sms-search aria-label="${L("搜索短信", "Search messages")}" placeholder="${L("搜索短信", "Search messages")}" value="${esc(q)}"></label><button data-sms-new><span aria-hidden="true">+</span>${L("新建短信", "New message")}</button></div>
    <div class="sim-phone-filters">${filters}</div>
    <div class="sim-phone-list">${rows || `<p class="sim-phone-empty">${L("暂无短信", "No messages")}</p>`}</div>
  </main>`;
}

// ── 官方 2.0.93：文件管理（files_screen.cc）
const OFFICIAL_FILES = {
  "": [
    {name: "阅读字体", dir: true},
    {name: "壁纸", dir: true},
    {name: "阅读计时.elf", dir: false, size: "128 KB"},
    {name: "extended-fonts.fontpack", dir: false, size: "12.4 MB"},
  ],
  "阅读字体": [
    {name: "MiSans-Regular.ttf", dir: false, size: "4.2 MB"},
    {name: "MiSans-Bold.ttf", dir: false, size: "4.1 MB"},
  ],
  "壁纸": [
    {name: "旅行", dir: true},
    {name: "山水.png", dir: false, size: "1.1 MB"},
    {name: "水墨.png", dir: false, size: "0.9 MB"},
  ],
  "壁纸/旅行": [
    {name: "2024", dir: true},
    {name: "西湖.png", dir: false, size: "1.3 MB"},
  ],
  "壁纸/旅行/2024": [
    {name: "西湖冬雪.png", dir: false, size: "1.2 MB"},
    {name: "灵隐.png", dir: false, size: "0.8 MB"},
  ],
};
function officialFilesCrumb(path) {
  const all = ["存储卡", ...path];
  const seg = (i, text) => `<button class="sim-crumb" data-file-jump="${i - 1}">${esc(text)}</button>`;
  const hidden = [];
  if (all.length > 3) {
    // 根目录 + … + 当前目录；中间折进 … 菜单
    let keepStart = all.length - 1;
    const hiddenItems = [];
    for (let i = 1; i < keepStart; ++i) hiddenItems.push({name: all[i], depth: i - 1});
    const parts = [seg(0, all[0]), `<button class="sim-crumb" data-file-crumb-more>…</button>`, seg(all.length - 1, all[all.length - 1])];
    return {html: parts.join(" / "), hidden: hiddenItems};
  }
  return {html: all.map((t, i) => seg(i, t)).join(" / "), hidden: []};
}
function files() {
  const path = state.filesPath || [];
  const cur = path.join("/");
  const entries = OFFICIAL_FILES[cur] || [];
  const crumb = officialFilesCrumb(path);
  const crumbs = crumb.html;
  const parentRow = path.length ? `<div class="sim-phone-row"><button class="sim-phone-row-label" data-file-up><span class="sim-phone-row-copy"><b>${L("上一级", "Parent folder")}</b></span></button></div>` : "";
  const rows = entries.map(({name, dir, size}) => `<div class="sim-phone-row" data-file-row="${esc(name)}">
      <button class="sim-phone-row-label" data-file="${esc(name)}"><span class="sim-phone-avatar">${dir ? ic("folder") : ic("file")}</span><span class="sim-phone-row-copy"><b>${esc(name)}</b></span></button>
      ${dir ? `<small class="sim-phone-day">⋯</small>` : `<small class="sim-phone-day">${esc(size)}</small>`}
    </div>`).join("");
  const crumbMenu = state.filesCrumbMenu && crumb.hidden.length
    ? `<div class="mask" data-file-crumb-close><div class="dialog"><b>${L("跳到上层目录", "Go to folder")}</b>${crumb.hidden.map((h) => `<button class="choice" data-file-jump="${h.depth}">${esc(h.name)}</button>`).join("")}<button data-file-crumb-close>${L("取消", "Cancel")}</button></div></div>` : "";
  return `${bar()}<main class="sim-phone" aria-label="${L("文件管理", "Files")}">
    <header class="sim-phone-heading"><button class="sim-phone-icon-button" data-back aria-label="${L("返回", "Back")}">${ic("back")}</button><b>${crumbs}</b><button class="sim-phone-icon-button" data-file-menu aria-label="${L("更多", "More")}">⋯</button></header>
    <div class="sim-phone-search"><label>${ic("search")}<input type="search" data-files-search aria-label="${L("搜索文件", "Search files")}" placeholder="${L("搜索文件", "Search files")}"></label></div>
    <div class="sim-phone-list">${parentRow}${rows || `<p class="sim-phone-empty">${L("空文件夹", "Empty folder")}</p>`}</div>
    <footer class="sim-phone-filters"><span class="sim-phone-day">1 / 1</span><span class="sim-phone-day">${L("已用 1.2 GB / 32 GB", "1.2 GB of 32 GB used")}</span></footer>${crumbMenu}
  </main>`;
}

// The official and Valet views share demo contacts and outgoing calls. No call leaves the browser.
const phoneDemo = {tab: "dial", number: "", calling: false, connected: false, switching: false, restoreWifi: false, ended: false, history: [], contacts: [], missed: false, edit: null, prefill: "", formBack: "contacts", rowMenu: null,
  incoming: false, ringing: false, answering: false, keypad: false, dtmf: "", elapsed: 0};
const PHONE_GLYPHS = {
  call: '<path fill="currentColor" d="M6.55 2.3A1.8 1.8 0 0 1 8.5 3.5l1.3 3.6a1.8 1.8 0 0 1-.53 2l-1.5 1.25a13 13 0 0 0 5.92 5.92l1.25-1.5a1.8 1.8 0 0 1 2-.53l3.6 1.3a1.8 1.8 0 0 1 1.18 1.95l-.4 2.82a1.8 1.8 0 0 1-1.77 1.55A17.4 17.4 0 0 1 2.15 4.45c0-.89.66-1.65 1.55-1.77z"/>',
  user: '<circle cx="12" cy="6.4" r="4.9" fill="currentColor"/><path d="M2.5 21v-1.2A7.4 7.4 0 0 1 9.9 12.4h4.2a7.4 7.4 0 0 1 7.4 7.4V21c0 .8-.7 1.5-1.5 1.5H4c-.8 0-1.5-.7-1.5-1.5" fill="currentColor"/>',
  clock: '<circle cx="12" cy="12" r="9.5"/><path d="M12 6.8v5.4l3.5 2"/>',
  grid: Array.from({length: 9}, (_, i) => `<circle cx="${4 + i % 3 * 8}" cy="${4 + Math.floor(i / 3) * 8}" r="2.4" fill="currentColor" stroke="none"/>`).join(""),
  erase: '<path d="M8 5h13v14H8l-6-7zM11 9l6 6m0-6-6 6"/>',
  up: '<path d="M6 18 18 6m-8 0h8v8"/>',
};
function phoneGlyph(name) {
  return `<svg class="sim-phone-icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${PHONE_GLYPHS[name]}</svg>`;
}
function phoneNumberText(number) { return number.replace(/^(1\d{2})(\d{4})(\d{4})$/, "$1 $2 $3"); }
function phoneEmpty(text) { return `<p class="sim-phone-empty">${text}</p>`; }
function phoneListRow(number, name, detail, index, day = "", valet = false, save = false) {
  const avatar = name ? esc(Array.from(name)[0].toUpperCase()) : phoneGlyph("user");
  const title = esc(name || phoneNumberText(number));
  // 新设计不放首字头像：认不出是谁，还占一列
  const label = `${valet ? "" : `<span class="sim-phone-avatar">${avatar}</span>`}<span class="sim-phone-row-copy"><b>${title}</b><small>${detail}</small></span>`;
  return `<div class="sim-phone-row">
    ${save ? `<button class="sim-phone-row-label" data-phone-save="${esc(number)}">${label}</button>` : index === undefined ? `<div class="sim-phone-row-label">${label}</div>` : `<button class="sim-phone-row-label" data-phone-edit="${index}">${label}</button>`}
    ${day ? `<small class="sim-phone-day">${esc(day)}</small>` : ""}
    <button class="sim-phone-icon-button" data-phone-number="${esc(number)}" aria-label="${L("拨打", "Call")} ${title}">${phoneGlyph("call")}</button>
  </div>`;
}
function valetPhoneBlock() {
  if (state.sim !== "ext") return L("请切换到外置 SIM 卡", "Switch to the external SIM");
  return "";
}
function valetPhoneInCall() {
  const contact = phoneDemo.contacts.find(({number}) => number === phoneDemo.number);
  const number = esc(phoneNumberText(phoneDemo.number));
  return `<section class="v-phone-in-call">
      <i>${ic("phone")}</i>
      <p role="status">${phoneDemo.switching ? L("正在切换到 4G…", "Switching to 4G…") : phoneDemo.connected ? L("通话中", "In call") : L("正在呼叫…", "Calling…")}</p>
      <b>${contact ? esc(contact.name) : number}</b>${contact ? `<small>${number}</small>` : ""}
    </section>
    <button class="v-phone-end" data-phone-action="call">${phoneGlyph("call")}${phoneDemo.switching ? L("取消", "Cancel") : L("挂断", "End call")}</button>`;
}
function phone({valet = false} = {}) {
  if (phoneFullscreenCall()) return phoneCallPage();   // 2.0.90 整屏通话页（upstream.js）
  const tabs = [["history", L("通话", "Calls"), "clock"], ["contacts", L("通讯录", "Contacts"), "user"], ["dial", L("拨号键盘", "Keypad"), "grid"]];
  const block = valet ? valetPhoneBlock() : "";
  const inCall = valet && phoneDemo.calling;
  const formOpen = !inCall && phoneDemo.tab === "form";
  let content;
  if (inCall) {
    content = valetPhoneInCall();
  } else if (phoneDemo.tab === "dial") {
    const letters = ["", "ABC", "DEF", "GHI", "JKL", "MNO", "PQRS", "TUV", "WXYZ", "", "+", ""];
    const status = phoneDemo.calling ? L("正在呼叫…", "Calling…") : phoneDemo.ended ? L("通话已结束", "Call ended") : "";
    const hint = block ? `<button class="v-phone-network" data-setting="net">${block}${ic("go")}</button>` : status || (valet && state.link === "wifi" ? L("拨号时自动切到 4G", "Calls switch to 4G automatically") : "");
    content = `<div class="sim-phone-dial">
      <div class="sim-phone-number"><output>${esc(phoneNumberText(phoneDemo.number))}${valet && !phoneDemo.number ? `<span>${L("输入号码", "Enter a number")}</span>` : ""}</output><button class="sim-phone-icon-button" data-phone-action="erase" aria-label="${L("删除一位", "Backspace")}">${phoneGlyph("erase")}</button></div>
      <div class="sim-phone-status" role="status">${hint}</div>
      <div class="sim-phone-keys">${[..."123456789*0#"].map((digit, i) => `<button data-phone-digit="${digit}" aria-label="${digit}"><span>${digit}</span>${letters[i] ? `<small>${letters[i]}</small>` : ""}</button>`).join("")}</div>
      <button class="sim-phone-call${phoneDemo.calling ? " is-calling" : ""}" data-phone-action="call" ${phoneDemo.number && !block ? "" : "disabled"}>${phoneGlyph("call")}${phoneDemo.calling ? L("挂断", "End") : L("拨打", "Call")}</button>
    </div>`;
  } else if (phoneDemo.tab === "history") {
    const historyFilters = [["all", L("全部", "All")], ["missed", L("未接", "Missed")]];
    // 新设计：斜切「全部 / 未接」（同短信列表）；官方设计：圆角胶囊
    content = `${valet ? v2Pick(historyFilters, phoneDemo.missed ? "missed" : "all", "data-phone-filter") : `<div class="sim-phone-filters">${historyFilters.map(([id, label]) => `<button data-phone-filter="${id}" aria-pressed="${(id === "missed") === phoneDemo.missed}">${label}</button>`).join("")}</div>`}
      <div class="sim-phone-list">${phoneDemo.history.filter(({kind}) => !phoneDemo.missed || kind === "missed").map(({number, date, kind}) => phoneListRow(number,
        phoneDemo.contacts.find(contact => contact.number === number)?.name, kind === "missed" ? L("未接", "Missed") : kind === "in" ? L("已接", "Incoming") : `${phoneGlyph("up")}${L("已拨", "Outgoing")}`, undefined,
        date.toLocaleDateString(L("zh-CN", "en"), {weekday: "short"}), valet, valet)).join("") || phoneEmpty(phoneDemo.missed ? L("没有未接来电", "No missed calls") : L("暂无通话记录", "No calls yet"))}</div>`;
  } else if (phoneDemo.tab === "contacts") {
    const search = L("搜索姓名或号码", "Search name or number");
    content = `<div class="sim-phone-search"><label>${ic("search")}<input type="search" data-phone-search aria-label="${search}" placeholder="${search}"></label><button data-phone-action="add"><span aria-hidden="true">+</span>${L("新增联系人", "New contact")}</button></div>
      <div class="sim-phone-list">${phoneDemo.contacts.length ? phoneDemo.contacts.map(({name, number}, index) => phoneListRow(number, name, esc(phoneNumberText(number)), index, "", valet)).join("") : phoneEmpty(L("暂无联系人<br>点击右上角 + 新增", "No contacts.<br>Tap + to add one."))}
      ${phoneDemo.contacts.length ? `<p class="sim-phone-empty" data-phone-no-match hidden>${L("未找到匹配的联系人", "No matching contacts.")}</p>` : ""}</div>`;
  } else {
    const contact = phoneDemo.contacts[phoneDemo.edit];
    const title = contact ? L("修改联系人", "Edit contact") : L("新增联系人", "New contact");
    content = `${valet ? v2Head(title) : `<header class="sim-phone-heading"><button class="sim-phone-icon-button" data-phone-tab="contacts" aria-label="${L("返回", "Back")}">${ic("back")}</button><b>${title}</b></header>`}
      <form data-phone-contact>
        <label>${L("姓名", "Name")}<input name="name" placeholder="${L("请输入姓名", "Enter a name")}" value="${esc(contact?.name || "")}" required maxlength="16"></label>
        <label>${L("手机号码", "Phone number")}<input name="number" type="tel" placeholder="${L("请输入手机号码", "Enter a phone number")}" value="${esc(contact?.number || phoneDemo.prefill || "")}" required maxlength="20" pattern="[+]?[0-9#]+"${valet ? ` readonly inputmode="none" data-phone-pad-open` : ""}></label>
        <footer><button type="submit">${L("保存", "Save")}</button></footer>
      </form>${valet ? phoneNumberPad() : ""}`;
  }
  if (valet) {
    const title = formOpen ? "" : v2Head(L("电话", "Phone"), state.sim === "ext" ? L("外置 SIM", "External SIM") : "");
    // 分栏放在下面（页脚上面），大拇指好点；顺序和官方一样：通话记录、通讯录、拨号键盘
    const navItems = [["history", L("通话记录", "Recents"), "clock"], tabs[1], tabs[2]];
    const nav = inCall || formOpen ? "" : `<div class="v-phone-tabs" role="group" aria-label="${L("电话分栏", "Phone views")}">${v2Slant(navItems.map(([id, label, glyph]) => [`data-phone-tab="${id}" aria-pressed="${id === phoneDemo.tab}"`, `${phoneGlyph(glyph)}${label}`]), navItems.findIndex(([id]) => id === phoneDemo.tab))}</div>`;
    // 表单的返回：从通话记录来就回通话记录（同固件 s_form_return）
    const formBack = phoneDemo.formBack === "history" ? ["history", L("通话记录", "Recents")] : ["contacts", L("通讯录", "Contacts")];
    const foot = formOpen ? `<footer class="v-foot v-pfoot"><span></span><button data-phone-tab="${formBack[0]}">${ic("back")}${formBack[1]}</button></footer>` : v2Foot();
    // 通话记录点一行：底部菜单（同固件 call_log_view.cc ShowRowSheet）
    const menuNumber = phoneDemo.tab === "history" ? phoneDemo.rowMenu : null;
    const menuName = menuNumber ? phoneDemo.contacts.find(contact => contact.number === menuNumber)?.name : "";
    const sheet = menuNumber ? `<div class="v-mask" data-phone-menu-close><div class="v-sheet">
        <p><b>${esc(menuName || phoneNumberText(menuNumber))}</b>${menuName ? `<br><small>${esc(phoneNumberText(menuNumber))}</small>` : ""}</p>
        <button class="v-block" data-phone-menu="save">${menuName ? L("修改联系人", "Edit contact") : L("新增联系人", "New contact")}</button>
        ${v2Slant([['data-phone-menu="delete"', L("删除记录", "Delete")], ['data-phone-menu="close"', L("算了", "Cancel")]])}
      </div></div>` : "";
    return `${bar()}<main class="sim-phone v-page v-phone" style="position:relative" aria-label="${L("电话", "Phone")}">${title}<div class="sim-phone-body">${content}</div>${nav}${foot}${sheet}</main>`;
  }
  const nav = phoneDemo.tab === "form" ? "" : `<nav aria-label="${L("电话分栏", "Phone views")}">${tabs.map(([id, text, glyph]) => `<button data-phone-tab="${id}" aria-pressed="${id === phoneDemo.tab}">${phoneGlyph(glyph)}${text}</button>`).join("")}</nav>`;
  return `${bar()}<main class="sim-phone" aria-label="${L("电话", "Phone")}"><div class="sim-phone-body">${content}</div>${nav}</main>`;
}

// 号码框的拨号键盘（固件 phone_screen.cc CreateNumberPad）：方格键 1–9、+ 0 #，右边一列高的 ⌫ 和黑底 ✓。
// 直接改输入框的值，不重画页面，姓名框里打的字不会丢。
function phoneNumberPad() {
  const keys = [..."123456789+0#"].map((key) => `<button type="button" data-phone-pad-key="${key}">${key}</button>`).join("");
  return `<div class="v-phone-pad" data-phone-pad hidden>${keys}
    <button type="button" class="v-phone-pad-erase" data-phone-pad-key="erase" aria-label="${L("删除一位", "Backspace")}">${phoneGlyph("erase")}</button>
    <button type="button" class="v-phone-pad-done" data-phone-pad-key="done" aria-label="${L("完成", "Done")}"><svg viewBox="0 0 40 32" aria-hidden="true"><path d="M2 17 13 28 38 3"/></svg></button>
  </div>`;
}

function phoneToggleCall() {
  if (!phoneDemo.number) return;
  if (!phoneDemo.calling && isV2() && valetPhoneBlock()) return;
  if (phoneDemo.calling) return phoneEndCall();
  phoneDemo.calling = true;
  phoneDemo.connected = false;
  phoneDemo.ended = false;
  const placeCall = () => {
    phoneDemo.history.unshift({number: phoneDemo.number, date: new Date(), kind: "out"});
    later("phone-connect", 1300, () => {
      phoneConnected();
      if (state.screen === "phone") render();
    });
  };
  if (isV2() && state.link === "wifi") {
    phoneDemo.switching = true;
    phoneDemo.restoreWifi = true;
    later("phone-switch", 800, () => {
      phoneDemo.switching = false;
      state.link = "4G";
      placeCall();
      render();
    });
  } else placeCall();
}
function phoneEndCall() {
  cancel("phone-switch");
  cancel("phone-connect");
  cancel("phone-tick");
  cancel("phone-ring");
  phoneDemo.ended = !phoneDemo.switching;
  phoneDemo.calling = phoneDemo.connected = phoneDemo.switching = false;
  phoneDemo.incoming = phoneDemo.ringing = phoneDemo.answering = phoneDemo.keypad = false;
  phoneDemo.dtmf = "";
  if (phoneDemo.restoreWifi) state.link = "wifi";
  phoneDemo.restoreWifi = false;
  if (state.linkPending) settleLink(L("通话结束", "Call ended"));
}
function phoneBack() {
  if (phoneDemo.rowMenu) { phoneDemo.rowMenu = null; render(); return true; }
  if (phoneDemo.tab !== "form") return false;
  phoneDemo.tab = phoneDemo.formBack === "history" ? "history" : "contacts";
  phoneDemo.formBack = "contacts";
  phoneDemo.prefill = "";
  render();
  return true;
}
function phonePage(dir) {
  if (phoneFullscreenCall()) return true;   // 通话页上翻页键不做事（OnPageKey）
  if (phoneDemo.tab === "form") return dir > 0;
  const list = panel.querySelector(".sim-phone-list");
  if (!list) return false;
  const before = list.scrollTop;
  list.scrollTop += dir * list.clientHeight;
  return dir > 0 || list.scrollTop !== before;
}
panel.addEventListener("input", (event) => {
  if (!event.target.matches("[data-phone-search]")) return;
  const query = event.target.value.trim().toLowerCase();
  const digits = query.replace(/\s/g, "");
  let found = false;
  panel.querySelectorAll("[data-phone-edit]").forEach(button => {
    const {name, number} = phoneDemo.contacts[Number(button.dataset.phoneEdit)];
    const match = name.toLowerCase().includes(query) || (digits && number.includes(digits));
    button.closest(".sim-phone-row").hidden = !match;
    found ||= match;
  });
  const empty = panel.querySelector("[data-phone-no-match]");
  if (empty) empty.hidden = found;
});
panel.addEventListener("click", (event) => {
  const pad = panel.querySelector("[data-phone-pad]");
  const number = panel.querySelector("[data-phone-pad-open]");
  if (pad && number) {
    const key = event.target.closest("[data-phone-pad-key]")?.dataset.phonePadKey;
    if (event.target.closest("[data-phone-pad-open]")) { pad.hidden = false; number.focus(); return; }
    if (key === "done") { pad.hidden = true; number.blur(); return; }
    if (key === "erase") { number.value = number.value.slice(0, -1); return; }
    if (key) { number.value = (number.value + key).slice(0, 20); number.dispatchEvent(new Event("input")); return; }
    if (event.target.closest("input")) pad.hidden = true;   // 点了姓名框：换回系统键盘
  }
  const menu = event.target.closest("[data-phone-menu]")?.dataset.phoneMenu;
  if (menu || (event.target.closest("[data-phone-menu-close]") && !event.target.closest(".v-sheet"))) {
    const number = phoneDemo.rowMenu;
    phoneDemo.rowMenu = null;
    if (menu === "save") {
      // 存进通讯录；已存过的号码打开修改页（同固件 PhoneShellContactFromCallLog）
      const known = phoneDemo.contacts.findIndex(contact => contact.number === number);
      phoneDemo.edit = known >= 0 ? known : null;
      phoneDemo.prefill = known >= 0 ? "" : number;
      phoneDemo.formBack = "history";
      phoneDemo.tab = "form";
    } else if (menu === "delete") {
      phoneDemo.history = phoneDemo.history.filter(entry => entry.number !== number);
    }
    return render();
  }
  const button = event.target.closest("[data-phone-tab],[data-phone-digit],[data-phone-action],[data-phone-number],[data-phone-filter],[data-phone-edit],[data-phone-save]");
  if (!button) return;
  const {phoneTab, phoneDigit, phoneAction, phoneNumber, phoneFilter, phoneEdit, phoneSave} = button.dataset;
  if (phoneSave !== undefined) {
    phoneDemo.rowMenu = phoneSave;   // 通话记录点一行：先出底部菜单
    return render();
  }
  if (phoneTab) { phoneDemo.prefill = ""; phoneDemo.rowMenu = null; if (phoneDemo.tab === "form") phoneDemo.formBack = "contacts"; }
  if (phoneTab) {
    phoneDemo.tab = phoneTab;
    if (phoneTab === "history") phoneDemo.missed = false;
  }
  if (phoneFilter) phoneDemo.missed = phoneFilter === "missed";
  if (phoneAction === "add" || phoneEdit !== undefined) {
    phoneDemo.edit = phoneEdit === undefined ? null : Number(phoneEdit);
    phoneDemo.prefill = "";
    phoneDemo.formBack = "contacts";
    phoneDemo.tab = "form";
  }
  if (phoneDigit && !phoneDemo.calling) phoneDemo.number = (phoneDemo.number + phoneDigit).slice(0, 20);
  if (phoneNumber) {
    phoneDemo.tab = "dial";
    if (!phoneDemo.calling) { phoneDemo.number = phoneNumber; phoneToggleCall(); }
  }
  if (phoneAction === "erase" && !phoneDemo.calling) phoneDemo.number = phoneDemo.number.slice(0, -1);
  if (phoneAction === "call") phoneToggleCall();
  render();
});
panel.addEventListener("submit", (event) => {
  if (!event.target.matches("[data-phone-contact]")) return;
  event.preventDefault();
  const data = new FormData(event.target);
  const contact = {name: data.get("name").trim(), number: data.get("number")};
  if (!contact.name) { event.target.elements.name.focus(); return; }
  if (phoneDemo.contacts.some((value, index) => value.number === contact.number && index !== phoneDemo.edit)) {
    const input = event.target.elements.number;
    input.setCustomValidity(L("该号码已在通讯录中", "This number is already saved"));
    input.addEventListener("input", () => input.setCustomValidity(""), {once: true});
    input.reportValidity();
    return;
  }
  if (phoneDemo.edit === null) phoneDemo.contacts.push(contact);
  else phoneDemo.contacts[phoneDemo.edit] = contact;
  phoneDemo.tab = phoneDemo.formBack === "history" ? "history" : "contacts";
  phoneDemo.formBack = "contacts";
  phoneDemo.prefill = "";
  render();
});

panel.addEventListener("click", (event) => {
  if (isV2()) return;
  if (state.screen === "sms") {
    const filter = event.target.closest("[data-sms-filter]");
    if (filter) { state.smsTab = filter.dataset.smsFilter; return render(); }
    if (event.target.closest("[data-sms-new]")) { log("官方短信：+”新建短信“进入会话编辑页。"); return; }
    const thread = event.target.closest("[data-sms-thread]");
    if (thread) { state.smsThread = thread.dataset.smsThread; return render(); }
    if (event.target.closest("[data-sms-thread-close]")) { state.smsThread = null; return render(); }
  }
  if (state.screen === "files") {
    const jump = event.target.closest("[data-file-jump]");
    if (jump) { state.filesPath = (state.filesPath || []).slice(0, Number(jump.dataset.fileJump)); state.filesCrumbMenu = false; return render(); }
    if (event.target.closest("[data-file-crumb-more]")) { state.filesCrumbMenu = true; return render(); }
    if (event.target.closest("[data-file-crumb-close]") && !event.target.closest(".dialog")) { state.filesCrumbMenu = false; return render(); }
    if (event.target.closest(".dialog [data-file-crumb-close]")) { state.filesCrumbMenu = false; return render(); }
    const file = event.target.closest("[data-file]");
    if (file) {
      const entry = (OFFICIAL_FILES[(state.filesPath || []).join("/")] || []).find(e => e.name === file.dataset.file);
      if (entry && entry.dir) { state.filesPath = [...(state.filesPath || []), entry.name]; return render(); }
      log(`官方文件管理：${entry ? "打开 " + entry.name : "点 " + file.dataset.file}。`);
      return;
    }
    if (event.target.closest("[data-file-up]")) { state.filesPath = (state.filesPath || []).slice(0, -1); return render(); }
  }
});
panel.addEventListener("input", (event) => {
  if (isV2() || state.screen !== "sms" || !event.target.matches("[data-sms-search]")) return;
  const q = event.target.value.trim().toLowerCase();
  let found = false;
  panel.querySelectorAll("[data-sms-row]").forEach(row => {
    const hay = row.dataset.smsRow.toLowerCase();
    const match = !q || hay.includes(q);
    row.hidden = !match;
    found ||= match;
  });
  const empty = panel.querySelector(".sim-phone-empty");
  if (empty) empty.style.display = found ? "none" : "";
});

panel.addEventListener("submit", (event) => {
  if (isV2() || state.screen !== "sms" || !event.target.matches("[data-official-sms-form]")) return;
  event.preventDefault();
  const input = event.target.querySelector("[data-official-sms-input]");
  const text = (input.value || "").trim();
  const thread = OFFICIAL_SMS.find(t => t.number === state.smsThread);
  if (!text || !thread) return;
  thread.messages.push({me: true, text, time: "刚刚"});
  thread.last = text; thread.time = "刚刚";
  render();
});
