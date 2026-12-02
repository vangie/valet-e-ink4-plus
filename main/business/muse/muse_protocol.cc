#include "business/muse/muse_protocol.h"
#include "business/muse/muse_store.h"
#include "assets/lang_config.h"
#include "boards/common/board/board.h"
#include "network_interface.h"
#include "infra/tasks/task_create.h"
#include "sysmgmt/audio/audio_runtime.h"
#include "valet_reading_context.h"

#include <xplat/noise/core/ClientSession.h>
#include <xplat/noise/core/MbedtlsCryptoBackend.h>

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <mbedtls/base64.h>
#include <mbedtls/platform_util.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace musegadgets::noise::core;

constexpr const char* TAG = "MuseProtocol";
constexpr const char* kMuseApiBase = "https://api.muse.ai";
constexpr const char* kMuseWsBase = "wss://hatch.metaaivm.com/v1/noise";
constexpr const char* kRegistrationId = "valet-register";
constexpr size_t kBytesCapacity = 64 * 1024;
constexpr size_t kScratchCapacity = 1536;
constexpr size_t kLineCapacity = 2048;
constexpr size_t kAckCapacity = 512;
constexpr size_t kUploadChunk = 768;
constexpr size_t kAnswerCapacity = 8192;
constexpr int kControlStream = 1;
constexpr int kNoteStream = 16;
constexpr int kReplyStream = 17;
constexpr int64_t kSettleUs = 1500000;
constexpr int64_t kBusyHoldUs = 15000000;

constexpr EventBits_t kRxReadyBit = BIT0;
constexpr EventBits_t kClosedBit = BIT1;
constexpr EventBits_t kSubmitBit = BIT2;

using JsonPtr = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

struct PsramDeleter {
    void operator()(void* p) const {
        if (p) {
            heap_caps_free(p);
        }
    }
};

template <typename T>
std::unique_ptr<T[], PsramDeleter> AllocPsram(size_t count) {
    void* ptr = heap_caps_calloc(count, sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!ptr) {
        ptr = std::calloc(count, sizeof(T));
    }
    return std::unique_ptr<T[], PsramDeleter>(static_cast<T*>(ptr));
}

const cJSON* Member(const cJSON* obj, const char* key) {
    return cJSON_GetObjectItemCaseSensitive(obj, key);
}

const char* Str(const cJSON* obj, const char* key) {
    const char* value = cJSON_GetStringValue(Member(obj, key));
    return value ? value : "";
}

bool BearerValid(const char* value, size_t capacity) {
    const size_t size = std::strlen(value);
    if (size == 0 || size >= capacity) {
        return false;
    }
    for (; *value; ++value) {
        const unsigned char c = static_cast<unsigned char>(*value);
        if (c <= 32 || c >= 127) {
            return false;
        }
    }
    return true;
}

struct VmInfo {
    std::string id;
    std::string authorization;
};

int ApiRequest(const char* path, const char* authorization, const char* body, std::string& response_body) {
    response_body.clear();
    auto http = Board::GetInstance().GetNetwork()->CreateHttp(1);
    if (!http) {
        return 0;
    }
    http->SetTimeout(12000);
    http->SetHeader("Authorization", authorization);
    http->SetHeader("X-API-Version", "1.0.0");
    http->SetHeader("User-Agent", "AI-Passport-Muse/1");
    http->SetHeader("Connection", "close");
    std::string url = std::string(kMuseApiBase) + path;
    if (body) {
        http->SetHeader("Content-Type", "application/json");
        http->SetContent(std::string(body));
    }
    const bool opened = http->Open(body ? "POST" : "GET", url);
    const int status = http->GetStatusCode();
    if (opened && status > 0) {
        response_body = http->ReadAll();
    }
    http->Close();
    return status > 0 ? status : 0;
}

int FetchVm(const char* access, VmInfo& vm) {
    if (!BearerValid(access, 1025)) {
        return 0;
    }
    std::string auth = std::string("Bearer ") + access;
    std::string resp;
    const int status = ApiRequest("/fetch_vms", auth.c_str(), nullptr, resp);
    mbedtls_platform_zeroize(auth.data(), auth.size());
    if (status != 200) {
        return status;
    }
    JsonPtr json(cJSON_ParseWithLength(resp.data(), resp.size()), cJSON_Delete);
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, Member(json.get(), "vm_list")) {
        const char* id = Str(item, "vm_id");
        if (!*id) {
            id = Str(item, "vm_name");
        }
        const char* token = Str(item, "vm_auth_token");
        if (!*id || !BearerValid(token, 2048)) {
            continue;
        }
        const bool preferred = cJSON_IsTrue(Member(item, "default"));
        if (vm.id.empty() || preferred) {
            vm.id = id;
            vm.authorization = std::string("Bearer ") + token;
        }
        if (preferred) {
            break;
        }
    }
    return vm.id.empty() ? 0 : 200;
}

int RefreshCredentials(valet::muse::Credentials& creds, const char* node) {
    const char* raw = std::strrchr(creds.refresh, ':');
    raw = raw ? raw + 1 : creds.refresh;
    if (!BearerValid(raw, sizeof(creds.refresh))) {
        return 0;
    }
    std::string auth = std::string("Bearer hatch_refresh:") + raw;
    char sdk[49]{};
    if (!valet::muse::LoadSdkToken(sdk)) {
        mbedtls_platform_zeroize(auth.data(), auth.size());
        return 0;
    }
    char body[128]{};
    std::snprintf(body, sizeof(body), "{\"device_id\":\"%s\",\"sdk_token\":\"%s\"}", node, sdk);
    mbedtls_platform_zeroize(sdk, sizeof(sdk));

    std::string resp;
    const int status = ApiRequest("/device_token/refresh", auth.c_str(), body, resp);
    mbedtls_platform_zeroize(auth.data(), auth.size());
    mbedtls_platform_zeroize(body, sizeof(body));
    if (status != 200) {
        return status;
    }
    JsonPtr json(cJSON_ParseWithLength(resp.data(), resp.size()), cJSON_Delete);
    const cJSON* tokens = Member(json.get(), "payload");
    if (!cJSON_IsObject(tokens)) {
        tokens = json.get();
    }
    const char* access = Str(tokens, "access_token");
    const char* new_refresh = Str(tokens, "refresh_token");
    if (!BearerValid(access, sizeof(creds.access)) || !BearerValid(new_refresh, sizeof(creds.refresh))) {
        return 0;
    }
    mbedtls_platform_zeroize(creds.access, sizeof(creds.access));
    mbedtls_platform_zeroize(creds.refresh, sizeof(creds.refresh));
    std::strcpy(creds.access, access);
    std::strcpy(creds.refresh, new_refresh);
    return valet::muse::SaveCredentials(&creds) ? 200 : 0;
}

std::string EncodeVmUrl(const std::string& vm_id) {
    std::string url = std::string(kMuseWsBase) + "?vm_id=";
    for (unsigned char c : vm_id) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                           c == '-' || c == '_' || c == '.' || c == '~';
        if (plain) {
            url.push_back(static_cast<char>(c));
        } else {
            char hex[4];
            std::snprintf(hex, sizeof(hex), "%%%02X", c);
            url.append(hex);
        }
    }
    return url;
}

ConstByteSpan SpanFromStr(const char* text) {
    return {reinterpret_cast<const uint8_t*>(text), std::strlen(text)};
}

bool ExtractFrameBody(const ServiceFrameView& frame, int& status, ConstByteSpan& body, bool& end) {
    if (frame.kind == ServiceFrameKind::Response) {
        status = frame.response.status;
        body = frame.response.body;
        end = frame.response.end_body;
    } else if (frame.kind == ServiceFrameKind::BodyChunk) {
        body = frame.body_chunk.data;
        end = frame.body_chunk.end_body;
    } else if (frame.kind == ServiceFrameKind::Reset) {
        return false;
    }
    return true;
}

void PutLe(uint8_t* out, uint32_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        out[i] = static_cast<uint8_t>(value >> (i * 8));
    }
}

void ApplyLiveText(std::string& dst, const char* text, bool replace) {
    if (replace) {
        dst = text;
    } else {
        dst += text;
    }
    if (dst.size() > kAnswerCapacity) {
        dst.resize(kAnswerCapacity);
    }
}

} // namespace

struct MuseProtocol::Session {
    explicit Session(MuseProtocol& owner) : owner_(owner), noise_(crypto_) {}

    ~Session() {
        if (bytes_) {
            mbedtls_platform_zeroize(bytes_.get(), kBytesCapacity);
        }
        if (scratch_) {
            mbedtls_platform_zeroize(scratch_.get(), kScratchCapacity);
        }
        if (envelope_) {
            mbedtls_platform_zeroize(envelope_.get(), kScratchCapacity);
        }
    }

    bool Allocate() {
        bytes_ = AllocPsram<uint8_t>(kBytesCapacity);
        scratch_ = AllocPsram<uint8_t>(kScratchCapacity);
        envelope_ = AllocPsram<uint8_t>(kScratchCapacity);
        return bytes_ && scratch_ && envelope_;
    }

    bool Handshake() {
        auto first = noise_.WriteHandshakeMessage1({bytes_.get(), kBytesCapacity});
        if (!first.ok() || !SendRaw(bytes_.get(), first.size())) {
            ESP_LOGW(TAG, "handshake msg1 failed ok=%d", first.ok());
            return false;
        }
        std::vector<uint8_t> msg2;
        if (!ReceiveBinary(msg2, 8000)) {
            ESP_LOGW(TAG, "handshake msg2 timeout/closed");
            return false;
        }
        uint8_t peer[256];
        size_t used = 0;
        auto st2 = noise_.ReadHandshakeMessage2({msg2.data(), msg2.size()}, peer, used);
        if (!st2.ok()) {
            ESP_LOGW(TAG, "handshake msg2 parse failed len=%u code=%d", static_cast<unsigned>(msg2.size()),
                     static_cast<int>(st2.code()));
            return false;
        }
        auto third = noise_.WriteHandshakeMessage3({}, {bytes_.get(), kBytesCapacity});
        const bool ok = third.ok() && SendRaw(bytes_.get(), third.size()) && noise_.isEstablished();
        if (!ok) {
            ESP_LOGW(TAG, "handshake msg3 failed ok=%d est=%d", third.ok(), noise_.isEstablished());
        }
        return ok;
    }

    bool Request(ServiceType service, int id, const char* path, ConstByteSpan body, bool end) {
        const bool control = (id == kControlStream);
        char request_id[40];
        std::snprintf(request_id, sizeof(request_id), "muse-%08lx-%08lx",
                      static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
        const HeaderView headers[] = {
            {"x-request-id", request_id},
            {"x-app-id", "hatch-web"},
            {"Content-Type", "application/json"},
            {"accept", id == kReplyStream ? "application/x-ndjson" : "application/json"},
        };
        ApplicationRequestView req{"POST", path,
                                   control ? Span<const HeaderView>{} : Span<const HeaderView>{headers},
                                   body, end};
        return noise_.StartOutboundApplicationRequest(service, id, req, {scratch_.get(), kScratchCapacity},
                                                      {envelope_.get(), kScratchCapacity})
                   .ok() &&
               Flush();
    }

    bool Body(ServiceType service, int id, ConstByteSpan data, bool end = false) {
        return noise_.StartOutboundBodyChunk(service, id, {data, end}, {scratch_.get(), kScratchCapacity},
                                             {envelope_.get(), kScratchCapacity})
                   .ok() &&
               Flush();
    }

    // Returns: 1 = frame ready, 0 = timeout/need more, -1 = closed/error.
    int Next(ServiceFrameView& frame, unsigned wait_ms) {
        std::vector<uint8_t> payload;
        if (!ReceiveBinary(payload, wait_ms)) {
            if (owner_.closing_.load() || owner_.abort_reply_.load()) {
                return -1;
            }
            if (!owner_.socket_ || !owner_.socket_->IsConnected()) {
                return -1;
            }
            return 0;
        }
        if (payload.size() > kBytesCapacity) {
            return -1;
        }
        std::memcpy(bytes_.get(), payload.data(), payload.size());
        auto result = noise_.ProcessInboundWebSocketPayload({bytes_.get(), payload.size()},
                                                            {bytes_.get(), kBytesCapacity}, {}, headers_);
        if (!result.ok()) {
            return -1;
        }
        if (result.frame_status != InboundFrameStatus::Complete) {
            return 0;
        }
        frame = result.frame;
        return 1;
    }

    bool RegisterDevice(const char* node) {
        char message[448];
        const int length = std::snprintf(
            message + 4, sizeof(message) - 4,
            "{\"type\":\"req\",\"id\":\"%s\",\"method\":\"link.register\",\"params\":{"
            "\"node_id\":\"%s\",\"display_name\":\"Valet E-Ink4 Plus\",\"platform\":\"esp32\","
            "\"version\":\"2.0.85\",\"device_family\":\"gadget\",\"model_id\":\"muse-gadget-valet\","
            "\"metadata\":{\"model_name\":\"Valet E-Ink4 Plus\"},"
            "\"is_wakeup_supported\":false,\"commands_v2\":{}}}",
            kRegistrationId, node);
        if (length < 0 || length >= static_cast<int>(sizeof(message) - 4)) {
            return false;
        }
        PutLe(reinterpret_cast<uint8_t*>(message), static_cast<uint32_t>(length), 4);
        if (!Request(ServiceType::Gadget, kControlStream, "/api/gadget/control", {}, false) ||
            !Body(ServiceType::Gadget, kControlStream,
                  {reinterpret_cast<const uint8_t*>(message), static_cast<size_t>(length + 4)})) {
            return false;
        }

        uint8_t prefix[4]{};
        size_t used = 0;
        size_t want = 0;
        int status = 0;
        const int64_t deadline = esp_timer_get_time() + 10000000;
        while (esp_timer_get_time() < deadline) {
            ServiceFrameView frame;
            const int rc = Next(frame, 100);
            if (rc < 0) {
                return false;
            }
            if (rc == 0 || frame.stream_id != kControlStream) {
                continue;
            }
            ConstByteSpan data;
            bool end = false;
            if (!ExtractFrameBody(frame, status, data, end) || end || status >= 300) {
                return false;
            }
            for (size_t i = 0; i < data.size(); ++i) {
                const uint8_t byte = data[i];
                if (used < sizeof(prefix)) {
                    prefix[used++] = byte;
                    if (used != sizeof(prefix)) {
                        continue;
                    }
                    want = 0;
                    for (unsigned b = 0; b < 4; ++b) {
                        want |= static_cast<size_t>(prefix[b]) << (b * 8);
                    }
                    if (want == 0 || want >= sizeof(message)) {
                        return false;
                    }
                } else {
                    message[used++ - sizeof(prefix)] = static_cast<char>(byte);
                    if (used != want + sizeof(prefix)) {
                        continue;
                    }
                    JsonPtr json(cJSON_ParseWithLength(message, want), cJSON_Delete);
                    if (std::strcmp(Str(json.get(), "id"), kRegistrationId) == 0) {
                        const cJSON* err = Member(json.get(), "error");
                        return (!err || cJSON_IsNull(err) || cJSON_IsFalse(err)) &&
                               !cJSON_IsFalse(Member(json.get(), "ok"));
                    }
                    used = 0;
                    want = 0;
                }
            }
        }
        return false;
    }

private:
    bool SendRaw(const uint8_t* data, size_t length) {
        if (owner_.closing_.load() || !owner_.socket_) {
            return false;
        }
        return owner_.socket_->Send(data, length, true, true);
    }

    bool Flush() {
        while (noise_.HasOutboundWebSocketPayload()) {
            auto payload = noise_.WriteNextOutboundWebSocketPayload({bytes_.get(), kBytesCapacity});
            if (!payload.ok() || !SendRaw(bytes_.get(), payload.size())) {
                return false;
            }
        }
        return true;
    }

    bool ReceiveBinary(std::vector<uint8_t>& out, unsigned wait_ms) {
        const int64_t deadline = esp_timer_get_time() + static_cast<int64_t>(wait_ms) * 1000;
        while (true) {
            {
                std::lock_guard<std::mutex> lock(owner_.rx_mutex_);
                if (!owner_.rx_queue_.empty()) {
                    out = std::move(owner_.rx_queue_.front());
                    owner_.rx_queue_.pop_front();
                    return true;
                }
            }
            if (owner_.closing_.load() || owner_.abort_reply_.load() || !owner_.socket_ ||
                !owner_.socket_->IsConnected()) {
                return false;
            }
            const int64_t rem_ms = (deadline - esp_timer_get_time()) / 1000;
            if (rem_ms <= 0) {
                return false;
            }
            xEventGroupWaitBits(owner_.events_, kRxReadyBit | kClosedBit, pdTRUE, pdFALSE,
                                pdMS_TO_TICKS(std::min<int64_t>(rem_ms, 50)));
        }
    }

    MuseProtocol& owner_;
    MbedtlsCryptoBackend crypto_;
    ClientSession noise_;
    std::unique_ptr<uint8_t[], PsramDeleter> bytes_, scratch_, envelope_;
    HeaderView headers_[32]{};
};

namespace {

class ReplyReader {
public:
    ReplyReader(std::function<void(const char*, const char*, const std::string&)> emit,
                std::atomic<bool>& abort_flag, bool user_already_shown = false)
        : emit_(std::move(emit)), abort_(abort_flag), user_shown_(user_already_shown) {
        line_ = AllocPsram<char>(kLineCapacity);
        ack_ = AllocPsram<char>(kAckCapacity);
    }

    bool Ready() const { return line_ && ack_; }

    bool Read(MuseProtocol::Session& session) {
        if (!Ready()) {
            return false;
        }
        bool tts_started = false;
        auto finish_tts = [&]() {
            if (tts_started) {
                emit_("tts", "stop", {});
                tts_started = false;
            }
        };

        const int64_t deadline = esp_timer_get_time() + 90000000;
        while (esp_timer_get_time() < deadline && !abort_.load()) {
            ServiceFrameView frame;
            const int rc = session.Next(frame, 100);
            if (rc < 0) {
                finish_tts();
                return !answer_.empty();
            }
            if (rc == 0) {
                if (IsDone()) {
                    finish_tts();
                    return true;
                }
                continue;
            }
            if (frame.stream_id == kNoteStream) {
                if (!Acknowledge(frame, tts_started)) {
                    finish_tts();
                    return false;
                }
            } else if (frame.stream_id == kReplyStream) {
                if (!Consume(frame, tts_started)) {
                    finish_tts();
                    return !answer_.empty();
                }
            } else if (frame.stream_id == kControlStream && frame.kind == ServiceFrameKind::Reset) {
                finish_tts();
                return !answer_.empty();
            }
            if (IsDone()) {
                finish_tts();
                return true;
            }
        }
        finish_tts();
        return !answer_.empty();
    }

private:
    struct Message {
        std::string id;
        std::string parent;
        std::string text;
        bool final = false;
        bool transcript = false;
        bool pushed = false;
    };

    bool Belongs(const Message& msg) const {
        if (note_.empty() || msg.transcript) {
            return false;
        }
        std::string parent = msg.parent;
        for (size_t depth = 0; depth < messages_.size(); ++depth) {
            if (parent.empty()) {
                return true;
            }
            if (parent == note_ || (!parent_.empty() && parent == parent_)) {
                return true;
            }
            auto next = std::find_if(messages_.begin(), messages_.end(),
                                     [&](const Message& e) { return !e.id.empty() && e.id == parent; });
            if (next == messages_.end() || next->parent == parent) {
                return false;
            }
            parent = next->parent;
        }
        return false;
    }

    bool IsDone() const {
        if (answer_.empty()) {
            return false;
        }
        for (const auto& entry : messages_) {
            if (!entry.id.empty() && Belongs(entry) && !entry.final) {
                return false;
            }
        }
        const int64_t now = esp_timer_get_time();
        if (now - last_event_us_ < kSettleUs) {
            return false;
        }
        if (agent_busy_ && now - last_content_us_ < kBusyHoldUs) {
            return false;
        }
        return true;
    }

    void Publish(Message& msg, bool& tts_started) {
        if (msg.text.empty()) {
            return;
        }
        if (msg.transcript) {
            if (user_shown_ || (msg.id != note_ && (parent_.empty() || msg.id != parent_))) {
                return;
            }
            std::string text = msg.text;
            const auto pos = text.find("\n[file:");
            if (pos != std::string::npos) {
                text.resize(pos);
            }
            if (text != "[Voice note]" && !text.empty()) {
                user_shown_ = true;
                emit_("stt", nullptr, text);
            }
            return;
        }
        if (!Belongs(msg) || !msg.final || msg.pushed) {
            return;
        }
        msg.pushed = true;
        if (!answer_.empty()) {
            ApplyLiveText(answer_, "\n\n", false);
        }
        ApplyLiveText(answer_, msg.text.c_str(), false);
        if (!tts_started) {
            emit_("tts", "start", {});
            tts_started = true;
        }
        emit_("tts", "sentence_start", msg.text);
    }

    bool Acknowledge(const ServiceFrameView& frame, bool& tts_started) {
        ConstByteSpan data;
        bool end = false;
        if (!ExtractFrameBody(frame, note_status_, data, end) || note_status_ >= 300 ||
            data.size() > kAckCapacity - ack_length_) {
            return false;
        }
        if (!data.empty()) {
            std::memcpy(ack_.get() + ack_length_, data.data(), data.size());
            ack_length_ += data.size();
        }
        if (!end) {
            return true;
        }
        JsonPtr json(cJSON_ParseWithLength(ack_.get(), ack_length_), cJSON_Delete);
        const cJSON* root = Member(json.get(), "result");
        if (!cJSON_IsObject(root)) {
            root = json.get();
        }
        const char* id = Str(root, "message_id");
        const char* parent = Str(root, "reply_to_message_id");
        if (!*id) {
            return false;
        }
        note_ = id;
        parent_ = parent;
        last_event_us_ = esp_timer_get_time();
        for (auto& entry : messages_) {
            Publish(entry, tts_started);
        }
        return true;
    }

    bool Consume(const ServiceFrameView& frame, bool& tts_started) {
        ConstByteSpan data;
        bool end = false;
        if (!ExtractFrameBody(frame, reply_status_, data, end) || reply_status_ >= 300) {
            return false;
        }
        const char* cursor = reinterpret_cast<const char*>(data.data());
        size_t remaining = data.size();
        while (remaining > 0) {
            const char* newline = static_cast<const char*>(std::memchr(cursor, '\n', remaining));
            const size_t chunk = newline ? static_cast<size_t>(newline - cursor) : remaining;
            if (!newline) {
                if (end && used_ == 0 && !overflow_) {
                    HandleEvent(cursor, chunk, tts_started);
                } else if (!overflow_ && chunk <= kLineCapacity - used_) {
                    std::memcpy(line_.get() + used_, cursor, chunk);
                    used_ += chunk;
                } else {
                    overflow_ = true;
                }
                break;
            }
            if (used_ == 0 && !overflow_) {
                if (chunk > 0) {
                    HandleEvent(cursor, chunk, tts_started);
                }
            } else {
                if (!overflow_ && chunk <= kLineCapacity - used_) {
                    std::memcpy(line_.get() + used_, cursor, chunk);
                    used_ += chunk;
                    if (used_ > 0) {
                        HandleEvent(line_.get(), used_, tts_started);
                    }
                }
                used_ = 0;
                overflow_ = false;
            }
            cursor += chunk + 1;
            remaining -= chunk + 1;
        }
        if (end && !overflow_ && used_ > 0) {
            HandleEvent(line_.get(), used_, tts_started);
        }
        if (end) {
            used_ = 0;
            overflow_ = false;
        }
        return !end || note_.empty();
    }

    void HandleEvent(const char* raw, size_t length, bool& tts_started) {
        JsonPtr json(cJSON_ParseWithLength(raw, length), cJSON_Delete);
        if (std::strcmp(Str(json.get(), "type"), "event") != 0) {
            return;
        }
        const char* ev = Str(json.get(), "event_name");
        if (!*ev) {
            ev = Str(json.get(), "event");
        }
        const cJSON* payload = Member(json.get(), "payload");
        if (std::strcmp(ev, "agent.status") == 0 || std::strcmp(ev, "task.status") == 0) {
            const char* code = Str(payload, "activity_code");
            const char* status = Str(payload, "status");
            if (*code) {
                agent_busy_ = std::strcmp(code, "online") != 0 && std::strcmp(code, "idle") != 0;
            } else if (*status) {
                agent_busy_ = std::strcmp(status, "completed") != 0 && std::strcmp(status, "failed") != 0;
            }
            last_event_us_ = esp_timer_get_time();
            return;
        }
        const bool start = std::strcmp(ev, "delta.message_start") == 0;
        const bool delta = std::strcmp(ev, "delta.text_append") == 0;
        const bool done = std::strcmp(ev, "delta.message_done") == 0;
        const bool full = std::strcmp(ev, "message.assistant") == 0;
        const bool user = std::strcmp(ev, "message.user") == 0;
        if (!start && !delta && !done && !full && !user) {
            return;
        }
        const char* id = Str(payload, "message_id");
        if (!*id) id = Str(payload, "id");
        if (!*id) id = Str(json.get(), "message_id");
        const char* parent = Str(payload, "reply_to_message_id");
        if (!*parent) parent = Str(payload, "parent_message_id");
        if (!*parent) parent = Str(json.get(), "reply_to_message_id");
        if (!user && std::strcmp(parent, id) == 0) {
            parent = "";
        }
        if (!*id) {
            return;
        }
        const cJSON* seq = Member(json.get(), "seq");
        if (cJSON_IsNumber(seq) && seq->valuedouble > 0) {
            if (seq->valuedouble <= last_sequence_) {
                return;
            }
            last_sequence_ = seq->valuedouble;
        }
        if (user) {
            last_user_ = id;
        }
        auto found = std::find_if(messages_.begin(), messages_.end(),
                                  [&](const Message& e) { return e.id == id; });
        if (found == messages_.end()) {
            if (!user && !*parent) {
                parent = !note_.empty() ? note_.c_str() : last_user_.c_str();
            }
            found = messages_.begin() + (next_++ % messages_.size());
            *found = Message{};
            found->id = id;
            found->transcript = user;
        }
        if (*parent) {
            found->parent = parent;
        }
        last_event_us_ = last_content_us_ = esp_timer_get_time();
        if (full && cJSON_IsFalse(Member(payload, "display_text_ready"))) {
            return;
        }
        const char* text = Str(payload, "display_text");
        if (!*text) text = Str(payload, "content");
        if (!*text) text = Str(payload, "text");
        if (*text) {
            ApplyLiveText(found->text, text, !delta);
        }
        if (done || full) {
            found->final = true;
        }
        Publish(*found, tts_started);
    }

    std::function<void(const char*, const char*, const std::string&)> emit_;
    std::atomic<bool>& abort_;
    std::array<Message, 4> messages_{};
    std::unique_ptr<char[], PsramDeleter> line_, ack_;
    std::string note_, parent_, last_user_, answer_;
    size_t next_ = 0, used_ = 0, ack_length_ = 0;
    double last_sequence_ = 0;
    int64_t last_event_us_ = 0, last_content_us_ = 0;
    int note_status_ = 0, reply_status_ = 0;
    bool agent_busy_ = false, overflow_ = false, user_shown_ = false;
};

} // namespace

MuseProtocol::MuseProtocol() {
    events_ = xEventGroupCreate();
}

MuseProtocol::~MuseProtocol() {
    CloseAudioChannel();
    if (events_) {
        vEventGroupDelete(events_);
    }
    if (worker_done_) {
        vSemaphoreDelete(worker_done_);
    }
}

void MuseProtocol::Event(const char* type, const char* state, const std::string& text) {
    JsonPtr root(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddStringToObject(root.get(), "type", type);
    if (state) {
        cJSON_AddStringToObject(root.get(), "state", state);
    }
    if (!text.empty()) {
        cJSON_AddStringToObject(root.get(), "text", text.c_str());
    }
    if (on_incoming_json_) {
        on_incoming_json_(root.get());
    }
}

VoiceEngine* MuseProtocol::Engine() {
    auto& audio = AudioRuntime::GetInstance().Service();
    return audio.EngineMode() && audio.Engine().Running() ? &audio.Engine() : nullptr;
}

bool MuseProtocol::OpenAudioChannel() {
    if (opened_.load()) {
        return true;
    }
    closing_.store(false);
    abort_reply_.store(false);
    error_occurred_ = false;
    xEventGroupClearBits(events_, kRxReadyBit | kClosedBit | kSubmitBit);

    if (!valet::muse::IsPaired()) {
        SetError("Muse 尚未配对，请在设置中完成蓝牙配对");
        return false;
    }

    auto creds = std::make_unique<valet::muse::Credentials>();
    if (!valet::muse::LoadCredentials(creds.get())) {
        SetError("Muse 凭据读取失败，请重新配对");
        return false;
    }

    char node[16]{};
    valet::muse::GetNodeId(node);

    VmInfo vm;
    int status = FetchVm(creds->access, vm);
    if (status == 401 || status == 403) {
        if (RefreshCredentials(*creds, node) == 200) {
            status = FetchVm(creds->access, vm);
        }
    }
    mbedtls_platform_zeroize(creds.get(), sizeof(*creds));
    creds.reset();

    if (status != 200 || vm.id.empty()) {
        SetError("Muse 服务连接失败，请检查网络或重新配对");
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(rx_mutex_);
        rx_queue_.clear();
        rx_partial_.clear();
    }

    socket_ = Board::GetInstance().GetNetwork()->CreateWebSocket(1);
    if (!socket_) {
        SetError("无法创建 Muse WebSocket 连接");
        return false;
    }
    socket_->SetReceiveBufferSize(kBytesCapacity);
    socket_->SetHeader("Authorization", vm.authorization.c_str());
    socket_->SetHeader("User-Agent", "AI-Passport-Muse/1");
    socket_->OnData([this](const char* data, size_t count, bool binary) {
        if (!binary || count == 0) {
            return;
        }
        std::lock_guard<std::mutex> lock(rx_mutex_);
        const auto* bytes = reinterpret_cast<const uint8_t*>(data);
        rx_queue_.emplace_back(bytes, bytes + count);
        xEventGroupSetBits(events_, kRxReadyBit);
    });
    socket_->OnDisconnected([this]() {
        xEventGroupSetBits(events_, kClosedBit);
        if (!closing_.load() && opened_.load()) {
            SetError("Muse 连接已断开，请重新进入");
        }
    });

    const std::string ws_url = EncodeVmUrl(vm.id);
    mbedtls_platform_zeroize(vm.authorization.data(), vm.authorization.size());
    if (!socket_->Connect(ws_url.c_str())) {
        socket_.reset();
        SetError("无法连接 Muse 云端通道");
        return false;
    }

    session_ = std::make_unique<Session>(*this);
    if (!session_->Allocate()) {
        session_.reset();
        socket_.reset();
        SetError("Muse 会话内存分配失败");
        return false;
    }
    if (!session_->Handshake()) {
        session_.reset();
        socket_.reset();
        SetError("Muse Noise 加密握手失败");
        return false;
    }
    if (!session_->RegisterDevice(node)) {
        session_.reset();
        socket_.reset();
        SetError("Muse 设备注册失败");
        return false;
    }

    input_decoder_ = std::make_unique<OpusDecoderWrapper>(16000, 1, 60);
    if (auto* engine = Engine()) {
        engine->DropMic();
    }
    opened_.store(true);
    StartWorker();
    if (on_audio_channel_opened_) {
        on_audio_channel_opened_();
    }
    if (on_connected_) {
        on_connected_();
    }
    return true;
}

void MuseProtocol::CloseAudioChannel() {
    const bool was_open = opened_.exchange(false);
    closing_.store(true);
    abort_reply_.store(true);
    recording_.store(false);
    submit_pending_.store(false);
    if (events_) {
        xEventGroupSetBits(events_, kClosedBit | kSubmitBit);
    }
    StopWorker();
    if (socket_) {
        socket_->Close();
        socket_.reset();
    }
    session_.reset();
    input_decoder_.reset();
    {
        std::lock_guard<std::mutex> lock(record_mutex_);
        std::vector<int16_t>().swap(recording_pcm_);
        pending_text_.clear();
    }
    if (was_open && on_audio_channel_closed_) {
        on_audio_channel_closed_();
    }
}

bool MuseProtocol::IsAudioChannelOpened() const {
    return opened_.load() && !error_occurred_ && socket_ && socket_->IsConnected();
}

void MuseProtocol::SendStartListening(ListeningMode) {
    if (!IsAudioChannelOpened()) {
        ESP_LOGW(TAG, "StartListening ignored: channel not open");
        return;
    }
    ESP_LOGI(TAG, "StartListening (engine=%d)", Engine() ? 1 : 0);
    abort_reply_.store(true);
    {
        std::lock_guard<std::mutex> lock(record_mutex_);
        recording_pcm_.clear();
        recording_pcm_.reserve(16000 * 10);
    }
    if (input_decoder_) {
        input_decoder_->ResetState();
    }
    if (auto* engine = Engine()) {
        engine->DropMic();
    }
    submit_pending_.store(false);
    recording_.store(true);
}

bool MuseProtocol::SendAudio(std::unique_ptr<AudioStreamPacket> packet) {
    if (Engine()) {
        return true;
    }
    if (!IsAudioChannelOpened() || !recording_.load() || !input_decoder_) {
        return true;
    }
    std::vector<int16_t> pcm;
    if (!input_decoder_->Decode(std::move(packet->payload), pcm)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(record_mutex_);
    if (recording_pcm_.size() + pcm.size() > 16000 * 30) {
        recording_.store(false);
        SetError("录音最多 30 秒，请松手后重新提问");
        return false;
    }
    recording_pcm_.insert(recording_pcm_.end(), pcm.begin(), pcm.end());
    return true;
}

void MuseProtocol::SendStopListening() {
    if (!recording_.exchange(false)) {
        ESP_LOGW(TAG, "StopListening ignored: not recording");
        return;
    }
    ESP_LOGI(TAG, "StopListening (samples=%u)", static_cast<unsigned>(recording_pcm_.size()));
    submit_at_us_ = esp_timer_get_time();
    submit_pending_.store(true);
    xEventGroupSetBits(events_, kSubmitBit);
}

#if CONFIG_VALET_DEV_LINK
namespace {
std::mutex s_muse_test_mutex;
std::string s_muse_test_question;
} // namespace
void MuseProtocol::SetTestQuestion(const std::string& text) {
    std::lock_guard<std::mutex> lock(s_muse_test_mutex);
    s_muse_test_question = text;
}
#endif

void MuseProtocol::SendAbortSpeaking() {
    abort_reply_.store(true);
    Event("tts", "stop");
}

bool MuseProtocol::AskText(const std::string& question) {
    if (question.empty() || !IsAudioChannelOpened()) {
        return false;
    }
    abort_reply_.store(true);
    const auto note = valet::ReadingQuoteNote();
    const std::string full = note.empty() ? question : question + "\n\n" + note;
    {
        std::lock_guard<std::mutex> lock(record_mutex_);
        pending_text_ = full;
    }
    Event("stt", nullptr, question);
    xEventGroupSetBits(events_, kSubmitBit);
    return true;
}

void MuseProtocol::StartWorker() {
    if (worker_) {
        return;
    }
    if (!worker_done_) {
        worker_done_ = xSemaphoreCreateBinary();
    }
    xSemaphoreTake(worker_done_, 0);
    worker_stop_.store(false);
    if (FirmwareCreateTask(
            [](void* arg) {
                auto* self = static_cast<MuseProtocol*>(arg);
                self->RunWorker();
                xSemaphoreGive(self->worker_done_);
                vTaskSuspend(nullptr);
            },
            "muse_worker", 10240, this, 5, &worker_, tskNO_AFFINITY,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        worker_ = nullptr;
        ESP_LOGE(TAG, "muse_worker create failed");
    }
}

void MuseProtocol::StopWorker() {
    if (!worker_) {
        return;
    }
    worker_stop_.store(true);
    xEventGroupSetBits(events_, kClosedBit | kSubmitBit);
    if (xSemaphoreTake(worker_done_, pdMS_TO_TICKS(3000)) != pdTRUE) {
        ESP_LOGW(TAG, "muse_worker did not stop in time");
    }
    while (eTaskGetState(worker_) != eSuspended) {
        vTaskDelay(1);
    }
    vTaskDeleteWithCaps(worker_);
    worker_ = nullptr;
}

void MuseProtocol::RunWorker() {
    int16_t frame[VoiceEngine::kFrame];
    while (!worker_stop_.load() && !closing_.load()) {
        if (VoiceEngine* engine = Engine()) {
            int64_t at = 0;
            if (engine->ReadMic(frame, 40, &at)) {
                if (submit_pending_.load() && at > submit_at_us_) {
                    if (submit_pending_.exchange(false)) {
                        (void)SubmitRecording();
                    }
                } else if (recording_.load()) {
                    std::lock_guard<std::mutex> lock(record_mutex_);
                    if (recording_pcm_.size() + VoiceEngine::kFrame <= 16000 * 30) {
                        recording_pcm_.insert(recording_pcm_.end(), frame, frame + VoiceEngine::kFrame);
                    } else if (recording_.exchange(false)) {
                        SetError("录音最多 30 秒，请松手后重新提问");
                    }
                }
            } else if (submit_pending_.exchange(false)) {
                (void)SubmitRecording();
            }
        } else {
            const EventBits_t bits = xEventGroupWaitBits(events_, kSubmitBit | kClosedBit, pdTRUE, pdFALSE,
                                                         pdMS_TO_TICKS(100));
            if (bits & kClosedBit) {
                break;
            }
            if (submit_pending_.exchange(false)) {
                (void)SubmitRecording();
                continue;
            }
        }

        std::string text;
        {
            std::lock_guard<std::mutex> lock(record_mutex_);
            if (!pending_text_.empty()) {
                text = std::move(pending_text_);
                pending_text_.clear();
            }
        }
        if (!text.empty()) {
            (void)SubmitText(text);
        }
    }
}

bool MuseProtocol::SubmitRecording() {
#if CONFIG_VALET_DEV_LINK
    {
        std::string test_q;
        {
            std::lock_guard<std::mutex> lock(s_muse_test_mutex);
            if (!s_muse_test_question.empty()) {
                test_q = std::move(s_muse_test_question);
                s_muse_test_question.clear();
            }
        }
        if (!test_q.empty()) {
            {
                std::lock_guard<std::mutex> lock(record_mutex_);
                recording_pcm_.clear();
            }
            ESP_LOGI(TAG, "SubmitRecording -> test question (%u bytes)", static_cast<unsigned>(test_q.size()));
            Event("stt", nullptr, test_q);
            return SubmitText(test_q);
        }
    }
#endif
    std::vector<int16_t> samples;
    {
        std::lock_guard<std::mutex> lock(record_mutex_);
        samples.swap(recording_pcm_);
    }
    ESP_LOGI(TAG, "SubmitRecording: %u samples", static_cast<unsigned>(samples.size()));
    if (samples.size() < 1600 || !session_) {
        return false;
    }

    abort_reply_.store(false);
    const size_t total = samples.size();
    const size_t start = total > 8000 ? 1920 : 0;
    const size_t peak_end = total > 8000 ? total - 960 : total;
    const uint32_t pcm_bytes = static_cast<uint32_t>((total - start) * sizeof(int16_t));

    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t peak = 1;
    for (size_t i = start; i < peak_end; ++i) {
        const int32_t x = samples[i];
        if (i == start) {
            x1 = x;
        }
        const int32_t y = (31 * (y1 + x - x1)) / 32;
        x1 = x;
        y1 = y;
        peak = std::max(peak, y < 0 ? -y : y);
    }
    const int32_t gain_q8 = std::clamp<int32_t>((22000 * 256) / peak, 256, 2048);

    constexpr char kHead[] =
        "{\"message\":\"\",\"output_modality\":\"text\",\"device\":\"mcu-wearable\",\"items\":["
        "{\"type\":\"file\",\"mime_type\":\"audio/wav\",\"filename\":\"voice_note.wav\",\"data_base64\":\"";
    if (!session_->Request(ServiceType::Daemon, kNoteStream, "/chat/stream", {}, false) ||
        !session_->Body(ServiceType::Daemon, kNoteStream, SpanFromStr(kHead))) {
        SetError("Muse 语音发送失败");
        return false;
    }

    uint8_t chunk[kUploadChunk]{};
    unsigned char encoded[kUploadChunk / 3 * 4 + 1]{};
    std::memcpy(chunk, "RIFF", 4);
    PutLe(chunk + 4, pcm_bytes + 36, 4);
    std::memcpy(chunk + 8, "WAVEfmt ", 8);
    PutLe(chunk + 16, 16, 4);
    PutLe(chunk + 20, 1, 2);
    PutLe(chunk + 22, 1, 2);
    PutLe(chunk + 24, 16000, 4);
    PutLe(chunk + 28, 32000, 4);
    PutLe(chunk + 32, 2, 2);
    PutLe(chunk + 34, 16, 2);
    std::memcpy(chunk + 36, "data", 4);
    PutLe(chunk + 40, pcm_bytes, 4);

    x1 = 0;
    y1 = 0;
    size_t header = 44;
    for (size_t idx = start; idx < total;) {
        const size_t max_samples = (sizeof(chunk) - header) / 2;
        const size_t n = std::min(max_samples, total - idx);
        for (size_t k = 0; k < n; ++k) {
            const int32_t x = samples[idx + k];
            if (idx == start && k == 0) {
                x1 = x;
            }
            const int32_t y = (31 * (y1 + x - x1)) / 32;
            x1 = x;
            y1 = y;
            const int32_t v = std::clamp<int32_t>((y * gain_q8) >> 8, -32768, 32767);
            chunk[header + k * 2] = static_cast<uint8_t>(v);
            chunk[header + k * 2 + 1] = static_cast<uint8_t>(v >> 8);
        }
        size_t written = 0;
        if (mbedtls_base64_encode(encoded, sizeof(encoded), &written, chunk, header + n * 2) != 0 ||
            !session_->Body(ServiceType::Daemon, kNoteStream, {encoded, written})) {
            SetError("Muse 语音上传中断");
            return false;
        }
        idx += n;
        header = 0;
    }

    if (closing_.load() ||
        !session_->Request(ServiceType::Daemon, kReplyStream, "/chat/subscribe", SpanFromStr("{}"), true) ||
        !session_->Body(ServiceType::Daemon, kNoteStream, SpanFromStr("\"}]}"), true)) {
        SetError("Muse 订阅回复失败");
        return false;
    }

    ReplyReader reader([this](const char* type, const char* state, const std::string& text) { Event(type, state, text); },
                       abort_reply_, true);
    const bool read_ok = reader.Read(*session_);
    ESP_LOGI(TAG, "SubmitText Read -> %d", read_ok ? 1 : 0);
    return read_ok;
}

bool MuseProtocol::SubmitText(const std::string& question) {
    if (!session_) {
        return false;
    }
    abort_reply_.store(false);
    JsonPtr root(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddStringToObject(root.get(), "message", question.c_str());
    cJSON_AddStringToObject(root.get(), "output_modality", "text");
    cJSON_AddStringToObject(root.get(), "device", "mcu-wearable");
    char* raw = cJSON_PrintUnformatted(root.get());
    if (!raw) {
        return false;
    }
    const bool ok = session_->Request(ServiceType::Daemon, kReplyStream, "/chat/subscribe", SpanFromStr("{}"), true) &&
                    session_->Request(ServiceType::Daemon, kNoteStream, "/chat/stream", SpanFromStr(raw), true);
    cJSON_free(raw);
    if (!ok) {
        SetError("Muse 文本发送失败");
        return false;
    }
    ReplyReader reader([this](const char* type, const char* state, const std::string& text) { Event(type, state, text); },
                       abort_reply_, true);
    const bool read_ok = reader.Read(*session_);
    ESP_LOGI(TAG, "SubmitText Read -> %d", read_ok ? 1 : 0);
    return read_ok;
}
