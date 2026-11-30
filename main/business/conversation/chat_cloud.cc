#include "business/conversation/chat_cloud.h"

// 写 NVS 的几个保存函数放在这里而不是头文件里：它们用异常处理内存不足，
// 头文件保持不含 try，Valet 不用异常的文件（见 main/CMakeLists.txt）也能包含它。

bool ChatCloudSaveProvider(ChatCloudProvider provider) try {
    if (static_cast<int>(provider) < 0 || static_cast<int>(provider) >= kChatCloudProviderCount) {
        return false;
    }
    Settings settings("chat_cloud", true);
    if (!settings.SetInt("provider", static_cast<int>(provider)) || !settings.Commit()) {
        return false;
    }
    ChatCloudDetailsaved.store(provider, std::memory_order_release);
    return true;
} catch (const std::bad_alloc&) {
    ESP_LOGE("ChatCloud", "operation=save_provider result=no_memory");
    return false;
}

bool ChatCloudSaveBookAsk(ChatCloudBookAsk choice) try {
    Settings settings("chat_cloud", true);
    if (!settings.SetInt("book_ask", static_cast<int>(choice)) || !settings.Commit()) {
        return false;
    }
    chat_cloud_detail_book_ask.store(choice, std::memory_order_release);
    return true;
} catch (const std::bad_alloc&) {
    ESP_LOGE("ChatCloud", "operation=save_book_ask result=no_memory");
    return false;
}

bool ChatCloudSaveLocalTtsEnabled(bool enabled) try {
    Settings settings("chat_cloud", true);
    bool ok = true;
    for (const char* key : {"bw_tts", "agent_tts", "yx_tts", "xz_tts"}) ok = settings.SetBool(key, enabled) && ok;
    if (!ok || !settings.Commit()) {
        return false;
    }
    chat_cloud_detail_local_tts.store(enabled, std::memory_order_release);
    return true;
} catch (const std::bad_alloc&) {
    ESP_LOGE("ChatCloud", "operation=save_local_tts result=no_memory");
    return false;
}
