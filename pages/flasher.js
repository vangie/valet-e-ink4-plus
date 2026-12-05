// WebSerial ESP32-S31 flasher for Valet E-Ink4 Plus using esptool-js.
// Supports local .bin files (App @ 0x80000 + optional resources @ 0xa80000) or Release manifest URLs.

const elConnect = document.getElementById("btn-connect");
const elFlash = document.getElementById("btn-flash");
const elBaud = document.getElementById("flash-baud");
const elSource = document.getElementById("flash-source");
const elLocalBox = document.getElementById("local-files-box");
const elReleaseBox = document.getElementById("release-url-box");
const elAppFile = document.getElementById("file-app");
const elResFile = document.getElementById("file-res");
const elReleaseUrl = document.getElementById("release-url");
const elProgress = document.getElementById("flash-progress");
const elStatus = document.getElementById("flash-status");
const elLog = document.getElementById("flash-log");
const elClearLog = document.getElementById("btn-clear-log");
const elBrowserWarn = document.getElementById("webserial-warn");

let port = null;
let transport = null;
let loader = null;
let connected = false;

function log(msg) {
  const ts = new Date().toLocaleTimeString();
  elLog.textContent += `[${ts}] ${msg}\n`;
  elLog.scrollTop = elLog.scrollHeight;
}

function setStatus(text, pct = null) {
  elStatus.textContent = text;
  if (pct !== null) {
    elProgress.style.width = `${Math.max(0, Math.min(100, pct))}%`;
  }
}

if (!("serial" in navigator)) {
  elBrowserWarn.hidden = false;
  elConnect.disabled = true;
}

elSource.addEventListener("change", () => {
  const local = elSource.value === "local";
  elLocalBox.hidden = !local;
  elReleaseBox.hidden = local;
});

elClearLog.addEventListener("click", () => {
  elLog.textContent = "";
});

async function loadEsptool() {
  log("正在加载 esptool-js (支持 ESP32-S31)...");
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

elConnect.addEventListener("click", async () => {
  if (connected && transport) {
    try {
      await transport.disconnect();
    } catch {}
    connected = false;
    loader = null;
    transport = null;
    port = null;
    elConnect.textContent = "连接设备 (USB)";
    elFlash.disabled = true;
    setStatus("已断开连接", 0);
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
      write(data) {
        const s = String(data).trim();
        if (s) log(s);
      },
    };
    setStatus("正在连接 ESP32-S31 Bootloader...", 0);
    loader = new ESPLoader({
      transport,
      baudrate,
      terminal: term,
      debugLogging: false,
    });
    const chip = await loader.main();
    connected = true;
    elConnect.textContent = "断开设备";
    elFlash.disabled = false;
    setStatus(`已连接: ${chip}`, 0);
    log(`芯片识别成功: ${chip}`);
  } catch (err) {
    log(`连接失败: ${err?.message || err}`);
    setStatus("连接失败，请确认使用 USB 数据线直连并处于可下载状态");
    try { await transport?.disconnect(); } catch {}
    connected = false;
    loader = null;
    transport = null;
  }
});

async function gatherImages() {
  const files = [];
  if (elSource.value === "local") {
    const app = elAppFile.files?.[0];
    if (!app) throw new Error("请先选择 Metalio-E-Ink4-Plus.bin 固件文件");
    log(`读取本地应用固件: ${app.name} (${app.size} bytes)`);
    files.push({ address: 0x80000, data: toBinaryString(await app.arrayBuffer()) });
    const res = elResFile.files?.[0];
    if (res) {
      log(`读取本地资源镜像: ${res.name} (${res.size} bytes)`);
      files.push({ address: 0xa80000, data: toBinaryString(await res.arrayBuffer()) });
    }
    return files;
  }

  const base = elReleaseUrl.value.trim().replace(/\/+$/, "");
  if (!base) throw new Error("请填写固件下载地址前缀");
  const appUrl = `${base}/Metalio-E-Ink4-Plus.bin`;
  log(`正在下载应用固件: ${appUrl}`);
  const appResp = await fetch(appUrl);
  if (!appResp.ok) throw new Error(`下载失败 (${appResp.status}): ${appUrl}`);
  const appBuf = await appResp.arrayBuffer();
  log(`下载完成: ${appBuf.byteLength} bytes`);
  files.push({ address: 0x80000, data: toBinaryString(appBuf) });

  const withRes = document.getElementById("chk-with-res")?.checked;
  if (withRes) {
    const resUrl = `${base}/resources.bin`;
    log(`正在下载资源镜像: ${resUrl}`);
    const resResp = await fetch(resUrl);
    if (!resResp.ok) throw new Error(`资源下载失败 (${resResp.status}): ${resUrl}`);
    const resBuf = await resResp.arrayBuffer();
    log(`资源下载完成: ${resBuf.byteLength} bytes`);
    files.push({ address: 0xa80000, data: toBinaryString(resBuf) });
  }
  return files;
}

elFlash.addEventListener("click", async () => {
  if (!connected || !loader) return;
  elFlash.disabled = true;
  elConnect.disabled = true;
  try {
    setStatus("正在准备固件镜像...", 2);
    const fileArray = await gatherImages();
    const totalBytes = fileArray.reduce((acc, f) => acc + f.data.length, 0);
    let doneBefore = 0;

    setStatus("开始擦除并写入 Flash（保留 NVS 配置）...", 5);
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
    setStatus("烧录完成，正在复位重启...", 100);
    log("全部写入并校验完成，正在重启设备...");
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
