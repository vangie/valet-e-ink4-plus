const stage = document.querySelector("#sim-stage");
const shell = stage.querySelector(".shell");
const screen = shell.querySelector("#panel");
const slot = stage.parentElement;
const exitButton = stage.querySelector(".sim-exit");
const expandButton = stage.querySelector("[data-sim-expand]");
const compareButton = stage.querySelector(".sim-compare");
const officialSection = stage.querySelector("#official-simulator");
const officialStatus = officialSection.querySelector(".sim-compare-status");
const designLabel = stage.querySelector(".device .sim-design-label");
const pageContent = document.querySelectorAll(".site > .nav, .hero-copy, .site-improvements-wrap, .site > .section, .site > footer");
const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)");
const scenePills = document.querySelector("#scene-pills");
const scenes = [...scenePills.querySelectorAll("[data-sim-jump]")];
const sceneDescription = document.querySelector("#scene-description");
const playback = document.querySelector("#scene-playback");
const narrowLayout = matchMedia("(max-width: 980px)");
const sceneDuration = 5000;

let fullscreen = false;
let comparing = false;
let officialMounted = false;
let movement = null;
let sceneFade = null;
let activeScene = 0;
let sceneTimer;
let simulatorVisible = false;
let autoplay = !reducedMotion.matches;

function showScene(index) {
  activeScene = index;
  const scene = scenes[index];
  for (const button of scenes) button.setAttribute("aria-pressed", String(button === scene));
  sceneDescription.textContent = scene.dataset.description;
  window.ValetSimulator.jumpTo(scene.dataset.simJump, { flash: false });
}

function cancelSceneFade() {
  sceneFade?.cancel();
  sceneFade = null;
}

function selectScene(index) {
  const opacity = Number(getComputedStyle(screen).opacity);
  cancelSceneFade();
  if (reducedMotion.matches) {
    showScene(index);
    return;
  }

  const fadedOpacity = 0.15;
  const outgoing = screen.animate([{ opacity }, { opacity: fadedOpacity }], {
    duration: 120, easing: "ease-out", fill: "forwards",
  });
  sceneFade = outgoing;
  outgoing.onfinish = () => {
    if (sceneFade !== outgoing) return;
    outgoing.cancel();
    showScene(index);
    sceneFade = screen.animate([{ opacity: fadedOpacity }, { opacity: 1 }], {
      duration: 180, easing: "ease-out",
    });
  };
}

function scheduleScene() {
  clearTimeout(sceneTimer);
  if (!autoplay || !simulatorVisible || document.hidden || fullscreen || stage.matches(":hover") || shell.matches(":focus-within")) return;
  sceneTimer = setTimeout(() => {
    selectScene((activeScene + 1) % scenes.length);
    scheduleScene();
  }, sceneDuration);
}

function setAutoplay(on) {
  autoplay = on;
  playback.textContent = on ? "暂停轮播" : "继续轮播";
  scheduleScene();
}

function fitDevice() {
  const style = getComputedStyle(stage);
  const width = stage.clientWidth - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight);
  const height = stage.clientHeight - parseFloat(style.paddingTop) - parseFloat(style.paddingBottom);
  if (!comparing) {
    stage.style.setProperty("--focus-zoom", Math.min(width / shell.offsetWidth, height / shell.offsetHeight, 1.5));
    return;
  }
  // 两台并排：给每台留出右侧按键标注（86px）、底部标注（48px）和上方设计名（32px）。
  const devices = stage.querySelector(".sim-devices");
  const stacked = getComputedStyle(devices).flexDirection === "column";
  const gap = parseFloat(getComputedStyle(devices).columnGap) || 0;
  const zoom = stacked
    ? Math.min((width - 86) / shell.offsetWidth, (height - gap - 160) / (2 * shell.offsetHeight))
    : Math.min(((width - gap) / 2 - 86) / shell.offsetWidth, (height - 80) / shell.offsetHeight);
  stage.style.setProperty("--focus-zoom", Math.max(Math.min(zoom, 1.5), 0.4));
}

const OFFICIAL_KEYS = `
  <button class="cap menu" data-key="menu" title="菜单"></button>
  <button class="cap prev" data-key="prev" title="返回 / 上一页"></button>
  <button class="cap next" data-key="next" title="前进 / 下一页"></button>
  <button class="key ai" data-key="ai" title="AI 唤醒"></button>
  <button class="key up" data-key="vol-up" title="加音量"></button>
  <button class="key vdown" data-key="vol-down" title="减音量"></button>
  <button class="key power" data-key="power" title="电源"></button>
  <span class="sim-key-tag sim-key-side sim-key-ai"><span data-key-label="ai"></span> · A</span>
  <span class="sim-key-tag sim-key-side sim-key-up"><span data-key-label="vol-up"></span> · W</span>
  <span class="sim-key-tag sim-key-side sim-key-down"><span data-key-label="vol-down"></span> · S</span>
  <span class="sim-key-tag sim-key-side sim-key-power"><span data-key-label="power"></span> · P</span>
  <span class="sim-key-tag sim-key-bottom sim-key-menu"><span data-key-label="menu"></span><kbd class="sim-key-shortcut" aria-hidden="true">M</kbd></span>
  <span class="sim-key-tag sim-key-bottom sim-key-prev"><span data-key-label="prev"></span><kbd class="sim-key-shortcut" aria-hidden="true">←</kbd></span>
  <span class="sim-key-tag sim-key-bottom sim-key-next"><span data-key-label="next"></span><kbd class="sim-key-shortcut" aria-hidden="true">→</kbd></span>
`;

// 官方设计是同一个模拟器的另一份实例：单独的 state、单独的事件作用域，只在对比时创建一次。
let officialModule;
function mountOfficial() {
  if (officialMounted) return;
  const holder = document.createElement("div");
  holder.className = "official-mount";
  holder.innerHTML = `
    <div class="shell" tabindex="0">
      <div class="plate"></div>
      <div class="panel v2"></div>
      ${OFFICIAL_KEYS}
    </div>
    <div hidden id="about"></div><div hidden id="jump"></div><div hidden id="now"></div><ol hidden id="log"></ol>
  `;
  officialSection.insertBefore(holder, officialStatus);
  officialStatus.textContent = "正在加载模拟器…";
  officialStatus.hidden = false;
  // 592 KB 的打包脚本，只有真正要对比时才下载。
  officialModule ??= import("./official-simulator.js");
  officialModule
    .then(({ mountOfficialSimulator }) => {
      mountOfficialSimulator(holder);
      officialStatus.hidden = true;
      officialMounted = true;
      if (fullscreen) fitDevice();
    })
    .catch((error) => {
      console.error(error);
      officialStatus.textContent = "模拟器没有加载出来，刷新试试。";
    });
}

function setComparing(on) {
  comparing = on;
  stage.classList.toggle("is-comparing", on);
  compareButton.setAttribute("aria-pressed", String(on));
  officialSection.hidden = !on;
  designLabel.hidden = !on;
  if (on) mountOfficial();
  if (fullscreen) fitDevice();
}

function setFullscreen(open) {
  if (!open) setComparing(false);
  // 进全屏时就预取对比模块，这样等到点「对比官方设计」时脚本已经在缓存里。
  if (open && !officialModule) officialModule = import("./official-simulator.js");
  cancelSceneFade();
  const from = shell.getBoundingClientRect();
  movement?.cancel();

  if (open) slot.style.minHeight = `${slot.offsetHeight}px`;

  fullscreen = open;
  document.body.classList.toggle("sim-fullscreen", open);
  stage.classList.toggle("is-fullscreen", open);
  for (const region of pageContent) region.inert = open;
  expandButton.setAttribute("aria-expanded", String(open));

  if (open) {
    stage.setAttribute("role", "dialog");
    stage.setAttribute("aria-modal", "true");
    fitDevice();
    shell.focus({ preventScroll: true });
  } else {
    slot.style.removeProperty("min-height");
    stage.removeAttribute("role");
    stage.removeAttribute("aria-modal");
    expandButton.focus({ preventScroll: true });
  }

  const to = shell.getBoundingClientRect();
  if (!reducedMotion.matches) {
    const zoom = to.width / shell.offsetWidth;
    movement = shell.animate([
      { transform: `translate(${(from.left - to.left) / zoom}px, ${(from.top - to.top) / zoom}px) scale(${from.width / to.width})` },
      { transform: "none" },
    ], { duration: 420, easing: "cubic-bezier(.22, .7, .22, 1)" });
  }
  scheduleScene();
}

scenePills.addEventListener("click", (event) => {
  const button = event.target.closest("[data-sim-jump]");
  if (!button) return;
  setAutoplay(false);
  selectScene(scenes.indexOf(button));
  if (narrowLayout.matches) stage.scrollIntoView({ block: "start", behavior: reducedMotion.matches ? "instant" : "smooth" });
});
playback.addEventListener("click", () => setAutoplay(!autoplay));
stage.addEventListener("pointerenter", scheduleScene);
stage.addEventListener("pointerleave", scheduleScene);
stage.addEventListener("focusin", scheduleScene);
stage.addEventListener("focusout", () => queueMicrotask(scheduleScene));
// 操作设备后保留当前画面，直到用户主动继续轮播。
function pauseForDeviceInput() {
  cancelSceneFade();
  setAutoplay(false);
}

shell.addEventListener("pointerdown", pauseForDeviceInput, { capture: true });
shell.addEventListener("click", pauseForDeviceInput, { capture: true });
shell.addEventListener("keydown", (event) => {
  if (event.key !== "Tab" && event.key !== "Escape") pauseForDeviceInput();
}, { capture: true });
document.addEventListener("visibilitychange", scheduleScene);
reducedMotion.addEventListener("change", (event) => {
  if (event.matches) {
    cancelSceneFade();
    setAutoplay(false);
  }
});
const visibilityObserver = new IntersectionObserver(([entry]) => {
  simulatorVisible = entry.isIntersecting && entry.intersectionRatio >= 0.25;
  scheduleScene();
}, { threshold: 0.25 });
visibilityObserver.observe(slot);
setAutoplay(autoplay);

expandButton.addEventListener("click", () => setFullscreen(true));
exitButton.addEventListener("click", () => setFullscreen(false));
compareButton.addEventListener("click", () => setComparing(!comparing));
window.addEventListener("resize", () => {
  if (fullscreen) fitDevice();
});
document.addEventListener("keydown", (event) => {
  if (event.key === "Escape" && fullscreen) setFullscreen(false);
});
