#include "business/muse/muse_store.h"
#include "assistant_profiles.h"
#include "business/conversation/chat_cloud.h"
#include "infra/storage/valet_nvs.h"

#include <esp_log.h>
#include <esp_mac.h>
#include <nvs.h>
#include <cstdio>
#include <cstring>

namespace valet::muse {
namespace {

constexpr const char* kStorageNamespace = "passport_muse";

bool ReadValue(const char* key, void* value, size_t size) {
    nvs_handle_t handle = 0;
    if (ValetNvsOpen(kStorageNamespace, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    size_t length = size;
    const esp_err_t result = nvs_get_blob(handle, key, value, &length);
    nvs_close(handle);
    return result == ESP_OK && length == size;
}

bool WriteValue(const char* key, const void* value, size_t size) {
    nvs_handle_t handle = 0;
    esp_err_t result = ValetNvsOpen(kStorageNamespace, NVS_READWRITE, &handle);
    if (result != ESP_OK) {
        ESP_LOGW("MuseStore", "nvs_open(%s) failed: %s", key, esp_err_to_name(result));
        return false;
    }
    if (value) {
        result = nvs_set_blob(handle, key, value, size);
        if (result == ESP_ERR_NVS_NOT_ENOUGH_SPACE) {
            (void)nvs_erase_key(handle, key);
            (void)nvs_commit(handle);
            result = nvs_set_blob(handle, key, value, size);
        }
    } else {
        result = nvs_erase_key(handle, key);
    }
    if (result == ESP_OK) {
        result = nvs_commit(handle);
    }
    nvs_close(handle);
    if (result != ESP_OK && !(!value && result == ESP_ERR_NVS_NOT_FOUND)) {
        ESP_LOGW("MuseStore", "WriteValue(%s, %u) failed: %s", key, static_cast<unsigned>(size),
                 esp_err_to_name(result));
    }
    return result == ESP_OK || (!value && result == ESP_ERR_NVS_NOT_FOUND);
}

} // namespace

bool SaveSdkToken(const char* token) {
    if (!token) {
        return false;
    }
    // Muse Gadget SDK token: "mgst_" + 43 base64url chars, last char aligned to 256-bit payload.
    if (std::strlen(token) != 48 || std::strncmp(token, "mgst_", 5) != 0 ||
        std::strspn(token + 5, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != 43 ||
        !std::strchr("AEIMQUYcgkosw048", token[47])) {
        return false;
    }
    return WriteValue("sdk", token, 49);
}

bool LoadSdkToken(char token[49]) {
    if (!token) {
        return false;
    }
    std::memset(token, 0, 49);
    return ReadValue("sdk", token, 49) && token[0] != '\0' && token[48] == '\0';
}

bool ClearSdkToken() {
    return WriteValue("sdk", nullptr, 0);
}

bool HasSdkToken() {
    char token[49];
    const bool ok = LoadSdkToken(token);
    std::memset(token, 0, sizeof(token));
    return ok;
}

bool LoadCredentials(Credentials* credentials) {
    if (!credentials) {
        return false;
    }
    *credentials = Credentials{};
    return ReadValue("credentials", credentials, sizeof(*credentials)) &&
           credentials->access[0] != '\0' && credentials->refresh[0] != '\0' &&
           credentials->access[sizeof(credentials->access) - 1] == '\0' &&
           credentials->refresh[sizeof(credentials->refresh) - 1] == '\0';
}

bool SaveCredentials(const Credentials* credentials) {
    if (!credentials) {
        return false;
    }
    return WriteValue("credentials", credentials, sizeof(*credentials));
}

bool ClearCredentials() {
    return WriteValue("credentials", nullptr, 0);
}

bool IsPaired() {
    nvs_handle_t handle = 0;
    if (ValetNvsOpen(kStorageNamespace, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    size_t length = 0;
    const esp_err_t result = nvs_get_blob(handle, "credentials", nullptr, &length);
    nvs_close(handle);
    return result == ESP_OK && length == sizeof(Credentials);
}

void GetNodeId(char node[16]) {
    uint8_t address[6] = {0};
    (void)esp_read_mac(address, ESP_MAC_WIFI_STA);
    std::snprintf(node, 16, "homelink-%02x%02x%02x", address[3], address[4], address[5]);
}

bool ActivateProfile() {
    auto profiles = valet::LoadAssistantProfiles();
    valet::AssistantProfile muse;
    muse.id = "muse";
    muse.name = "Muse";
    // Pairing again must not undo a rename: keep the name of an existing Muse assistant.
    for (const auto& item : profiles.items) {
        if (item.id == muse.id && !item.name.empty()) {
            muse.name = item.name;
            break;
        }
    }
    muse.connection.backend = custom_chat::Backend::Muse;
    muse.ask = true;
    muse.live = false;
    muse.context = false;
    if (!profiles.Upsert(muse) || !profiles.Select("muse")) {
        return false;
    }
    if (!valet::SaveAssistantProfiles(profiles)) {
        return false;
    }
    return ChatCloudSaveProvider(ChatCloudProvider::Custom);
}

} // namespace valet::muse
