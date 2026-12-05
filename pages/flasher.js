// WebSerial ESP32-S31 flasher for Valet E-Ink4 Plus using esptool-js.
// 固件来自站点里的 firmware/（部署 Pages 时从 GitHub Releases 拷过来，见
// tools/pages/fetch_firmware.py）。浏览器不能跨域下载 Release 附件，GitHub API
// 不登录也有每小时 60 次的限制，所以不在浏览器里直接访问 GitHub。

const MANIFEST = "firmware/releases.json";
const BIN_NAME = "Metalio-E-Ink4-Plus.bin";

const elConnect = document.getElementById("btn-connect");
const elFlash = document.getElementById("btn-flash");
const elBaud = document.getElementById("flash-baud");
const elVersion = document.getElementById("flash-version");
const elLocalDetails = document.getElementById("local-files-details");
const elAppFile = document.getElementById("file-app");
const elResFile = document.getElementById("file-res");
const elProgress = document.getElementById("flash-progress");
const elProgressRow = document.getElementById("flash-progress-row");
const elPercent = document.getElementById("flash-percent");
const elStatus = document.getElementById("flash-status");
const elLog = document.getElementById("flash-log");
const elClearLog = document.getElementById("btn-clear-log");
const elBrowserWarn = document.getElementById("webserial-warn");

let port = null;
let transport = null;
let loader = null;
let connected = false;
// tag → { path, size, sha256 }
const releaseAssets = new Map();

function log(msg) {
  const ts = new Date().toLocaleTimeString();
  elLog.textContent += `[${ts}] ${msg}\n`;
  elLog.scrollTop = elLog.scrollHeight;
}

function setStatus(text, pct = null) {
  elStatus.textContent = text;
  if (pct !== null) {
    const value = Math.max(0, Math.min(100, pct));
    elProgress.style.width = `${value}%`;
    elPercent.textContent = `${Math.round(value)}%`;
  }
}

function showProgress(show) {
  elProgressRow.hidden = !show;
  if (!show) {
    elProgress.style.width = "0%";
    elPercent.textContent = "0%";
  }
}

if (!("serial" in navigator)) {
  elBrowserWarn.hidden = false;
  elConnect.disabled = true;
  document.getElementById("flasher").classList.add("no-webserial");
}

elClearLog.addEventListener("click", () => {
  elLog.textContent = "";
});

// ── Release list ──────────────────────────────────────────────────────────────

async function loadReleases() {
  elVersion.innerHTML = '<option value="" disabled selected>正在加载版本列表…</option>';
  try {
    const resp = await fetch(MANIFEST, { cache: "no-cache" });
    if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
    const releases = await resp.json();
    const options = [];
    for (const r of releases) {
      releaseAssets.set(r.tag, r);
      const label = r.rolling ? r.name : `${r.name}${r.prerelease ? " · 预览版" : ""}`;
      const option = document.createElement("option");
      option.value = r.tag;
      option.textContent = label;
      options.push(option);
    }
    if (options.length === 0) {
      elVersion.innerHTML = '<option value="" disabled selected>暂无可用版本</option>';
      return;
    }
    elVersion.replaceChildren(...options);
    elVersion.value = elVersion.options[0].value;
  } catch (err) {
    elVersion.innerHTML = '<option value="" disabled selected>版本列表加载失败</option>';
    log(`版本列表加载失败: ${err.message}`);
  }
}

loadReleases();

// ── esptool ───────────────────────────────────────────────────────────────────

async function loadEsptool() {
  log("正在加载 esptool-js…");
  // 0.7.1 起才支持 ESP32-S31；更早的版本连上后报不认识的芯片。
  const mod = await import("https://esm.sh/esptool-js@0.7.1");
  return mod;
}


// ── Connect / Disconnect ──────────────────────────────────────────────────────

elConnect.addEventListener("click", async () => {
  if (connected && transport) {
    try { await transport.disconnect(); } catch {}
    connected = false;
    loader = null;
    transport = null;
    port = null;
    elConnect.textContent = "连接设备 (USB)";
    elFlash.disabled = true;
    setStatus("已断开连接");
    showProgress(false);
    log("串口已断开。");
    return;
  }

  try {
    const { ESPLoader, Transport } = await loadEsptool();
    port = await navigator.serial.requestPort({
      filters: [{ usbVendorId: 0x303a }],
    });
    transport = new Transport(port, true);
    const baudrate = Number(elBaud.value || 460800);
    const term = {
      clean() {},
      writeLine(data) { log(String(data)); },
      write(data) { const s = String(data).trim(); if (s) log(s); },
    };
    setStatus("正在连接设备 Bootloader…");
    loader = new ESPLoader({ transport, baudrate, terminal: term, debugLogging: false });
    const chip = await loader.main();
    connected = true;
    elConnect.textContent = "断开设备";
    elFlash.disabled = false;
    setStatus(`已连接: ${chip}`, 0);
    showProgress(true);
    log(`芯片识别成功: ${chip}`);
  } catch (err) {
    log(`连接失败: ${err?.message || err}`);
    setStatus("连接失败，请确认使用 USB 数据线直连并处于可下载状态");
    showProgress(false);
    try { await transport?.disconnect(); } catch {}
    connected = false;
    loader = null;
    transport = null;
  }
});

// ── Gather images ─────────────────────────────────────────────────────────────

// otadata 记录下次从哪个应用槽启动。官方固件 OTA 升级后可能在 ota_1 上运行，
// 只写 ota_0 设备仍会回到 ota_1，看上去像没刷进去。把 otadata 擦成全 0xFF，
// bootloader 就从 ota_0 启动。只影响启动选择，不动 NVS 里的配置。
const OTADATA_ADDR = 0xd000;
const OTADATA_SIZE = 0x2000;

async function gatherImages() {
  const files = [{ address: OTADATA_ADDR, data: new Uint8Array(OTADATA_SIZE).fill(0xff) }];

  // 本地文件优先（开发者展开了 details 且选了文件）
  if (elLocalDetails.open && elAppFile.files?.length) {
    const app = elAppFile.files[0];
    log(`读取本地应用固件: ${app.name} (${app.size} bytes)`);
    files.push({ address: 0x80000, data: new Uint8Array(await app.arrayBuffer()) });
    const res = elResFile.files?.[0];
    if (res) {
      log(`读取本地资源镜像: ${res.name} (${res.size} bytes)`);
      files.push({ address: 0xa80000, data: new Uint8Array(await res.arrayBuffer()) });
    }
    return files;
  }

  // 从 Release 下载
  const tag = elVersion.value;
  if (!tag) throw new Error("请先选择固件版本");
  const release = releaseAssets.get(tag);
  if (!release) throw new Error(`找不到版本 ${tag} 对应的固件文件`);
  log(`正在下载 ${BIN_NAME} (${tag})…`);
  const resp = await fetch(release.path, { cache: "no-cache" });
  if (!resp.ok) throw new Error(`下载失败 (${resp.status})`);
  const buf = await resp.arrayBuffer();
  log(`下载完成: ${buf.byteLength} bytes`);
  if (release.sha256) {
    const digest = await crypto.subtle.digest("SHA-256", buf);
    const hex = [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, "0")).join("");
    if (hex !== release.sha256) throw new Error("固件校验不通过（下载不完整或文件被改动），请刷新页面重试");
    log("SHA-256 校验通过。");
  }
  files.push({ address: 0x80000, data: new Uint8Array(buf) });
  return files;
}

// ── Flash ─────────────────────────────────────────────────────────────────────

elFlash.addEventListener("click", async () => {
  if (!connected || !loader) return;
  elFlash.disabled = true;
  elConnect.disabled = true;
  try {
    setStatus("正在准备固件镜像…", 2);
    const fileArray = await gatherImages();
    const totalBytes = fileArray.reduce((acc, f) => acc + f.data.length, 0);
    let doneBefore = 0;

    log("同时重置启动槽选择（otadata），刷完从新固件启动。");
    setStatus("开始擦除并写入 Flash（保留 NVS 配置）…", 5);
    await loader.writeFlash({
      fileArray,
      // 只写应用和 otadata，不碰 bootloader，镜像头里的 flash 参数原样保留
      flashSize: "keep",
      flashMode: "keep",
      flashFreq: "keep",
      eraseAll: false,
      compress: true,
      reportProgress(fileIndex, written, total) {
        if (written === total) doneBefore += total;
        const overall = Math.round(((doneBefore + (written === total ? 0 : written)) / totalBytes) * 100);
        setStatus(`正在烧录第 ${fileIndex + 1}/${fileArray.length} 段: ${Math.round((written / total) * 100)}%`, overall);
      },
    });
    setStatus("烧录完成，正在复位重启…", 100);
    log("全部写入并校验完成，正在重启设备…");
    await loader.after("hard_reset");
    setStatus("升级成功！设备已重启", 100);
    log("设备已重启。");
  } catch (err) {
    log(`烧录失败: ${err?.message || err}`);
    setStatus(`烧录失败: ${err?.message || err}`);
  } finally {
    elFlash.disabled = !connected;
    elConnect.disabled = false;
  }
});
