#ifndef DUAL_NETWORK_BOARD_H
#define DUAL_NETWORK_BOARD_H

#include "board.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <driver/gpio.h>
#include "board.h"

enum class NetworkType { WIFI = 0, CELLULAR = 1 };

// 「怎么上网」选的：只用 Wi-Fi、只用 4G，或自动（有存过的 Wi-Fi 就用，没有就 4G）
enum class NetworkMode {
    WIFI = 0,
    CELLULAR = 1,
    AUTO = 2
};

// 双网络板卡：Wi-Fi 和 4G 两个板卡对象都常驻（用到时才创建，之后不销毁），
// 同一时间只有一个在用。切换时停掉一个的射频、拉起另一个，不重启。
// 两个对象都不销毁：别的任务手里的 GetCurrentBoard() 引用即使过期也不会悬空。
class DualNetworkBoard : public Board {
private:
    std::unique_ptr<Board> wifi_board_;
    std::unique_ptr<Board> cell_board_;
    std::atomic<Board*> active_{nullptr};
    std::atomic<NetworkType> network_type_{NetworkType::CELLULAR};
    std::atomic<NetworkMode> network_mode_{NetworkMode::AUTO};
    NetworkEventCallback network_event_callback_;
    std::mutex switch_mu_;
    bool voice_network_held_ = false; // guarded by switch_mu_
    bool voice_restore_wifi_ = false;
    int32_t hardware_type_ = -1;

    // Cellular(NT26) pin configuration
    gpio_num_t cellular_tx_pin_;
    gpio_num_t cellular_rx_pin_;
    gpio_num_t cellular_dtr_pin_;
    gpio_num_t cellular_ri_pin_;

    // 保存网络类型到Settings
    bool SaveNetworkTypeToSettings(NetworkType type);
    // 取（必要时创建）某种网络的板卡对象
    Board& BoardFor(NetworkType type);
    Board& Active() const { return *active_.load(std::memory_order_acquire); }
    bool SwitchNetworkLocked(NetworkType type, bool save_preference);

protected:
    /** @brief SD 配置导入后初始化联网板；供电就绪时检测尚未确认的网络硬件。 */
    void InitializeNetwork(bool detect_hardware);

    /** @brief 板级供电就绪、其他 UART 使用者启动前确认并保存网络硬件类型。 */
    void DetectNetworkHardware();

public:
    /** @brief 保存蜂窝握手引脚；联网配置在板级存储就绪后加载。 */
    DualNetworkBoard(gpio_num_t cellular_tx_pin, gpio_num_t cellular_rx_pin, gpio_num_t cellular_dtr_pin,
                     gpio_num_t cellular_ri_pin);

    virtual ~DualNetworkBoard() = default;

    /** @brief 读取联网偏好，无记录时按默认值选择；全球产品固定使用 Wi-Fi */
    static NetworkType LoadNetworkTypeFromSettings(int32_t default_net_type);

    /** @brief 查询已确认的蜂窝硬件能力，未检测时不开放蜂窝入口。 */
    bool HasCellularHardware() const {
        #if CONFIG_PRODUCT_GLOBAL
        return false;
        #else
        return hardware_type_ == 1;
        #endif
    }

    /** @brief 切到目标网络并在后台连网，无需重启 */
    bool SwitchToNetworkType(NetworkType type);
    /** @brief Hold 4G for one phone call; restore the prior Wi-Fi connection on release. */
    enum class VoiceNetwork { Ready, Unavailable, Disabled, Busy };
    VoiceNetwork AcquireVoiceNetwork();
    void ReleaseVoiceNetwork();
    /** @brief 切换完成后调用（例如按新网络重新套用代理）。只设一次。 */
    using SwitchedHook = void (*)(NetworkType type);
    static void SetSwitchedHook(SwitchedHook hook);
    /** @brief 自动模式下用 4G 却还没连上（多半刚醒）时调用：可以先看看有没有存过的 Wi-Fi。不得阻塞。 */
    using WakeHook = void (*)();
    static void SetWakeHook(WakeHook hook);

    NetworkMode GetNetworkMode() const { return network_mode_.load(std::memory_order_acquire); }
    /** @brief 改「怎么上网」并保存。选 Wi-Fi / 4G 时马上切过去（不重启）；选自动时不动当前网络。
     *         会写 NVS、可能停 Wi-Fi 驱动：须在内部内存栈的任务里调用。 */
    bool SetNetworkMode(NetworkMode mode);

    // 获取当前网络类型
    NetworkType GetNetworkType() const { return network_type_.load(std::memory_order_acquire); }
    /** @brief 获取当前网络类型对应的不可用提示 */
    const char* GetNetworkErrorText(const char* fallback) override { return Active().GetNetworkErrorText(fallback); }

    // 获取当前活动的板卡引用
    Board& GetCurrentBoard() const { return Active(); }

    AudioCodec* GetAudioCodec() override { return nullptr; }
    void SetNetworkEventCallback(NetworkEventCallback callback) override;
    // 重写Board接口

    /** @brief 返回当前构建的产品身份，不随WiFi或蜂窝网络切换改变。 */
    virtual std::string GetBoardType() override;
    virtual void StartNetwork() override;
    virtual bool EnsureNetworkReady(int timeout_ms = 30000) override;
    virtual void RefreshNetworkWaitDeadline(int timeout_ms = 30000) override;
    virtual void PauseNetworkIfNotReady() override;
    virtual bool IsNetworkReady() override;
    virtual bool IsWifiConfigMode() override;
    virtual NetworkInterface* GetNetwork() override;

    /** @brief 返回当前联网状态与原始信号强度。 */
    NetworkStatus GetNetworkStatus() override;
    virtual std::string GetBoardJson() override;
    virtual std::string GetDeviceStatusJson() override;
};

#endif  // DUAL_NETWORK_BOARD_H
