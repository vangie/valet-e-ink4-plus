#include "business/wallpaper/wallpaper_kind.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <esp_log.h>
#include "infra/storage/file_write.h"
#include "infra/storage/sd_paths.h"
#include "sysmgmt/tasks/task_executor.h"

static constexpr const char* TAG = "WallpaperKind";
static std::mutex s_mutex;
static std::vector<std::string> s_reading;  // 阅读背景的文件名
static bool s_loaded = false;
static bool s_file_present = false;         // 文件存在（哪怕是空的）＝ 用户记过类型
static uint32_t s_version = 0;              // 每改一次加一；写文件时只写最新的

// 调用方持有 s_mutex
static void LoadLocked() {
    if (s_loaded) {
        return;
    }
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(SD_PATH_WALLPAPER_KINDS, "rb"), fclose);
    if (!file) {
        if (errno != ENOENT) {
            ESP_LOGW(TAG, "read failed errno=%d", errno);
            return;  // 卡还没好：下次再读
        }
        s_loaded = true;
        return;
    }
    char line[SD_FILE_NAME_CAPACITY + 2];
    while (std::fgets(line, sizeof(line), file.get())) {
        size_t n = std::strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
            line[--n] = '\0';
        }
        if (n > 0 && SdIsValidFileName(line) &&
            std::find(s_reading.begin(), s_reading.end(), line) == s_reading.end()) {
            s_reading.emplace_back(line);
        }
    }
    s_file_present = true;
    s_loaded = true;
}

static void WriteLatest() {
    std::string body;
    uint32_t version = 0;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        for (const auto& name : s_reading) {
            body += name;
            body += '\n';
        }
        version = s_version;
    }
    if (!WriteFileAtomic(SD_PATH_WALLPAPER_KINDS, reinterpret_cast<const uint8_t*>(body.data()), body.size())) {
        ESP_LOGE(TAG, "write failed version=%u", unsigned(version));
    }
}

bool WallpaperIsReadingKind(const char* name) {
    if (name == nullptr || name[0] == '\0') {
        return false;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    LoadLocked();
    return std::find(s_reading.begin(), s_reading.end(), name) != s_reading.end();
}

bool WallpaperSetReadingKind(const char* name, bool reading) try {
    if (name == nullptr || !SdIsValidFileName(name) || std::strlen(name) >= SD_FILE_NAME_CAPACITY) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        LoadLocked();
        const auto found = std::find(s_reading.begin(), s_reading.end(), name);
        if ((found != s_reading.end()) == reading) {
            return true;
        }
        if (reading) {
            s_reading.emplace_back(name);
        } else {
            s_reading.erase(found);
        }
        s_file_present = true;
        ++s_version;
    }
    if (TaskExecutor::IsCurrent(TaskDomain::Storage)) {
        WriteLatest();
    } else if (!TaskExecutor::Schedule(WriteLatest, TaskDomain::Storage)) {
        ESP_LOGE(TAG, "write request rejected");
    }
    return true;
} catch (const std::bad_alloc&) {
    ESP_LOGE(TAG, "set failed: no memory");
    return false;
}

std::vector<std::string> WallpaperReadingKindNames() try {
    std::lock_guard<std::mutex> lock(s_mutex);
    LoadLocked();
    return s_reading;
} catch (const std::bad_alloc&) {
    return {};
}

bool WallpaperKindsPrepare(const std::string& current_reading) {
    bool seed = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        LoadLocked();
        seed = s_loaded && !s_file_present && !current_reading.empty();
    }
    // 升级上来的设备：以前选过的阅读背景归到「阅读背景」里，别让它混在壁纸里找不到
    return seed && WallpaperSetReadingKind(current_reading.c_str(), true);
}
