// Partition tables for Metalio E-Ink4 Plus (partitions/16m.csv).
// Valet adds one NVS partition, "valet", in the unused gap between "model" and
// "ota_0"; every other entry is the official 2.0.89 layout. Keep-settings flashing
// installs the Valet table only on a device whose table is exactly the official one.

// [label, type, subtype, offset, size]
export const VALET_PARTITIONS = [
  ["nvs", 1, 0x02, 0x9000, 0x4000],
  ["otadata", 1, 0x00, 0xd000, 0x2000],
  ["phy_init", 1, 0x01, 0xf000, 0x1000],
  ["model", 1, 0x82, 0x10000, 0x64000],
  ["valet", 1, 0x02, 0x74000, 0x8000],
  ["ota_0", 0, 0x10, 0x80000, 0x500000],
  ["ota_1", 0, 0x11, 0x580000, 0x500000],
  ["resources", 1, 0x82, 0xa80000, 0x64000],
  ["font_data", 1, 0x40, 0xae4000, 0x500000],
  ["coredump", 1, 0x03, 0xfe4000, 0x10000],
];

export const OFFICIAL_PARTITIONS = VALET_PARTITIONS.filter(([label]) => label !== "valet");

export const PARTITION_TABLE_SECTOR = 0x1000;

/** Entries of a partition table image, stopping at the first slot that is not a partition. */
export function parsePartitions(table) {
  const view = new DataView(table.buffer, table.byteOffset, table.byteLength);
  const entries = [];
  for (let i = 0; i + 32 <= view.byteLength && view.getUint16(i, true) === 0x50aa; i += 32) {
    const raw = table.subarray(i + 12, i + 28);
    const end = raw.indexOf(0);
    const label = new TextDecoder().decode(end < 0 ? raw : raw.subarray(0, end));
    entries.push({
      label,
      type: view.getUint8(i + 2),
      subtype: view.getUint8(i + 3),
      offset: view.getUint32(i + 4, true),
      size: view.getUint32(i + 8, true),
      flags: view.getUint32(i + 28, true),
    });
  }
  return entries;
}

/** True when `entries` (from parsePartitions) is exactly `layout`. */
export function sameLayout(entries, layout) {
  return entries.length === layout.length && layout.every(([label, type, subtype, offset, size], i) => {
    const e = entries[i];
    return e.label === label && e.type === type && e.subtype === subtype && e.offset === offset &&
      e.size === size && e.flags === 0;
  });
}

/**
 * Binary image of a partition table as ESP-IDF's gen_esp32part.py writes it, padded
 * with 0xFF to one flash sector: 32-byte entries, then an MD5 entry over them.
 */
export function partitionTableImage(layout, md5) {
  const image = new Uint8Array(PARTITION_TABLE_SECTOR).fill(0xff);
  const view = new DataView(image.buffer);
  layout.forEach(([label, type, subtype, offset, size], i) => {
    const at = i * 32;
    view.setUint16(at, 0x50aa, true);
    view.setUint8(at + 2, type);
    view.setUint8(at + 3, subtype);
    view.setUint32(at + 4, offset, true);
    view.setUint32(at + 8, size, true);
    image.fill(0, at + 12, at + 28);
    image.set(new TextEncoder().encode(label), at + 12);
    view.setUint32(at + 28, 0, true);
  });
  const end = layout.length * 32;
  image[end] = 0xeb;
  image[end + 1] = 0xeb;
  image.set(md5(image.subarray(0, end)), end + 16);
  return image;
}
