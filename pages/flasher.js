// WebSerial ESP32-S31 flasher for Valet E-Ink4 Plus using esptool-js.
// 固件来自站点里的 firmware/（部署 Pages 时从 GitHub Releases 拷过来，见
// tools/pages/fetch_firmware.py）。浏览器不能跨域下载 Release 附件，GitHub API
// 不登录也有每小时 60 次的限制，所以不在浏览器里直接访问 GitHub。

import { onLanguageChange, translate } from "./language.js?v=20261206-language-switch";
import {
  OFFICIAL_PARTITIONS, VALET_PARTITIONS, parsePartitions, partitionTableImage, sameLayout,
} from "./partition_table.js?v=20261208-valet-nvs";

const MANIFEST = "firmware/releases.json";
const BIN_NAME = "Metalio-E-Ink4-Plus.bin";
const PROJECT_NAME = "Metalio-E-Ink4-Plus";
const FULL_INSTALL_ADDR = 0x0;
const FLASH_SIZE = 16 * 1024 * 1024;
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
const elMode = document.getElementById("flash-mode");
const elModeNote = document.getElementById("flash-mode-note");
const elVersion = document.getElementById("flash-version");
const elLocalDetails = document.getElementById("local-files-details");
const elLocalFiles = document.getElementById("local-app-files");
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
let flashing = false;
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

function updateFlashButton() {
  const local = elMode.value === "keep" && elLocalDetails.open && elAppFile.files?.length;
  elFlash.disabled = !connected || flashing || (!elVersion.value && !local);
}

function renderReleaseList() {
  const full = elMode.value === "full";
  elLocalFiles.hidden = full;
  elModeNote.textContent = full
    ? translate("用于重装或恢复设备。刷入会清除 Wi-Fi 和助理等设备配置。", "Use this to reinstall or recover a device. Flashing clears Wi-Fi, assistant and other device settings.")
    : translate("适用于分区兼容的原厂固件和 Valet。保留 Wi-Fi 和助理配置。", "For a compatible factory or Valet partition layout. Keeps Wi-Fi and assistant settings.");
  const releases = [...releaseAssets.values()].filter(release => !full || release.full_install);
  if (!releases.length) {
    const placeholder = {
      loading: translate("正在加载版本列表…", "Loading firmware versions…"),
      empty: full ? translate("暂无完整安装包", "No full installation images available")
        : translate("暂无可用版本", "No firmware versions available"),
      error: translate("版本列表加载失败", "Could not load firmware versions"),
    }[releaseListState];
    const option = new Option(placeholder, "", true, true);
    option.disabled = true;
    elVersion.replaceChildren(option);
    updateFlashButton();
    return;
  }

  const selectedTag = elVersion.value;
  const options = releases.map((release) => {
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
  elVersion.value = releases.some(release => release.tag === selectedTag) ? selectedTag : options[0].value;
  updateFlashButton();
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
elMode.addEventListener("change", renderReleaseList);
elVersion.addEventListener("change", updateFlashButton);
elLocalDetails.addEventListener("toggle", updateFlashButton);
elAppFile.addEventListener("change", updateFlashButton);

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
    updateFlashButton();
    setStatus(`已连接：${chip}`, `Connected: ${chip}`, 0);
    showProgress(true);
    log("已验证 ESP32-S31 和 16 MB 闪存。", "Verified the ESP32-S31 and 16 MB of flash.");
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
  try {
    if (await device.detectFlashSize() !== "16MB") throw new Error("Unexpected flash size");
  } catch (error) {
    log(`闪存检查失败：${error.message}`, `Flash check failed: ${error.message}`);
    throw new FirmwareError("无法确认设备配有 16 MB 闪存，不能刷入。", "Could not verify that the device has 16 MB of flash.");
  }
}

async function verifyPartitionLayout(device) {
  let table;
  try {
    table = await readPartitionTable(device);
  } catch (error) {
    log(`读取分区表失败：${error.message}`, `Could not read the partition table: ${error.message}`);
    throw partitionMismatch();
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
  return table;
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
  return new FirmwareError("无法确认分区布局兼容，已停止保留配置刷写。", "Could not verify a compatible partition layout. Keep-settings flashing stopped.");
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

async function gatherImages(full) {
  const files = [];

  if (full) {
    const tag = elVersion.value;
    const asset = releaseAssets.get(tag)?.full_install;
    if (!asset) throw new FirmwareError("所选版本没有完整安装包。", "This version has no full installation image.");
    const data = new Uint8Array(await downloadImage(`Valet-${tag}-full-install.bin`, asset));
    if (data.length <= 0xae4000 || data.length > FLASH_SIZE || data[0x2000] !== 0xe9) {
      throw new FirmwareError("完整安装包格式不正确。", "The full installation image has an invalid format.");
    }
    return [{ address: FULL_INSTALL_ADDR, data }];
  }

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
  if (!connected || !loader || flashing) return;
  const full = elMode.value === "full";
  if (full && !window.confirm(translate(
    `请确认设备是 Metalio E-Ink4 Plus。完整安装 ${elVersion.value} 会清除 Wi-Fi、助理绑定等设备配置。确定开始刷写吗？`,
    `Confirm that this is a Metalio E-Ink4 Plus. A full install of ${elVersion.value} clears Wi-Fi, assistant pairings and other device settings. Start flashing?`,
  ))) return;
  flashing = true;
  updateFlashButton();
  elConnect.disabled = true;
  elMode.disabled = true;
  elVersion.disabled = true;
  try {
    let deviceTable = null;
    if (!full) {
      setStatus("正在检查设备分区布局…", "Checking the device partition layout…");
      deviceTable = await verifyPartitionLayout(loader);
    }
    setStatus("正在准备固件镜像…", "Preparing firmware images…", 2);
    const fileArray = await gatherImages(full);
    const { md5 } = await import("https://esm.sh/@noble/hashes@2.0.1/legacy.js");
    if (full) {
      setStatus("从 0x0 写入完整安装包（重置配置）…", "Writing the full image at 0x0. Device settings will be reset…", 5);
    } else {
      // Valet keeps its settings in its own NVS partition. Add it only to the exact official
      // layout: the new entry covers a gap that layout leaves unused, and nothing else moves.
      const entries = parsePartitions(deviceTable);
      if (sameLayout(entries, OFFICIAL_PARTITIONS)) {
        fileArray.push({ address: PARTITION_TABLE_ADDR, data: partitionTableImage(VALET_PARTITIONS, md5) });
        log("会在分区表里加上 Valet 配置分区，原有分区和数据不变。",
          "A Valet settings partition will be added to the partition table. Existing partitions and data stay as they are.");
      } else if (!sameLayout(entries, VALET_PARTITIONS)) {
        log("设备分区表不是官方布局，保持原样；Valet 设置继续存放在共享配置区。",
          "The partition table is not the official layout and is left as it is. Valet settings stay in the shared settings partition.");
      }
      // Write and verify the application and resources before changing the startup slot.
      fileArray.push({ address: OTADATA_ADDR, data: new Uint8Array(OTADATA_SIZE).fill(0xff) });
      log("最后会重置启动槽选择，让设备从新固件启动。", "The boot selection will be reset after writing the firmware.");
      setStatus("开始写入固件（保留设备配置）…", "Writing firmware. Device settings will be preserved…", 5);
    }
    const totalBytes = fileArray.reduce((acc, f) => acc + f.data.length, 0);
    let fileOffset = 0;
    let currentFile = 0;

    await loader.writeFlash({
      fileArray,
      // Preserve the flash parameters already recorded in the release images.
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
    setStatus("刷写成功，设备已重启。", "Flashing complete. Device restarted.", 100);
    log("设备已重启。", "Device restarted.");
  } catch (err) {
    const detail = err?.message || err;
    const zh = `烧录失败：${err instanceof FirmwareError ? err.zh : detail}`;
    const en = `Flashing failed: ${err instanceof FirmwareError ? err.en : detail}`;
    log(zh, en);
    setStatus(zh, en);
  } finally {
    flashing = false;
    elMode.disabled = false;
    elVersion.disabled = false;
    updateFlashButton();
    elConnect.disabled = false;
  }
});
