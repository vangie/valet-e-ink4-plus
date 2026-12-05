#pragma once

#include <atomic>
#include <new>
#include <string>
#include <esp_log.h>
#include "sdkconfig.h"
#include "infra/network/cloud_configuration.h"
#include "infra/network/endpoints/api_endpoints.h"
#include "infra/storage/settings.h"
#include "config.h"
#include "custom_chat_config.h"
#include "assistant_profiles.h"

// Valet：第四个云服务「自建」接自己的助理（OpenClaw / Hermes）。换云服务不重启，所以正在用的云服务是原子变量。
enum class ChatCloudProvider { Baiwen = 0, Xiaozhi = 1, Yunxin = 2, Custom = 3 };
inline constexpr int kChatCloudProviderCount = 4;
inline constexpr ChatCloudProvider kChatCloudDefaultProvider =
    static_cast<ChatCloudProvider>(BOARD_CHAT_PROVIDER_DEFAULT);
static_assert(BOARD_CHAT_PROVIDER_DEFAULT >= 0 && BOARD_CHAT_PROVIDER_DEFAULT < 3);

// 书里提问（正文选字、问这一页、书页下方的悬窗）找谁：跟「谁来回答」走，或单独选官方云 / 自己的助理。
enum class ChatCloudBookAsk { Follow = 0, Official = 1, Custom = 2 };

inline std::atomic<ChatCloudProvider> ChatCloudDetailsaved{kChatCloudDefaultProvider};
inline std::atomic<ChatCloudProvider> ChatCloudDetailactive{kChatCloudDefaultProvider};
inline std::atomic<bool> chat_cloud_detail_local_tts{true};
inline std::atomic<ChatCloudBookAsk> chat_cloud_detail_book_ask{ChatCloudBookAsk::Follow};

// 每个云服务各存一份「回答出声」开关；Valet 的静音按钮一次写全部（见 ChatCloudSaveLocalTtsEnabled）。
inline const char* ChatCloudTtsKey(ChatCloudProvider provider) {
    return provider == ChatCloudProvider::Custom ? "agent_tts"
         : provider == ChatCloudProvider::Yunxin ? "yx_tts"
         : provider == ChatCloudProvider::Xiaozhi ? "xz_tts" : "bw_tts";
}

/** @brief 在内部 RAM 启动任务中加载云服务配置，须先于界面和网络任务执行 */
inline void ChatCloudInitializeFromNvs() {
    valet::InitializeAssistantProfiles();
    Settings settings("chat_cloud");
    const int stored = settings.GetInt("provider", static_cast<int>(kChatCloudDefaultProvider));
    const auto provider = stored >= 0 && stored < kChatCloudProviderCount ? static_cast<ChatCloudProvider>(stored)
                                                                          : kChatCloudDefaultProvider;
    ChatCloudDetailactive.store(provider, std::memory_order_release);
    ChatCloudDetailsaved.store(provider, std::memory_order_release);
    chat_cloud_detail_local_tts.store(settings.GetBool(ChatCloudTtsKey(provider), true), std::memory_order_release);
    const int book = settings.GetInt("book_ask", 0);
    chat_cloud_detail_book_ask.store(book >= 0 && book <= 2 ? static_cast<ChatCloudBookAsk>(book) : ChatCloudBookAsk::Follow,
                                     std::memory_order_release);
}

/** @brief 获取已成功保存的云服务选择 */
inline ChatCloudProvider ChatCloudSavedProvider() {
    return ChatCloudDetailsaved.load(std::memory_order_acquire);
}

/** @brief 获取正在使用的云服务；换云服务不重启，运行中可能变 */
inline ChatCloudProvider ChatCloudActiveProvider() {
    return ChatCloudDetailactive.load(std::memory_order_acquire);
}

/**
 * @brief 把 provider 设为正在用的（不改保存的选择），并读回它自己的「回答出声」开关
 * @note 只在会话线程上调（读 NVS），且旧的对话通道已经拆掉之后。
 */
inline void ChatCloudActivateProvider(ChatCloudProvider provider) {
    Settings settings("chat_cloud");
    chat_cloud_detail_local_tts.store(
        settings.GetBool(ChatCloudTtsKey(provider), chat_cloud_detail_local_tts.load(std::memory_order_acquire)),
        std::memory_order_release);
    ChatCloudDetailactive.store(provider, std::memory_order_release);
}

/**
 * @brief 在内部 RAM 任务中保存云服务选择，成功提交后发布内存快照
 * @return 成功返回 true；失败保留原选择。换成正在用的由 ConversationController::SwitchProvider 完成，不重启。
 */
bool ChatCloudSaveProvider(ChatCloudProvider provider);

/** @brief 书里提问的选择 */
inline ChatCloudBookAsk ChatCloudBookAskChoice() {
    return chat_cloud_detail_book_ask.load(std::memory_order_acquire);
}

/** @brief 书里提问实际用哪一个云服务 */
inline ChatCloudProvider ChatCloudBookProvider() {
    switch (ChatCloudBookAskChoice()) {
        case ChatCloudBookAsk::Official: return kChatCloudDefaultProvider;
        case ChatCloudBookAsk::Custom: return ChatCloudProvider::Custom;
        default: return ChatCloudSavedProvider();
    }
}

/** @brief 保存书里提问的选择；内部 RAM 任务调用（写 NVS） */
bool ChatCloudSaveBookAsk(ChatCloudBookAsk choice);

/** @brief 查询当前服务是否为小智 */
inline bool ChatCloudIsXiaozhi() {
    return ChatCloudActiveProvider() == ChatCloudProvider::Xiaozhi;
}

/** @brief 查询当前服务是否为网易云信 */
inline bool ChatCloudIsYunxin() {
    return ChatCloudActiveProvider() == ChatCloudProvider::Yunxin;
}

/** @brief 查询当前服务是否为「自建」（自己的助理） */
inline bool ChatCloudIsCustom() {
    return ChatCloudActiveProvider() == ChatCloudProvider::Custom;
}

/** @brief 查询当前服务是否使用小智兼容协议 */
inline bool ChatCloudUsesXiaozhiProtocol() {
    return ChatCloudIsXiaozhi() || ChatCloudIsYunxin();
}

/** @brief 正在用的助理的连接信息；没有助理时为空 */
inline custom_chat::Config ChatCloudCustomConfig() {
    const auto profiles = valet::LoadAssistantProfiles();
    if (const auto* active = profiles.Active()) return active->connection;
    return {};
}

/** @brief 通话只属于自己的助理：选了「自建」并且连着一个助理，才有通话入口 */
inline bool ChatCloudHasCallEntry() {
    if (!ChatCloudIsCustom()) {
        return false;
    }
    const auto profiles = valet::LoadAssistantProfiles();
    const auto* active = profiles.Active();
    return active != nullptr && custom_chat::BackendSupportsCall(active->connection.backend);
}

/** @brief 书里（阅读卡片、悬窗）有没有通话：书里提问用的是自己的助理，且该助理支持通话 */
inline bool ChatCloudBookHasCallEntry() {
    if (ChatCloudBookProvider() != ChatCloudProvider::Custom) {
        return false;
    }
    const auto profiles = valet::LoadAssistantProfiles();
    const auto* active = profiles.Active();
    return active != nullptr && custom_chat::BackendSupportsCall(active->connection.backend);
}

/** @brief 有没有一个配好的助理 */
inline bool ChatCloudCustomConfigured() {
    const auto profiles = valet::LoadAssistantProfiles();
    const auto* active = profiles.Active();
    return active && valet::ValidProfile(*active);
}

/** @brief 读取当前服务已成功保存的本地播报开关 */
inline bool ChatCloudLocalTtsEnabled() {
    return chat_cloud_detail_local_tts.load(std::memory_order_acquire);
}

/** @brief 只改内存里的开关（悬窗喇叭按钮先生效，NVS 随后写） */
inline void ChatCloudSetLocalTtsImmediate(bool enabled) {
    chat_cloud_detail_local_tts.store(enabled, std::memory_order_release);
}

/** @brief 查询当前服务是否允许语音播报；Valet 的静音对所有云服务都生效 */
inline bool ChatCloudSpeechPlaybackEnabled() {
    return ChatCloudLocalTtsEnabled();
}

/**
 * @brief 在内部 RAM 任务中保存本地播报开关，成功提交后才更新内存状态
 * @note Valet：静音是一个全局开关，跨选字、查字典、换云服务都保持，所以四个云服务一起写。
 */
bool ChatCloudSaveLocalTtsEnabled(bool enabled);

/** @brief 查询当前服务是否具备建立会话所需的配置 */
inline bool ChatCloudAvailable() {
    return ChatCloudIsCustom() ? ChatCloudCustomConfigured() : ChatCloudUsesXiaozhiProtocol() || ApiHasHost();
}

/** @brief 书里提问用的那一个能不能用（自建要有一个配好的助理；百问要有服务地址） */
inline bool ChatCloudBookProviderReady() {
    const auto provider = ChatCloudBookProvider();
    if (provider == ChatCloudProvider::Custom) return ChatCloudCustomConfigured();
    return provider != ChatCloudProvider::Baiwen || ApiHasHost();
}

/** @brief 获取当前服务的 WebSocket 配置域 */
inline const char* ChatCloudWebsocketNamespace() {
    return ChatCloudIsYunxin() ? "yx_websocket" : ChatCloudIsXiaozhi() ? "xz_websocket" : "websocket";
}

/** @brief 获取当前服务的 MQTT 配置域 */
inline const char* ChatCloudMqttNamespace() {
    return ChatCloudIsYunxin() ? "yx_mqtt" : ChatCloudIsXiaozhi() ? "xz_mqtt" : "mqtt";
}

/** @brief 根据当前设备标识生成云信实时服务入口，仅用于网络请求 */
inline std::string ChatCloudYunxinWebsocketUrl(const std::string& mac) {
    return std::string(yunxin_websocket_url) + "?device_id=" + mac + "&app_key=" + yunxin_app_key;
}

/** @brief 获取云信请求所需凭证，调用方不得记录其内容 */
inline const char* ChatCloudYunxinToken() {
    return yunxin_token;
}

/** @brief 获取当前兼容协议的配置更新入口 */
inline const char* ChatCloudChatOtaUrl() {
    return ChatCloudIsYunxin() ? yunxin_ota_url : xiaozhi_ota_url;
}

/** @brief 为基础设施提供本次会话的产品配置快照，不记录凭据。 */
inline CloudConfiguration ChatCloudConfiguration(const std::string& device_id) {
    CloudConfiguration config;
    config.available = ChatCloudAvailable();
    config.separate_chat_configuration = ChatCloudUsesXiaozhiProtocol();
    config.websocket_namespace = ChatCloudWebsocketNamespace();
    config.mqtt_namespace = ChatCloudMqttNamespace();
    config.chat_configuration_url = ChatCloudChatOtaUrl();
    if (ChatCloudIsYunxin()) {
        config.websocket_url = ChatCloudYunxinWebsocketUrl(device_id);
        config.websocket_token = ChatCloudYunxinToken();
        config.websocket_version = 1;
    }
    return config;
}
