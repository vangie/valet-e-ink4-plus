#include "net_proxy.h"
#include <mutex>
#include <vector>
#include <unistd.h>
#include <algorithm>
#include <cstring>
#include <arpa/inet.h>
#include <esp_crt_bundle.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <sys/socket.h>
#include "esp_ssl.h"

static const char *TAG = "EspSsl";

EspSsl::EspSsl() {
    event_group_ = xEventGroupCreate();
}

EspSsl::~EspSsl() {
    Disconnect();

    if (event_group_ != nullptr) {
        vEventGroupDelete(event_group_);
        event_group_ = nullptr;
    }
}

#ifdef CONFIG_ESP_TLS_CLIENT_SESSION_TICKETS
// 每个主机记一份上次的 TLS 会话：下次连同一主机时带上，服务器认就跳过证书和密钥交换（实测整套握手 ~1.7 s）。
// 服务器不认就自动走完整握手，结果一样。只存在内存里，重启后第一次照常完整握手。
namespace {
std::mutex s_sessions_mutex;
struct SavedSession { std::string host; int port; esp_tls_client_session_t* session; };
std::vector<SavedSession> s_sessions;

esp_tls_client_session_t* TakeSession(const std::string& host, int port) {
    std::lock_guard<std::mutex> lock(s_sessions_mutex);
    for (auto it = s_sessions.begin(); it != s_sessions.end(); ++it) {
        if (it->host == host && it->port == port) { auto* session = it->session; s_sessions.erase(it); return session; }
    }
    return nullptr;
}

void KeepSession(const std::string& host, int port, esp_tls_client_session_t* session) {
    if (!session) return;
    std::lock_guard<std::mutex> lock(s_sessions_mutex);
    for (auto& item : s_sessions) {
        if (item.host == host && item.port == port) { esp_tls_free_client_session(item.session); item.session = session; return; }
    }
    if (s_sessions.size() >= 4) { esp_tls_free_client_session(s_sessions.front().session); s_sessions.erase(s_sessions.begin()); }
    s_sessions.push_back({host, port, session});
}
}  // namespace
#endif

bool EspSsl::Connect(const std::string& host, int port) {
    if (!event_group_) {
        last_error_ = ENOMEM;
        ESP_LOGE(TAG, "operation=connect stage=event_group result=no_memory");
        return false;
    }
    if (tls_client_ != nullptr) {
        ESP_LOGE(TAG, "tls client has been initialized");
        return false;
    }

    tls_client_ = esp_tls_init();
    if (tls_client_ == nullptr) {
        ESP_LOGE(TAG, "Failed to initialize TLS");
        return false;
    }

    esp_tls_cfg_t cfg = {};
    if (ca_pem_.empty()) {
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
    } else {
        cfg.cacert_buf = reinterpret_cast<const unsigned char*>(ca_pem_.c_str());
        cfg.cacert_bytes = ca_pem_.size() + 1;
    }
    if (request_deadline_us_) {
        const int64_t remaining_ms = (request_deadline_us_ - esp_timer_get_time()) / 1000;
        if (remaining_ms <= 0) {
            last_error_ = ETIMEDOUT;
            esp_tls_conn_destroy(tls_client_);
            tls_client_ = nullptr;
            return false;
        }
        cfg.timeout_ms = int(remaining_ms);
    } else {
        // esp-tls 只在给了总时限时才结束握手重试：不给的话，对端不回应时
        // 每 10 秒读超时一次、无限重试，调用方永远等不到结果。
        cfg.timeout_ms = 20000;
    }

    if (net_proxy::Applies(host)) {
        int open_error = 0;
        const int fd = net_proxy::Open(host, port, request_deadline_us_, &open_error);
        if (fd < 0) {
            last_error_ = open_error;
            esp_tls_conn_destroy(tls_client_);
            tls_client_ = nullptr;
            return false;
        }
        // esp-tls sets these on a socket it opens itself; without them a silent peer blocks the handshake for ever.
        if (cfg.timeout_ms <= 0) cfg.timeout_ms = 20000;
        timeval limit{};
        limit.tv_sec = cfg.timeout_ms / 1000;
        limit.tv_usec = (cfg.timeout_ms % 1000) * 1000;
        if (limit.tv_sec == 0 && limit.tv_usec == 0) limit.tv_usec = 1000;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
        // The socket now belongs to the TLS context: esp_tls_conn_destroy closes it. Starting
        // from "connecting" makes esp-tls skip its own connect and go straight to the handshake.
        if (esp_tls_set_conn_sockfd(tls_client_, fd) != ESP_OK ||
            esp_tls_set_conn_state(tls_client_, ESP_TLS_CONNECTING) != ESP_OK) {
            close(fd);
            last_error_ = -1;
            esp_tls_conn_destroy(tls_client_);
            tls_client_ = nullptr;
            return false;
        }
    }
#ifdef CONFIG_ESP_TLS_CLIENT_SESSION_TICKETS
    esp_tls_client_session_t* offered = TakeSession(host, port);
    cfg.client_session = offered;
#endif
    int ret = esp_tls_conn_new_sync(host.c_str(), host.length(), port, &cfg, tls_client_);
#ifdef CONFIG_ESP_TLS_CLIENT_SESSION_TICKETS
    if (offered) esp_tls_free_client_session(offered);
    if (ret == 1) KeepSession(host, port, esp_tls_get_client_session(tls_client_));
#endif
    if (ret != 1) {
        esp_tls_error_handle_t last_error;
        if (esp_tls_get_error_handle(tls_client_, &last_error) == ESP_OK) {
            int error_code, error_flags;
            esp_err_t err = esp_tls_get_and_clear_last_error(last_error, &error_code, &error_flags);
            last_error_ = err;
        } else {
            last_error_ = -1;
            ESP_LOGE(TAG, "Failed to get error handle");
        }
        esp_tls_conn_destroy(tls_client_);
        tls_client_ = nullptr;
        return false;
    }

    int sockfd = -1;
    const esp_err_t socket_result = esp_tls_get_conn_sockfd(tls_client_, &sockfd);
    if (socket_result != ESP_OK || sockfd < 0) {
        last_error_ = socket_result != ESP_OK ? socket_result : EBADF;
        ESP_LOGE(TAG, "TLS receive socket unavailable: code=%d", last_error_.load());
        esp_tls_conn_destroy(tls_client_);
        tls_client_ = nullptr;
        return false;
    }
    // 握手完成后仅缩短单次接收等待，让主动关闭通过退出标志完成，不中断底层 TLS 读取。
    timeval receive_slice{};
    receive_slice.tv_usec = 200000;
    if (setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &receive_slice, sizeof(receive_slice)) != 0) {
        last_error_ = errno;
        ESP_LOGE(TAG, "TLS receive timeout setup failed: socket_errno=%d", last_error_.load());
        esp_tls_conn_destroy(tls_client_);
        tls_client_ = nullptr;
        return false;
    }

    disconnecting_.store(false);
    connected_ = true;

    xEventGroupClearBits(event_group_, ESP_SSL_EVENT_RECEIVE_TASK_EXIT);
    const auto task_result = xTaskCreate([](void* arg) {
        EspSsl* ssl = (EspSsl*)arg;
        try {
            ssl->ReceiveTask();
        } catch (...) {
            ssl->last_error_ = ENOMEM;
            ssl->connected_.store(false);
            if (ssl->disconnect_callback_) {
                ssl->disconnect_callback_();
            }
            ESP_LOGE(TAG, "operation=receive result=no_memory");
        }
        xEventGroupSetBits(ssl->event_group_, ESP_SSL_EVENT_RECEIVE_TASK_EXIT);
        vTaskDelete(NULL);
    }, "ssl_receive", 4096, this, 1, &receive_task_handle_);
    if (task_result != pdPASS) {
        last_error_ = ENOMEM;
        ESP_LOGE(TAG, "Failed to create TLS receive task");
        Disconnect();
        return false;
    }
    return true;
}

void EspSsl::Disconnect() {
    disconnecting_.store(true);
    connected_ = false;
    
    if (tls_client_ != nullptr) {
        // 套接字仍由 TLS 持有，接收任务退出后只释放一次，避免重复关闭及描述符复用。
        if (receive_task_handle_ != nullptr) {
            while (!(xEventGroupWaitBits(event_group_, ESP_SSL_EVENT_RECEIVE_TASK_EXIT,
                    pdFALSE, pdFALSE, pdMS_TO_TICKS(10000)) & ESP_SSL_EVENT_RECEIVE_TASK_EXIT)) {
                ESP_LOGW(TAG, "Waiting for TLS receive task before releasing connection");
            }
            receive_task_handle_ = nullptr;
        }

        esp_tls_conn_destroy(tls_client_);
        tls_client_ = nullptr;
    }
}

/* CONFIG_MBEDTLS_SSL_RENEGOTIATION should be disabled in sdkconfig.
 * Otherwise, invalid memory access may be triggered.
 */
int EspSsl::Send(const std::string& data) {
    if (!connected_) {
        ESP_LOGE(TAG, "Not connected");
        return -1;
    }

    size_t total_sent = 0;
    size_t data_size = data.size();
    const char* data_ptr = data.data();
    
    while (total_sent < data_size) {
        if (request_deadline_us_ && esp_timer_get_time() >= request_deadline_us_) {
            last_error_ = ETIMEDOUT;
            return -1;
        }
        if (request_deadline_us_) {
            const int64_t remaining = request_deadline_us_.load() - esp_timer_get_time();
            if (remaining <= 0) {
                last_error_ = ETIMEDOUT;
                return -1;
            }
            int socket = -1;
            timeval timeout{};
            timeout.tv_sec = remaining / 1000000;
            timeout.tv_usec = remaining % 1000000;
            if (esp_tls_get_conn_sockfd(tls_client_, &socket) != ESP_OK || socket < 0 ||
                setsockopt(socket, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) != 0) {
                last_error_ = errno;
                return -1;
            }
        }
        const size_t write_size = data_size - total_sent;
        int ret = esp_tls_conn_write(tls_client_, data_ptr + total_sent, write_size);

        if (ret == ESP_TLS_ERR_SSL_WANT_WRITE || ret == ESP_TLS_ERR_SSL_WANT_READ) {
            vTaskDelay(1);
            continue;
        }

        if (ret <= 0) {
            ESP_LOGE(TAG, "SSL send failed: ret=%d, errno=%d", ret, errno);
            return ret;
        }
        
        total_sent += ret;
    }
    
    return total_sent;
}

void EspSsl::ReceiveTask() {
    std::string data;
    while (connected_) {
        data.resize(1500);
        int ret = esp_tls_conn_read(tls_client_, data.data(), data.size());
        const int read_errno = errno;
        if (disconnecting_.load()) break;

        if (ret == ESP_TLS_ERR_SSL_WANT_READ) {
            continue;
        }

        if (ret <= 0) {
            if (ret < 0) {
                last_error_ = ret;
                ESP_LOGE(TAG, "SSL receive failed: tls_code=%d socket_errno=%d", ret, read_errno);
            }
            connected_ = false;
            // 接收失败或连接断开时调用断连回调
            if (disconnect_callback_) {
                disconnect_callback_();
            }
            break;
        }
        
        if (stream_callback_) {
            data.resize(ret);
            stream_callback_(data);
        }
    }
}

int EspSsl::GetLastError() {
    return last_error_;
}
