// The web flasher builds the Valet partition table itself; it must match the one
// ESP-IDF generates from partitions/16m.csv byte for byte.
//   node tools/tests/partition_table_test.mjs <valet partition-table.bin> [<official partition-table.bin>]
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";
import {
  OFFICIAL_PARTITIONS, VALET_PARTITIONS, parsePartitions, partitionTableImage, sameLayout,
} from "../../pages/partition_table.js";

const md5 = (bytes) => new Uint8Array(createHash("md5").update(bytes).digest());
const [valetPath, officialPath] = process.argv.slice(2);
assert.ok(valetPath, "pass the built partition-table.bin");

const built = new Uint8Array(readFileSync(valetPath));
const image = partitionTableImage(VALET_PARTITIONS, md5);
assert.deepEqual(image.subarray(0, built.length), built, "generated table differs from the build");
assert.ok(image.subarray(built.length).every((b) => b === 0xff), "padding must stay erased");
assert.ok(sameLayout(parsePartitions(built), VALET_PARTITIONS));
assert.ok(!sameLayout(parsePartitions(built), OFFICIAL_PARTITIONS));

if (officialPath) {
  const official = new Uint8Array(readFileSync(officialPath));
  assert.ok(sameLayout(parsePartitions(official), OFFICIAL_PARTITIONS), "official layout changed upstream");
  assert.deepEqual(partitionTableImage(OFFICIAL_PARTITIONS, md5).subarray(0, official.length), official);
}

// A table with anything else in the gap is neither layout.
const foreign = VALET_PARTITIONS.map((p) => (p[0] === "valet" ? ["other", 1, 0x81, 0x74000, 0x8000] : p));
assert.ok(!sameLayout(parsePartitions(partitionTableImage(foreign, md5)), VALET_PARTITIONS));
assert.ok(!sameLayout(parsePartitions(partitionTableImage(foreign, md5)), OFFICIAL_PARTITIONS));
console.log(`Partition table: generated image matches the build${officialPath ? " and the official 2.0.89 table" : ""} PASS`);
