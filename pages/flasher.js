// WebSerial ESP32-S3 flasher for Valet E-Ink4 Plus using esptool-js.
// Downloads firmware from a selected GitHub Release, or from local files for developers.

const REPO = "vangie/valet-e-ink4-plus";
const RELEASES_API = `https://api.github.com/repos/${REPO}/releases`;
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
// Map tag name → download URL for the .bin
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
}

elClearLog.addEventListener("click", () => {
  elLog.textContent = "";
});

// ── Release list ──────────────────────────────────────────────────────────────

async function loadReleases() {
  elVersion.innerHTML = '<option value="" disabled selected>正在加载版本列表…</option>';
  try {
    const resp = await fetch(RELEASES_API, {
      headers: { Accept: "application/vnd.github+json" },
    });
    if (!resp.ok) throw new Error(`GitHub API ${resp.status}`);
    const releases = await resp.json();
    const options = [];
    for (const r of releases) {
      const asset = r.assets?.find((a) => a.name === BIN_NAME);
      if (!asset) continue;
      releaseAssets.set(r.tag_name, asset.browser_download_url);
      const label = r.tag_name === "latest-build"
        ? (r.name || "最新构建")
        : `${r.name || r.tag_name}${r.prerelease ? " · 预览版" : ""}`;
      options.push(`<option value="${r.tag_name}">${label}</option>`);
    }
    if (options.length === 0) {
      elVersion.innerHTML = '<option value="" disabled selected>暂无可用版本</option>';
      return;
    }
    elVersion.innerHTML = options.join("");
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
  const mod = await import("https://esm.sh/esptool-js@0.5.4");
  return mod;
}

function toBinaryString(arrayBuffer) {
  const bytes = new Uint8Array(arrayBuffer);
  const chunkSize = 0x8000;
  let result = "";
  for (let i = 0; i < bytes.length; i += chunkSize) {
    result += String.fromCharCode.apply(null, bytes.subarray(i, i + chunkSize));
  }
  return result;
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
    setStatus("正在连接 ESP32-S3 Bootloader…");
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

async function gatherImages() {
  const files = [];

  // 本地文件优先（开发者展开了 details 且选了文件）
  if (elLocalDetails.open && elAppFile.files?.length) {
    const app = elAppFile.files[0];
    log(`读取本地应用固件: ${app.name} (${app.size} bytes)`);
    files.push({ address: 0x80000, data: toBinaryString(await app.arrayBuffer()) });
    const res = elResFile.files?.[0];
    if (res) {
      log(`读取本地资源镜像: ${res.name} (${res.size} bytes)`);
      files.push({ address: 0xa80000, data: toBinaryString(await res.arrayBuffer()) });
    }
    return files;
  }

  // 从 Release 下载
  const tag = elVersion.value;
  if (!tag) throw new Error("请先选择固件版本");
  const url = releaseAssets.get(tag);
  if (!url) throw new Error(`找不到版本 ${tag} 对应的固件文件`);
  log(`正在下载 ${BIN_NAME} (${tag})…`);
  const resp = await fetch(url);
  if (!resp.ok) throw new Error(`下载失败 (${resp.status}): ${url}`);
  const buf = await resp.arrayBuffer();
  log(`下载完成: ${buf.byteLength} bytes`);
  files.push({ address: 0x80000, data: toBinaryString(buf) });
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

    setStatus("开始擦除并写入 Flash（保留 NVS 配置）…", 5);
    await loader.writeFlash({
      fileArray,
      flashSize: "16MB",
      flashMode: "dio",
      flashFreq: "80m",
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
