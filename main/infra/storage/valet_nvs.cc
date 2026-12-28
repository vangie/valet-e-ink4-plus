#include "valet_nvs.h"

#include "sdkconfig.h"

#include <cstdlib>
#include <cstring>
#include <esp_core_dump.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_partition.h>
#include <nvs_flash.h>

namespace {

constexpr const char* kTag = "ValetNvs";
bool s_mounted = false;
unsigned s_routed = 0;  // bit i: kValetNamespaces[i] lives in the Valet partition

// Namespaces only Valet writes. valet_assist holds the assistant list that used to
// sit in the official chat_cloud namespace.
constexpr const char* kValetNamespaces[] = {
    "passport_muse", "proxy", "valet_lib", "valet_identity", "weread", "valet_assist", "valet_place",
};
// New namespaces that never lived in the shared partition: nothing to move, always in the Valet one.
constexpr const char* kValetOnly[] = {"valet_place"};

// Valet keys inside an official namespace; the rest of that namespace stays put.
constexpr const char* kAssistantKeys[] = {"assistants_v1", "agent_url", "agent_code", "agent_backend", nullptr};

struct Move {
    const char* from;          // namespace in the shared partition
    const char* to;            // namespace in the Valet partition
    const char* const* keys;   // null-terminated list; nullptr moves the whole namespace
};

constexpr Move kMoves[] = {
    {"passport_muse", "passport_muse", nullptr},
    {"proxy", "proxy", nullptr},
    {"valet_lib", "valet_lib", nullptr},
    {"valet_identity", "valet_identity", nullptr},
    {"weread", "weread", nullptr},
    {"chat_cloud", "valet_assist", kAssistantKeys},
};

int ValetNamespaceIndex(const char* ns) {
    for (size_t i = 0; i < sizeof(kValetNamespaces) / sizeof(kValetNamespaces[0]); ++i) {
        if (std::strcmp(kValetNamespaces[i], ns) == 0) return static_cast<int>(i);
    }
    return -1;
}

bool Listed(const char* const* keys, const char* key) {
    if (keys == nullptr) return true;
    for (; *keys; ++keys) {
        if (std::strcmp(*keys, key) == 0) return true;
    }
    return false;
}

template <typename T>
esp_err_t CopyScalar(nvs_handle_t src, nvs_handle_t dst, const char* key,
                     esp_err_t (*get)(nvs_handle_t, const char*, T*), esp_err_t (*set)(nvs_handle_t, const char*, T)) {
    T value{};
    esp_err_t err = get(src, key, &value);
    return err == ESP_OK ? set(dst, key, value) : err;
}

esp_err_t CopyKey(nvs_handle_t src, nvs_handle_t dst, const char* key, nvs_type_t type) {
    switch (type) {
        case NVS_TYPE_U8: return CopyScalar<uint8_t>(src, dst, key, nvs_get_u8, nvs_set_u8);
        case NVS_TYPE_I8: return CopyScalar<int8_t>(src, dst, key, nvs_get_i8, nvs_set_i8);
        case NVS_TYPE_U16: return CopyScalar<uint16_t>(src, dst, key, nvs_get_u16, nvs_set_u16);
        case NVS_TYPE_I16: return CopyScalar<int16_t>(src, dst, key, nvs_get_i16, nvs_set_i16);
        case NVS_TYPE_U32: return CopyScalar<uint32_t>(src, dst, key, nvs_get_u32, nvs_set_u32);
        case NVS_TYPE_I32: return CopyScalar<int32_t>(src, dst, key, nvs_get_i32, nvs_set_i32);
        case NVS_TYPE_U64: return CopyScalar<uint64_t>(src, dst, key, nvs_get_u64, nvs_set_u64);
        case NVS_TYPE_I64: return CopyScalar<int64_t>(src, dst, key, nvs_get_i64, nvs_set_i64);
        case NVS_TYPE_STR:
        case NVS_TYPE_BLOB: {
            const bool str = type == NVS_TYPE_STR;
            size_t size = 0;
            esp_err_t err = str ? nvs_get_str(src, key, nullptr, &size) : nvs_get_blob(src, key, nullptr, &size);
            if (err != ESP_OK) return err;
            void* data = std::malloc(size ? size : 1);
            if (data == nullptr) return ESP_ERR_NO_MEM;
            err = str ? nvs_get_str(src, key, static_cast<char*>(data), &size) : nvs_get_blob(src, key, data, &size);
            if (err == ESP_OK) {
                err = str ? nvs_set_str(dst, key, static_cast<const char*>(data)) : nvs_set_blob(dst, key, data, size);
            }
            std::memset(data, 0, size);  // pairing secrets
            std::free(data);
            return err;
        }
        default:
            return ESP_ERR_NOT_SUPPORTED;
    }
}

// Copy, commit, then erase the source. A key already in the Valet partition wins:
// that is a move cut short by a power loss, or data written after the move.
// Returns true when nothing of this namespace is left in the shared partition.
bool MoveNamespace(const Move& move) {
    struct Entry {
        char key[NVS_KEY_NAME_MAX_SIZE];
        nvs_type_t type;
    };
    Entry entries[48];
    size_t count = 0;
    bool more = false;  // more entries than the buffer: copy, but keep reading the shared copy
    nvs_iterator_t it = nullptr;
    for (esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, move.from, NVS_TYPE_ANY, &it); err == ESP_OK;
         err = nvs_entry_next(&it)) {
        nvs_entry_info_t info;
        if (nvs_entry_info(it, &info) != ESP_OK || !Listed(move.keys, info.key)) continue;
        if (count == sizeof(entries) / sizeof(entries[0])) {
            more = true;
            break;
        }
        std::memcpy(entries[count].key, info.key, sizeof(entries[count].key));
        entries[count].type = info.type;
        ++count;
    }
    nvs_release_iterator(it);
    if (count == 0) return true;

    nvs_handle_t src = 0;
    nvs_handle_t dst = 0;
    if (nvs_open(move.from, NVS_READWRITE, &src) != ESP_OK) return false;
    if (nvs_open_from_partition(kValetNvsPartition, move.to, NVS_READWRITE, &dst) != ESP_OK) {
        nvs_close(src);
        return false;
    }
    size_t copied = 0;
    bool ok = true;
    for (size_t i = 0; i < count && ok; ++i) {
        nvs_type_t existing;
        if (nvs_find_key(dst, entries[i].key, &existing) == ESP_OK) continue;
        const esp_err_t err = CopyKey(src, dst, entries[i].key, entries[i].type);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "operation=move ns=%s key=%s type=%d code=0x%x", move.from, entries[i].key,
                     int(entries[i].type), unsigned(err));
            ok = false;
        }
        ++copied;
    }
    ok = ok && nvs_commit(dst) == ESP_OK;
    if (ok && !more) {
        for (size_t i = 0; i < count; ++i) (void)nvs_erase_key(src, entries[i].key);
        ok = nvs_commit(src) == ESP_OK;
    }
    nvs_close(dst);
    nvs_close(src);
    ESP_LOGW(kTag, "operation=move ns=%s to=%s keys=%u copied=%u result=%s", move.from, move.to, unsigned(count),
             unsigned(copied), ok ? (more ? "partial" : "ok") : "kept_in_shared");
    return ok && !more;
}

void LogUsage(const char* part) {
    nvs_stats_t stats{};
    if (nvs_get_stats(part, &stats) == ESP_OK) {
        ESP_LOGW(kTag, "operation=usage partition=%s used=%u free=%u total=%u", part, unsigned(stats.used_entries),
                 unsigned(stats.free_entries), unsigned(stats.total_entries));
    }
}

}  // namespace

// Copy every key of `from` into `to` in the shared partition; keys already in `to` win.
// Returns the number of keys copied, or -1 when `from` could not be read.
int ValetNvsCopySharedNamespace(const char* from, const char* to) {
    nvs_handle_t src = 0;
    if (nvs_open(from, NVS_READONLY, &src) != ESP_OK) return -1;   // nothing stored there
    nvs_handle_t dst = 0;
    if (nvs_open(to, NVS_READWRITE, &dst) != ESP_OK) {
        nvs_close(src);
        return -1;
    }
    int copied = 0;
    nvs_iterator_t it = nullptr;
    for (esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, from, NVS_TYPE_ANY, &it); err == ESP_OK;
         err = nvs_entry_next(&it)) {
        nvs_entry_info_t info;
        if (nvs_entry_info(it, &info) != ESP_OK) continue;
        nvs_type_t existing;
        if (nvs_find_key(dst, info.key, &existing) == ESP_OK) continue;
        if (CopyKey(src, dst, info.key, info.type) == ESP_OK) ++copied;
    }
    nvs_release_iterator(it);
    if (copied > 0) (void)nvs_commit(dst);
    nvs_close(dst);
    nvs_close(src);
    return copied;
}

void ValetNvsInit() {
    if (esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, kValetNvsPartition) ==
        nullptr) {
        ESP_LOGW(kTag, "operation=init result=no_partition; Valet settings stay in the shared partition");
        return;
    }
    esp_err_t err = nvs_flash_init_partition(kValetNvsPartition);
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // Blank or foreign data in the gap the partition now covers.
        ESP_LOGW(kTag, "operation=init code=0x%x result=erase", unsigned(err));
        err = nvs_flash_erase_partition(kValetNvsPartition);
        if (err == ESP_OK) err = nvs_flash_init_partition(kValetNvsPartition);
    }
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "operation=init code=0x%x result=shared_partition", unsigned(err));
        return;
    }
    s_mounted = true;
    for (const Move& move : kMoves) {
        // A namespace whose move failed keeps being read from the shared partition; the next start retries.
        if (MoveNamespace(move)) s_routed |= 1u << ValetNamespaceIndex(move.to);
    }
    for (const char* ns : kValetOnly) s_routed |= 1u << ValetNamespaceIndex(ns);
    LogUsage(NVS_DEFAULT_PART_NAME);
    LogUsage(kValetNvsPartition);
}

bool ValetNvsMounted() {
    return s_mounted;
}

bool ValetNvsAssistantsMoved() {
    return s_mounted && (s_routed & (1u << ValetNamespaceIndex("valet_assist")));
}

esp_err_t ValetNvsOpen(const char* ns, nvs_open_mode_t mode, nvs_handle_t* handle) {
    const int index = ValetNamespaceIndex(ns);
    if (s_mounted && index >= 0 && (s_routed & (1u << index))) return nvs_open_from_partition(kValetNvsPartition, ns, mode, handle);
    return nvs_open(ns, mode, handle);
}

esp_err_t ValetNvsErase() {
    if (!s_mounted) return ESP_OK;
    esp_err_t err = nvs_flash_erase_partition(kValetNvsPartition);  // de-initialises first
    if (err == ESP_OK) err = nvs_flash_init_partition(kValetNvsPartition);
    s_mounted = err == ESP_OK;
    return err;
}

// ── Factory-reset scrub ──────────────────────────────────────────────────────────────
// NVS never overwrites: a changed or erased key is only marked erased and its bytes stay in
// flash until the page is recycled. After a factory reset that leaves Wi-Fi passwords and
// tokens readable with a flash dump. On the next start we copy the live entries, erase the
// whole shared partition and write them back. The copy is kept in the Valet partition while
// the shared one is blank, so a power cut there resumes on the following start.
namespace {

constexpr const char* kScrubNs = "valet_scrub";       // shared partition: the request flag
constexpr const char* kScrubKey = "pending";
constexpr const char* kStageNs = "valet_scrub";       // Valet partition: the staged copy
constexpr const char* kStageKey = "snapshot";
constexpr size_t kSnapshotMax = 20 * 1024;           // the shared partition is 16 KB

struct Snapshot {
    uint8_t* data = nullptr;
    size_t size = 0;
    ~Snapshot() {
        if (data) {
            std::memset(data, 0, size);
            heap_caps_free(data);
        }
    }
};

// Record: ns_len u8, ns, key_len u8, key, type u8, len u16 (little endian), value.
bool Append(Snapshot& snap, const char* ns, const char* key, nvs_type_t type, const void* value, size_t len) {
    const size_t ns_len = std::strlen(ns), key_len = std::strlen(key);
    const size_t need = 1 + ns_len + 1 + key_len + 1 + 2 + len;
    if (len > 0xFFFF || snap.size + need > kSnapshotMax) return false;
    uint8_t* p = snap.data + snap.size;
    *p++ = uint8_t(ns_len); std::memcpy(p, ns, ns_len); p += ns_len;
    *p++ = uint8_t(key_len); std::memcpy(p, key, key_len); p += key_len;
    *p++ = uint8_t(type);
    *p++ = uint8_t(len & 0xFF); *p++ = uint8_t(len >> 8);
    if (len) std::memcpy(p, value, len);
    snap.size += need;
    return true;
}

bool ReadEntry(nvs_handle_t h, const char* ns, const char* key, nvs_type_t type, Snapshot& snap) {
    union { uint8_t u8; int8_t i8; uint16_t u16; int16_t i16; uint32_t u32; int32_t i32; uint64_t u64; int64_t i64; } v{};
    esp_err_t err = ESP_OK;
    size_t len = 0;
    switch (type) {
        case NVS_TYPE_U8: err = nvs_get_u8(h, key, &v.u8); len = 1; break;
        case NVS_TYPE_I8: err = nvs_get_i8(h, key, &v.i8); len = 1; break;
        case NVS_TYPE_U16: err = nvs_get_u16(h, key, &v.u16); len = 2; break;
        case NVS_TYPE_I16: err = nvs_get_i16(h, key, &v.i16); len = 2; break;
        case NVS_TYPE_U32: err = nvs_get_u32(h, key, &v.u32); len = 4; break;
        case NVS_TYPE_I32: err = nvs_get_i32(h, key, &v.i32); len = 4; break;
        case NVS_TYPE_U64: err = nvs_get_u64(h, key, &v.u64); len = 8; break;
        case NVS_TYPE_I64: err = nvs_get_i64(h, key, &v.i64); len = 8; break;
        case NVS_TYPE_STR:
        case NVS_TYPE_BLOB: {
            const bool str = type == NVS_TYPE_STR;
            err = str ? nvs_get_str(h, key, nullptr, &len) : nvs_get_blob(h, key, nullptr, &len);
            if (err != ESP_OK) return false;
            void* buf = heap_caps_malloc(len ? len : 1, MALLOC_CAP_DEFAULT);
            if (!buf) return false;
            err = str ? nvs_get_str(h, key, static_cast<char*>(buf), &len) : nvs_get_blob(h, key, buf, &len);
            const bool ok = err == ESP_OK && Append(snap, ns, key, type, buf, len);
            std::memset(buf, 0, len);
            heap_caps_free(buf);
            return ok;
        }
        default:
            return false;
    }
    return err == ESP_OK && Append(snap, ns, key, type, &v, len);
}

// Every live entry of the shared partition except the request flag.
bool TakeSnapshot(Snapshot& snap) {
    snap.data = static_cast<uint8_t*>(heap_caps_malloc(kSnapshotMax, MALLOC_CAP_DEFAULT));
    if (!snap.data) return false;
    nvs_iterator_t it = nullptr;
    bool ok = true;
    size_t entries = 0;
    for (esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, nullptr, NVS_TYPE_ANY, &it); err == ESP_OK && ok;
         err = nvs_entry_next(&it)) {
        nvs_entry_info_t info;
        if (nvs_entry_info(it, &info) != ESP_OK) { ok = false; break; }
        // The request flag goes; the Wi-Fi driver's own copy of the last network goes too (it rebuilds it).
        if (std::strcmp(info.namespace_name, kScrubNs) == 0 || std::strcmp(info.namespace_name, "nvs.net80211") == 0) continue;
        nvs_handle_t h = 0;
        if (nvs_open(info.namespace_name, NVS_READONLY, &h) != ESP_OK) { ok = false; break; }
        ok = ReadEntry(h, info.namespace_name, info.key, info.type, snap);
        nvs_close(h);
        if (!ok) ESP_LOGE(kTag, "operation=scrub stage=read ns=%s key=%s type=%d", info.namespace_name, info.key, int(info.type));
        ++entries;
    }
    nvs_release_iterator(it);
    ESP_LOGW(kTag, "operation=scrub stage=snapshot entries=%u bytes=%u result=%s", unsigned(entries), unsigned(snap.size),
             ok ? "ok" : "failed");
    return ok;
}

bool WriteSnapshot(const uint8_t* data, size_t size) {
    size_t pos = 0;
    nvs_handle_t h = 0;
    char open_ns[NVS_NS_NAME_MAX_SIZE] = "";
    bool ok = true;
    while (ok && pos < size) {
        char ns[NVS_NS_NAME_MAX_SIZE] = "", key[NVS_KEY_NAME_MAX_SIZE] = "";
        const size_t ns_len = data[pos++];
        if (ns_len >= sizeof(ns) || pos + ns_len >= size) { ok = false; break; }
        std::memcpy(ns, data + pos, ns_len); pos += ns_len;
        const size_t key_len = data[pos++];
        if (key_len >= sizeof(key) || pos + key_len + 3 > size) { ok = false; break; }
        std::memcpy(key, data + pos, key_len); pos += key_len;
        const auto type = static_cast<nvs_type_t>(data[pos++]);
        const size_t len = data[pos] | (size_t(data[pos + 1]) << 8); pos += 2;
        if (pos + len > size) { ok = false; break; }
        const uint8_t* v = data + pos; pos += len;
        if (std::strcmp(ns, open_ns) != 0) {
            if (h) { ok = nvs_commit(h) == ESP_OK; nvs_close(h); h = 0; }
            if (!ok || nvs_open(ns, NVS_READWRITE, &h) != ESP_OK) { ok = false; break; }
            std::memcpy(open_ns, ns, sizeof(open_ns));
        }
        auto scalar = [&](auto value) { std::memcpy(&value, v, sizeof(value)); return value; };
        esp_err_t err = ESP_ERR_NOT_SUPPORTED;
        switch (type) {
            case NVS_TYPE_U8: err = nvs_set_u8(h, key, scalar(uint8_t{})); break;
            case NVS_TYPE_I8: err = nvs_set_i8(h, key, scalar(int8_t{})); break;
            case NVS_TYPE_U16: err = nvs_set_u16(h, key, scalar(uint16_t{})); break;
            case NVS_TYPE_I16: err = nvs_set_i16(h, key, scalar(int16_t{})); break;
            case NVS_TYPE_U32: err = nvs_set_u32(h, key, scalar(uint32_t{})); break;
            case NVS_TYPE_I32: err = nvs_set_i32(h, key, scalar(int32_t{})); break;
            case NVS_TYPE_U64: err = nvs_set_u64(h, key, scalar(uint64_t{})); break;
            case NVS_TYPE_I64: err = nvs_set_i64(h, key, scalar(int64_t{})); break;
            case NVS_TYPE_STR: err = len ? nvs_set_str(h, key, reinterpret_cast<const char*>(v)) : ESP_ERR_INVALID_SIZE; break;
            case NVS_TYPE_BLOB: err = nvs_set_blob(h, key, v, len); break;
            default: break;
        }
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "operation=scrub stage=write ns=%s key=%s code=0x%x", ns, key, unsigned(err));
            ok = false;
        }
    }
    if (h) { ok = nvs_commit(h) == ESP_OK && ok; nvs_close(h); }
    return ok;
}

bool EraseShared() {
    (void)nvs_flash_deinit();
    esp_err_t err = nvs_flash_erase();
    if (err == ESP_OK) err = nvs_flash_init();
    if (err != ESP_OK) ESP_LOGE(kTag, "operation=scrub stage=erase code=0x%x", unsigned(err));
    return err == ESP_OK;
}

}  // namespace

esp_err_t ValetNvsRequestScrub() {
    nvs_handle_t h = 0;
    esp_err_t err = nvs_open(kScrubNs, NVS_READWRITE, &h);
    if (err == ESP_OK) err = nvs_set_u8(h, kScrubKey, 1);
    if (err == ESP_OK) err = nvs_commit(h);
    if (h) nvs_close(h);
    return err;
}

void ValetNvsScrubIfRequested() {
    bool requested = false;
    {
        nvs_handle_t h = 0;
        uint8_t flag = 0;
        if (nvs_open(kScrubNs, NVS_READONLY, &h) == ESP_OK) {
            requested = nvs_get_u8(h, kScrubKey, &flag) == ESP_OK && flag;
            nvs_close(h);
        }
    }
    // The staging copy lives in the Valet partition; devices on the old table have none.
    const bool staging = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS,
                                                  kValetNvsPartition) != nullptr &&
                         nvs_flash_init_partition(kValetNvsPartition) == ESP_OK;
    nvs_handle_t stage = 0;
    Snapshot snap;
    bool resumed = false;
    if (staging && nvs_open_from_partition(kValetNvsPartition, kStageNs, NVS_READWRITE, &stage) == ESP_OK) {
        size_t size = 0;
        if (nvs_get_blob(stage, kStageKey, nullptr, &size) == ESP_OK && size > 0 && size <= kSnapshotMax) {
            snap.data = static_cast<uint8_t*>(heap_caps_malloc(size, MALLOC_CAP_DEFAULT));
            resumed = snap.data && nvs_get_blob(stage, kStageKey, snap.data, &size) == ESP_OK;
            snap.size = resumed ? size : 0;
            if (resumed) ESP_LOGW(kTag, "operation=scrub stage=resume bytes=%u", unsigned(size));
        }
    }
    if (!requested && !resumed) {
        if (stage) nvs_close(stage);
        if (staging) (void)nvs_flash_deinit_partition(kValetNvsPartition);
        return;
    }
    bool ok = true;
    if (!resumed) {
        ok = TakeSnapshot(snap);
        if (ok && stage) {
            ok = nvs_set_blob(stage, kStageKey, snap.data, snap.size) == ESP_OK && nvs_commit(stage) == ESP_OK;
            if (!ok) ESP_LOGE(kTag, "operation=scrub stage=stage result=failed; shared partition kept");
        }
    }
    if (ok) ok = EraseShared() && WriteSnapshot(snap.data, snap.size);
    if (stage) {
        if (ok) {
            (void)nvs_erase_key(stage, kStageKey);
            (void)nvs_commit(stage);
        }
        nvs_close(stage);
    }
    if (staging) (void)nvs_flash_deinit_partition(kValetNvsPartition);
    if (ok) {
        #if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
        (void)esp_core_dump_image_erase();  // a crash dump holds RAM: tokens, Wi-Fi keys
        #endif
        ESP_LOGW(kTag, "operation=scrub result=ok bytes=%u", unsigned(snap.size));
    } else if (!resumed) {
        // Nothing was erased (the snapshot or staging failed): drop the request, keep the data.
        nvs_handle_t h = 0;
        if (nvs_open(kScrubNs, NVS_READWRITE, &h) == ESP_OK) {
            (void)nvs_erase_key(h, kScrubKey);
            (void)nvs_commit(h);
            nvs_close(h);
        }
        ESP_LOGE(kTag, "operation=scrub result=skipped; settings kept as they were");
    }
}
