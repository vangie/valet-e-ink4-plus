#include "place.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <cJSON.h>
#include <esp_log.h>
#include <esp_timer.h>
#include "net_proxy.h"
#include "boards/common/board/board.h"
#include "infra/storage/settings.h"
#include "sysmgmt/tasks/task_executor.h"

namespace {
constexpr const char* kTag = "Place";
constexpr const char* kNs = "valet_place";
constexpr size_t kMaxCity = 48;                          // 字节；中文城市名 2–6 个字
constexpr int64_t kRefreshUs = 6LL * 3600 * 1000000;    // 自动定位最多 6 小时查一次

std::mutex s_mutex;
bool s_loaded = false;
std::string s_auto, s_manual;
bool s_show = true;
int64_t s_refreshed_us = 0;
int64_t s_failed_us = 0;                                  // 上次失败；10 分钟内不再试
constexpr int64_t kRetryUs = 10LL * 60 * 1000000;
std::atomic<bool> s_busy{false};

void LoadLocked() {
    if (s_loaded) return;
    Settings settings(kNs);
    s_auto = settings.GetString("auto");
    s_manual = settings.GetString("manual");
    s_show = settings.GetInt("show", 1) != 0;
    s_loaded = true;
}

void Save() {
    TaskExecutor::Schedule([] {
        std::string a, m;
        bool show;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            a = s_auto; m = s_manual; show = s_show;
        }
        Settings settings(kNs, true);
        settings.SetString("auto", a);
        settings.SetString("manual", m);
        settings.SetInt("show", show ? 1 : 0);
        if (!settings.Commit()) ESP_LOGW(kTag, "operation=save result=storage_error");
    }, TaskDomain::Storage);
}

// 「上海市」→「上海」；自治州、地区这类长名字原样留着
std::string Tidy(std::string name) {
    static const char kShi[] = "市";
    if (name.size() > sizeof(kShi) - 1 + 3 && name.compare(name.size() - (sizeof(kShi) - 1), sizeof(kShi) - 1, kShi) == 0)
        name.resize(name.size() - (sizeof(kShi) - 1));
    if (name.size() > kMaxCity) name.clear();
    return name;
}

// {"ret":"ok","data":{"ip":"…","location":["中国","上海","上海","","移动"]}}：国家、省、市、区、运营商
std::string ParseCity(const std::string& body) {
    std::string city;
    cJSON* root = cJSON_Parse(body.c_str());
    const cJSON* data = cJSON_GetObjectItemCaseSensitive(root, "data");
    const cJSON* loc = cJSON_GetObjectItemCaseSensitive(data, "location");
    const char* ret = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "ret"));
    if (ret && !std::strcmp(ret, "ok") && cJSON_IsArray(loc)) {
        for (int i : {2, 1, 0}) {   // 市，没有就省，再没有就国家
            const char* part = cJSON_GetStringValue(cJSON_GetArrayItem(loc, i));
            if (part && part[0]) { city = Tidy(part); break; }
        }
    }
    cJSON_Delete(root);
    return city;
}
}  // namespace

std::string PlaceCity() {
    std::lock_guard<std::mutex> lock(s_mutex);
    LoadLocked();
    return s_manual.empty() ? s_auto : s_manual;
}

std::string PlaceAutoCity() {
    std::lock_guard<std::mutex> lock(s_mutex);
    LoadLocked();
    return s_auto;
}

std::string PlaceManualCity() {
    std::lock_guard<std::mutex> lock(s_mutex);
    LoadLocked();
    return s_manual;
}

void PlaceSetManual(const std::string& city) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        LoadLocked();
        s_manual = city.size() > kMaxCity ? city.substr(0, kMaxCity) : city;
    }
    Save();
}

bool PlaceShowOnHome() {
    std::lock_guard<std::mutex> lock(s_mutex);
    LoadLocked();
    return s_show;
}

void PlaceSetShowOnHome(bool show) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        LoadLocked();
        s_show = show;
    }
    Save();
}

bool PlaceRefreshDue() {
    std::lock_guard<std::mutex> lock(s_mutex);
    LoadLocked();
    const int64_t now = esp_timer_get_time();
    if (s_failed_us && now - s_failed_us < kRetryUs) return false;
    return !s_refreshed_us || now - s_refreshed_us >= kRefreshUs;
}

bool PlaceRefreshAuto(bool force) {
    if (!force && !PlaceRefreshDue()) return true;
    const bool ok = [] {
    if (s_busy.exchange(true)) return false;
    struct Done { ~Done() { s_busy.store(false); } } done;
    // Wi-Fi 省电时会睡下：先叫醒（最多等 15 秒）
    if (!Board::GetInstance().EnsureNetworkReady(15000)) {
        ESP_LOGW(kTag, "operation=locate stage=network result=not_ready");
        return false;
    }
    auto* network = Board::GetInstance().GetNetwork();
    auto http = network ? network->CreateHttp(0) : nullptr;
    if (!http) return false;
    // 要的是设备自己在哪：走代理的话查到的是代理出口（香港节点 → 香港），所以直连。对时也是这么做的。
    net_proxy::ScopedConfig direct{net_proxy::Config{}};
    http->SetTimeout(8000);
    http->SetRequestDeadline(esp_timer_get_time() + 8000000);
    http->SetHeader("Accept", "application/json");
    // http：它的证书（TrustAsia → Certum）不在设备精简过的根证书包里；答案只是个城市名
    if (!http->Open("GET", "http://myip.ipip.net/json")) {
        ESP_LOGW(kTag, "operation=locate stage=connect result=failed err=%d", http->GetLastError());
        http->Close();
        return false;
    }
    const int status = http->GetStatusCode();
    std::string body = status == 200 ? http->ReadAll() : std::string();
    http->Close();
    if (body.size() > 2048) body.clear();
    const std::string city = ParseCity(body);
    if (city.empty()) {
        ESP_LOGW(kTag, "operation=locate result=no_city status=%d", status);
        return false;
    }
    bool changed;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        changed = s_auto != city;
        s_auto = city;
        s_refreshed_us = esp_timer_get_time();
    }
    if (changed) {
        ESP_LOGW(kTag, "operation=locate result=city_changed");   // 不写城市名，日志会上传
        Save();
    }
    return true;
    }();
    if (!ok) {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_failed_us = esp_timer_get_time();
    }
    return ok;
}

bool PlaceRequestRefresh(void (*done)()) {
    return TaskExecutor::Schedule([done] {
        PlaceRefreshAuto(true);
        if (done) done();
    }, TaskDomain::NetworkIo);
}
