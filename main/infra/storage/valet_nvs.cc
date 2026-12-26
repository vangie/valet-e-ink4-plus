#include "valet_nvs.h"

#include <cstdlib>
#include <cstring>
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
