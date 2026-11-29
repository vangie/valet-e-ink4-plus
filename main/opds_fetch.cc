#include "opds_fetch.h"

#include "application.h"
#include "assets/lang_config.h"
#include "board.h"
#include "http.h"
#include "library_sources.h"
#include "power_policy.h"
#include "reader/download_gate.h"

#include <cJSON.h>
#include <esp_timer.h>
#include <memory>
#include <cstring>

namespace valet::opds {
namespace {
constexpr int kReadChunk = 1024;
const char* Text(const char* zh, const char* en) {
    return std::strcmp(Lang::Current(), "zh-CN") == 0 ? zh : en;
}

struct ActivationHold {
    ActivationHold() { Application::GetInstance().PauseActivationPolling(); }
    ~ActivationHold() { Application::GetInstance().ResumeActivationPolling(); }
};
} // namespace

FetchResult FetchFeed(const std::string& url, int timeout_ms) {
    FetchResult result;
    if (url.empty()) {
        result.error = Lang::Strings::BOOK_BAD_ARG;
        return result;
    }
    PowerNeedHold hold_net(PowerNeed::OtaDownload);
    if (!Board::GetInstance().EnsureNetworkReady()) {
        result.error = Lang::Strings::BOOK_NET_NOT_READY;
        return result;
    }
    ActivationHold hold;
    auto network = Board::GetInstance().GetNetwork();
    if (network == nullptr) {
        result.error = Lang::Strings::BOOK_NO_NETWORK;
        return result;
    }
    auto http = network->CreateHttp(0);
    if (http == nullptr) {
        result.error = Lang::Strings::BOOK_CONN_FAIL;
        return result;
    }
    http->SetTimeout(timeout_ms);
    http->SetKeepAlive(false);
    http->SetHeader("Accept", "application/atom+xml,application/xml;q=0.9,*/*;q=0.5");
    http->SetHeader("Connection", "close");
    const std::string auth = valet::LibraryAuthHeaderForUrl(url);
    if (!auth.empty()) http->SetHeader("Authorization", auth);
    if (!http->Open("GET", url)) {
        result.error = Lang::Strings::BOOK_CONN_FAIL;
        return result;
    }
    result.status = http->GetStatusCode();
    if (result.status < 200 || result.status >= 300) {
        http->Close();
        result.error = result.status == 401 || result.status == 403 ? "书库需要认证或密钥已失效，请重新配置"
                     : result.status == 404                    ? "这个地址上没有书库"
                                                              : "书库没有回应（" + std::to_string(result.status) + "）";
        return result;
    }
    result.body.reserve(16 * 1024);
    char buffer[kReadChunk];
    int entries = 0;
    while (true) {
        const int n = http->Read(buffer, sizeof(buffer));
        if (n < 0) {
            http->Close();
            result.body.clear();
            result.error = Lang::Strings::BOOK_DOWNLOAD_FAIL;
            return result;
        }
        if (n == 0) break;
        if (result.body.size() + static_cast<size_t>(n) > kMaxFeedBytes) {
            // 一页太大（搜一个常见的词能回上千本）：只留前面这些，够列出 kMaxEntries 本
            result.truncated = true;
            break;
        }
        const size_t scan_from = result.body.size() > 7 ? result.body.size() - 7 : 0;
        result.body.append(buffer, static_cast<size_t>(n));
        // 一页能收的条数够了就不再往下读（搜一个常见的词，书库会一次回上千本、上 MB）
        for (size_t at = scan_from; (at = result.body.find("</entry>", at)) != std::string::npos; at += 8) {
            ++entries;
        }
        if (entries >= kMaxEntries) {
            // 够了：主动关连接，不再等服务端把剩余几百本数据全发完
            result.truncated = true;
            http->Close();
            result.ok = true;
            return result;
        }
    }
    http->Close();
    result.ok = true;
    return result;
}

namespace {
bool ReadSmallBody(Http& http, std::string& body, const DownloadGate& gate) {
    char buffer[1024];
    body.clear();
    while (!gate.IsCancelled()) {
        const int n = http.Read(buffer, sizeof(buffer));
        if (n < 0) return false;
        if (n == 0) return true;
        if (body.size() + static_cast<size_t>(n) > 2048) return false;
        body.append(buffer, static_cast<size_t>(n));
    }
    return false;
}

bool RequestJson(const char* method, const std::string& url, std::string& body,
                 std::string& error, DownloadGate& gate, int64_t deadline) {
    auto network = Board::GetInstance().GetNetwork();
    auto http = network ? network->CreateHttp(0) : nullptr;
    if (!http) {
        error = Lang::Strings::BOOK_NO_NETWORK;
        return false;
    }
    http->SetTimeout(10000);
    http->SetRequestDeadline(deadline);
    http->SetKeepAlive(false);
    http->SetHeader("Accept", "application/json");
    http->SetHeader("Connection", "close");
    const std::string auth = valet::LibraryAuthHeaderForUrl(url);
    if (!auth.empty()) http->SetHeader("Authorization", auth);
    if (method[0] == 'P') {
        http->SetHeader("Content-Type", "application/json");
        http->SetContent(R"({"from":"pdf","to":"epub"})");
    }
    DownloadGate::Binding binding;
    if (!gate.BindHttp(http.get())) { error = Lang::Strings::BOOK_CANCELLED; return false; }
    binding.gate = &gate;
    if (!http->Open(method, url)) {
        gate.CloseHttp();
        error = gate.IsCancelled() ? Lang::Strings::BOOK_CANCELLED : Lang::Strings::BOOK_CONN_FAIL;
        return false;
    }
    const int status = http->GetStatusCode();
    const bool read_ok = status >= 200 && status < 300 && ReadSmallBody(*http, body, gate);
    gate.CloseHttp();
    if (gate.IsCancelled()) { error = Lang::Strings::BOOK_CANCELLED; return false; }
    if (status < 200 || status >= 300) {
        error = status == 401 || status == 403 ? Text("订阅认证失效，请重新设置", "Library authentication failed")
              : status == 429 ? Text("请求太频繁，请稍后再试", "Too many requests; try again later")
              : status == 503 ? Text("书库正忙，请稍后重试", "Library busy; try again later")
              : Text("书库转换请求失败", "Library conversion request failed");
        return false;
    }
    if (!read_ok) error = Text("书库响应无效", "Invalid library response");
    return read_ok;
}

const char* JsonString(const cJSON* root, const char* key) {
    const auto* value = cJSON_GetObjectItemCaseSensitive(root, key);
    return cJSON_IsString(value) && value->valuestring ? value->valuestring : "";
}

} // namespace

bool ConvertPdfToEpub(const std::string& conversion_url, Acquisition& epub, std::string& error, DownloadGate& gate) {
    PowerNeedHold hold_net(PowerNeed::OtaDownload);
    if (gate.IsCancelled()) { error = Lang::Strings::BOOK_CANCELLED; return false; }
    if (!Board::GetInstance().EnsureNetworkReady()) {
        error = Lang::Strings::BOOK_NET_NOT_READY;
        return false;
    }
    ActivationHold hold;
    std::string response;
    const int64_t deadline = esp_timer_get_time() + 180LL * 1000 * 1000;
    bool start = true;
    while (esp_timer_get_time() < deadline) {
        if (!RequestJson(start ? "POST" : "GET", conversion_url, response, error, gate, deadline)) return false;
        std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(cJSON_Parse(response.c_str()), cJSON_Delete);
        const std::string state = JsonString(root.get(), "state");
        if (state == "failed") {
            error = CleanText(JsonString(root.get(), "error"), 120);
            if (error.empty()) error = Text("转换失败", "Conversion failed");
            return false;
        }
        if (state == "ready" && std::strcmp(JsonString(root.get(), "to"), "epub") == 0) {
            const auto url = ResolveUrl(conversion_url, JsonString(root.get(), "download_url"));
            if (SameHttpOrigin(conversion_url, url) && ExtFromType({}, url) == "epub") {
                epub = {url, "application/epub+zip", "epub", 0};
                return true;
            }
        }
        if (state != "pending") {
            error = Text("书库返回了无效的转换状态", "Invalid conversion status from library");
            return false;
        }
        start = false;
        for (int tick = 0; tick < 20 && !gate.IsCancelled(); ++tick) vTaskDelay(pdMS_TO_TICKS(100));
        if (gate.IsCancelled()) { error = Lang::Strings::BOOK_CANCELLED; return false; }
    }
    error = Text("转换仍在进行，请稍后重试", "Conversion is still running; try again shortly");
    return false;
}

} // namespace valet::opds
