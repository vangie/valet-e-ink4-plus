// WebSerial ESP32-S31 flasher for Valet E-Ink4 Plus using esptool-js.
// 固件来自站点里的 firmware/（部署 Pages 时从 GitHub Releases 拷过来，见
// tools/pages/fetch_firmware.py）。浏览器不能跨域下载 Release 附件，GitHub API
// 不登录也有每小时 60 次的限制，所以不在浏览器里直接访问 GitHub。

import { onLanguageChange, translate } from "./language.js?v=20261206-language-switch";

const MANIFEST = "firmware/releases.json";
const BIN_NAME = "Metalio-E-Ink4-Plus.bin";
const PROJECT_NAME = "Metalio-E-Ink4-Plus";
const PARTITION_TABLE_ADDR = 0x8000;
const OTADATA_ADDR = 0xd000;
const OTADATA_SIZE = 0x2000;
const APP_ADDR = 0x80000;
const APP_SIZE = 5 * 1024 * 1024;
const RESOURCES_ADDR = 0xa80000;
const RESOURCES_SIZE = 400 * 1024;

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
const logEntries = [];
let status = ["等待连接设备…", "Waiting for a device…"];
let releaseListState = "loading";

function formatLog({ time, zh, en }) {
  const message = translate(zh, en);
  return time ? `[${time.toLocaleTimeString(document.documentElement.lang)}] ${message}\n` : `${message}\n`;
}

function log(zh, en = zh, time = new Date()) {
  const entry = { time, zh, en };
  logEntries.push(entry);
  elLog.append(formatLog(entry));
  elLog.scrollTop = elLog.scrollHeight;
}

function renderStatus() {
  elConnect.textContent = connected ? translate("断开设备", "Disconnect device") : translate("连接设备 (USB)", "Connect device (USB)");
  elStatus.textContent = translate(...status);
}

function setStatus(zh, en, pct = null) {
  status = [zh, en];
  renderStatus();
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
  logEntries.length = 0;
  elLog.textContent = "";
});
elLog.textContent = "";
log("准备就绪：请先通过 USB-C 数据线连接设备，然后点击「连接设备 (USB)」。",
  "Ready. Connect your device with a USB-C data cable, then click “Connect device (USB).”", null);

// ── Release list ──────────────────────────────────────────────────────────────

function renderReleaseList() {
  if (!releaseAssets.size) {
    const placeholder = {
      loading: translate("正在加载版本列表…", "Loading firmware versions…"),
      empty: translate("暂无可用版本", "No firmware versions available"),
      error: translate("版本列表加载失败", "Could not load firmware versions"),
    }[releaseListState];
    const option = new Option(placeholder, "", true, true);
    option.disabled = true;
    elVersion.replaceChildren(option);
    return;
  }

  const selectedTag = elVersion.value;
  const options = [...releaseAssets.values()].map((release) => {
    if (release.rolling) {
      const build = release.name.match(/\(main @ [a-f0-9]+\)$/i)?.[0];
      const suffix = build ? ` ${build}` : "";
      return new Option(`${translate("最新构建", "Latest build")}${suffix}`, release.tag);
    }
    const name = translate(release.name, `Valet ${release.tag}`);
    const preview = release.prerelease ? translate(" · 预览版", " · Preview") : "";
    return new Option(name + preview, release.tag);
  });
  elVersion.replaceChildren(...options);
  elVersion.value = releaseAssets.has(selectedTag) ? selectedTag : options[0].value;
}

async function loadReleases() {
  try {
    const resp = await fetch(MANIFEST, { cache: "no-cache" });
    if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
    const releases = await resp.json();
    for (const r of releases) {
      releaseAssets.set(r.tag, r);
    }
    releaseListState = "empty";
  } catch (err) {
    releaseListState = "error";
    log(`版本列表加载失败：${err.message}`, `Could not load firmware versions: ${err.message}`);
  }
  renderReleaseList();
}

onLanguageChange(() => {
  renderStatus();
  renderReleaseList();
  elLog.textContent = logEntries.map(formatLog).join("");
  elLog.scrollTop = elLog.scrollHeight;
});
loadReleases();

// ── esptool ───────────────────────────────────────────────────────────────────

async function loadEsptool() {
  log("正在加载 esptool-js…", "Loading esptool-js…");
  // 0.7.1 起才支持 ESP32-S31；更早的版本连上后报不认识的芯片。
  const mod = await import("https://esm.sh/esptool-js@0.7.1");
  return mod;
}


// ── Connect / Disconnect ──────────────────────────────────────────────────────

elConnect.addEventListener("click", async () => {
  elConnect.disabled = true;
  try {
    if (connected && transport) {
      try { await transport.disconnect(); } catch {}
      connected = false;
      loader = null;
      transport = null;
      port = null;
      elFlash.disabled = true;
      setStatus("已断开连接", "Device disconnected");
      showProgress(false);
      log("串口已断开。", "Serial port disconnected.");
      return;
    }

    const filters = [{ usbVendorId: 0x303a, usbProductId: 0x1001 }];
    const allowed = (await navigator.serial.getPorts()).filter((device) => {
      const { usbVendorId, usbProductId } = device.getInfo();
      return usbVendorId === filters[0].usbVendorId && usbProductId === filters[0].usbProductId;
    });
    port = allowed.length === 1 ? allowed[0] : await navigator.serial.requestPort({ filters });
    const { ESPLoader, Transport } = await loadEsptool();
    transport = new Transport(port, true);
    const baudrate = Number(elBaud.value || 460800);
    const term = {
      clean() {},
      writeLine(data) { log(String(data)); },
      write(data) { const s = String(data).trim(); if (s) log(s); },
    };
    setStatus("正在连接设备 Bootloader…", "Connecting to the device bootloader…");
    // One erased partition-table sector can exceed Chrome's default serial buffer.
    loader = new ESPLoader({ transport, baudrate, serialOptions: { bufferSize: 65536 }, terminal: term, debugLogging: false });
    const chip = await loader.main();
    await verifyDevice(loader, chip);
    connected = true;
    elFlash.disabled = false;
    setStatus(`已连接：${chip}`, `Connected: ${chip}`, 0);
    showProgress(true);
    log("ESP32-S31、16 MB 闪存和刷写分区布局均已验证。", "Verified the ESP32-S31, 16 MB of flash, and the partition layout.");
  } catch (err) {
    const detail = err?.message || err;
    log(`连接失败：${detail}`, `Connection failed: ${detail}`);
    if (err instanceof FirmwareError) setStatus(err.zh, err.en);
    else setStatus("连接失败，请确认使用 USB 数据线直连并处于可下载状态", "Connection failed. Connect directly with a USB data cable and check that the device is in download mode.");
    showProgress(false);
    try { await transport?.disconnect(); } catch {}
    connected = false;
    loader = null;
    transport = null;
    port = null;
    elFlash.disabled = true;
  } finally {
    elConnect.disabled = false;
  }
});

// ── Gather images ─────────────────────────────────────────────────────────────

// otadata 记录下次从哪个应用槽启动。官方固件 OTA 升级后可能在 ota_1 上运行，
// 只写 ota_0 设备仍会回到 ota_1，看上去像没刷进去。把 otadata 擦成全 0xFF，
// bootloader 就从 ota_0 启动。只影响启动选择，不动 NVS 里的配置。
class FirmwareError extends Error {
  constructor(zh, en) {
    super(translate(zh, en));
    this.zh = zh;
    this.en = en;
  }
}

async function verifyDevice(device, chip) {
  if (device.chip?.CHIP_NAME !== "ESP32-S31") {
    throw new FirmwareError(`检测到 ${chip}，此固件仅支持 ESP32-S31，不能刷入。`, `Detected ${chip}. This firmware requires an ESP32-S31.`);
  }
  let table;
  try {
    if (await device.detectFlashSize() !== "16MB") throw new Error("Unexpected flash size");
    table = await readPartitionTable(device);
  } catch (error) {
    log(`读取闪存失败：${error.message}`, `Could not read flash: ${error.message}`);
    throw new FirmwareError("无法确认设备的闪存或分区布局，刷写已禁用。", "Could not verify the device flash or partition layout. Flashing is disabled.");
  }
  // Validate every destination before allowing a write, and reject a layout
  // where another partition overlaps any of those destinations.
  const expected = [
    [1, 0, OTADATA_ADDR, OTADATA_SIZE],
    [0, 0x10, APP_ADDR, APP_SIZE],
    [1, 0x82, RESOURCES_ADDR, RESOURCES_SIZE],
  ];
  const view = new DataView(table.buffer, table.byteOffset, table.byteLength);
  const matched = new Set();
  for (let i = 0; i + 32 <= view.byteLength && view.getUint16(i, true) === 0x50aa; i += 32) {
    const start = view.getUint32(i + 4, true);
    const size = view.getUint32(i + 8, true);
    for (const entry of expected) {
      const [type, subtype, address, length] = entry;
      if (start >= address + length || start + size <= address) continue;
      if (matched.has(entry) || view.getUint8(i + 2) !== type || view.getUint8(i + 3) !== subtype ||
          start !== address || size !== length || view.getUint32(i + 28, true) !== 0) {
        throw partitionMismatch();
      }
      matched.add(entry);
    }
  }
  if (matched.size !== expected.length) throw partitionMismatch();
}

async function readPartitionTable(device) {
  // Match the esptool stub protocol: sector-sized packets and a bounded window.
  const words = (...values) => {
    const view = new DataView(new ArrayBuffer(values.length * 4));
    values.forEach((value, i) => view.setUint32(i * 4, value, true));
    return new Uint8Array(view.buffer);
  };
  const size = 0xc00;
  await device.checkCommand("read partition table", device.ESP_READ_FLASH, words(PARTITION_TABLE_ADDR, size, 0x1000, 64));
  // A SLIP frame made up mostly of erased flash can arrive in multiple USB
  // chunks. Ignore empty delimiters while keeping a deadline for the read.
  const nextFrame = async () => {
    const deadline = Date.now() + 5000;
    while (Date.now() < deadline) {
      const frame = await device.transport.read(deadline - Date.now());
      if (frame.length) return frame;
    }
    throw new Error("No flash data received");
  };
  const table = await nextFrame();
  if (table.length !== size) throw new Error("Unexpected partition table size");
  await device.transport.write(words(size));
  const digest = await nextFrame();
  const { md5 } = await import("https://esm.sh/@noble/hashes@2.0.1/legacy.js");
  if (digest.length !== 16 || toHex(digest) !== toHex(md5(table))) throw new Error("Partition table digest mismatch");
  return table;
}

function partitionMismatch() {
  return new FirmwareError("设备的分区布局不匹配，刷写已禁用。", "The device partition layout does not match. Flashing is disabled.");
}

function checkedApp(buffer) {
  const data = new Uint8Array(buffer);
  const descriptor = new DataView(buffer);
  const project = new TextDecoder().decode(data.subarray(0x50, 0x70)).split("\0", 1)[0];
  if (data.length < 0x70 || data.length > APP_SIZE || data[0] !== 0xe9 ||
      descriptor.getUint16(12, true) !== 32 || descriptor.getUint32(0x20, true) !== 0xabcd5432 || project !== PROJECT_NAME) {
    throw new FirmwareError("这不是可写入 Metalio E-Ink4 Plus 的应用固件。", "This is not a compatible Metalio E-Ink4 Plus application image.");
  }
  return { address: APP_ADDR, data };
}

function checkedResources(buffer) {
  const data = new Uint8Array(buffer);
  if (data.length < 32 || data.length > RESOURCES_SIZE || new TextDecoder().decode(data.subarray(0, 4)) !== "MMAP") {
    throw new FirmwareError("这不是有效的 Metalio 资源镜像。", "This is not a valid Metalio resource image.");
  }
  return { address: RESOURCES_ADDR, data };
}

async function downloadImage(name, asset) {
  log(`正在下载 ${name}…`, `Downloading ${name}…`);
  const resp = await fetch(asset.path, { cache: "no-cache" });
  if (!resp.ok) throw new FirmwareError(`下载失败 (${resp.status})`, `Download failed (${resp.status})`);
  const buf = await resp.arrayBuffer();
  const digest = await crypto.subtle.digest("SHA-256", buf);
  if (buf.byteLength !== asset.size || toHex(new Uint8Array(digest)) !== asset.sha256) {
    throw new FirmwareError(`${name} 校验不通过，请刷新页面重试。`, `${name} checksum mismatch. Refresh the page and try again.`);
  }
  log(`${name}：SHA-256 校验通过。`, `${name}: SHA-256 verification passed.`);
  return buf;
}

async function gatherImages() {
  const files = [];

  // 本地文件优先（开发者展开了 details 且选了文件）
  if (elLocalDetails.open && elAppFile.files?.length) {
    const app = elAppFile.files[0];
    log(`读取本地应用固件：${app.name}（${app.size} 字节）`, `Reading local application firmware: ${app.name} (${app.size} bytes)`);
    files.push(checkedApp(await app.arrayBuffer()));
    const res = elResFile.files?.[0];
    if (res) {
      log(`读取本地资源镜像：${res.name}（${res.size} 字节）`, `Reading local resource image: ${res.name} (${res.size} bytes)`);
      files.push(checkedResources(await res.arrayBuffer()));
    }
    return files;
  }

  // 从 Release 下载
  const tag = elVersion.value;
  if (!tag) throw new FirmwareError("请先选择固件版本", "Select a firmware version first");
  const release = releaseAssets.get(tag);
  if (!release) throw new FirmwareError(`找不到版本 ${tag} 对应的固件文件`, `No firmware file found for ${tag}`);
  const [app, resources] = await Promise.all([
    downloadImage(`${BIN_NAME} (${tag})`, release),
    release.resources && downloadImage(`resources.bin (${tag})`, release.resources),
  ]);
  files.push(checkedApp(app));
  if (resources) files.push(checkedResources(resources));
  return files;
}

const toHex = (bytes) => Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");

// ── Flash ─────────────────────────────────────────────────────────────────────

elFlash.addEventListener("click", async () => {
  if (!connected || !loader) return;
  elFlash.disabled = true;
  elConnect.disabled = true;
  try {
    setStatus("正在准备固件镜像…", "Preparing firmware images…", 2);
    const fileArray = await gatherImages();
    const { md5 } = await import("https://esm.sh/@noble/hashes@2.0.1/legacy.js");
    // Write and verify all firmware images before changing the startup slot.
    fileArray.push({ address: OTADATA_ADDR, data: new Uint8Array(OTADATA_SIZE).fill(0xff) });
    const totalBytes = fileArray.reduce((acc, f) => acc + f.data.length, 0);
    let fileOffset = 0;
    let currentFile = 0;

    log("同时重置启动槽选择（otadata），刷完从新固件启动。", "Resetting the boot partition selection (otadata) so the device starts the new firmware.");
    setStatus("开始擦除并写入 Flash（保留 NVS 配置）…", "Erasing and writing flash. Device settings are preserved…", 5);
    await loader.writeFlash({
      fileArray,
      // 只写应用和 otadata，不碰 bootloader，镜像头里的 flash 参数原样保留
      flashSize: "keep",
      flashMode: "keep",
      flashFreq: "keep",
      eraseAll: false,
      compress: true,
      calculateMD5Hash: (data) => toHex(md5(data)),
      reportProgress(fileIndex, written, total) {
        while (currentFile < fileIndex) fileOffset += fileArray[currentFile++].data.length;
        const fraction = written / total;
        const overall = 5 + ((fileOffset + fraction * fileArray[fileIndex].data.length) / totalBytes) * 94;
        const part = `${fileIndex + 1}/${fileArray.length}`;
        const percent = Math.round(fraction * 100);
        setStatus(`正在烧录第 ${part} 段：${percent}%`, `Flashing part ${part}: ${percent}%`, overall);
      },
    });
    setStatus("烧录完成，正在复位重启…", "Flashing complete. Restarting device…", 100);
    log("全部写入并校验完成，正在重启设备…", "All images written and verified. Restarting device…");
    await loader.after("hard_reset");
    setStatus("升级成功！设备已重启", "Update complete. Device restarted.", 100);
    log("设备已重启。", "Device restarted.");
  } catch (err) {
    const detail = err?.message || err;
    const zh = `烧录失败：${err instanceof FirmwareError ? err.zh : detail}`;
    const en = `Flashing failed: ${err instanceof FirmwareError ? err.en : detail}`;
    log(zh, en);
    setStatus(zh, en);
  } finally {
    elFlash.disabled = !connected;
    elConnect.disabled = false;
  }
});
