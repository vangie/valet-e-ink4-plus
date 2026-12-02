#pragma once

#include "infra/protocols/protocol.h"
#include "opus_decoder.h"
#include "infra/audio/voice_engine.h"

#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <web_socket.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class MuseProtocol : public Protocol {
public:
    MuseProtocol();
    ~MuseProtocol() override;

    bool Start() override { return true; }
    bool OpenAudioChannel() override;
    void CloseAudioChannel() override;
    bool IsAudioChannelOpened() const override;
    bool SendAudio(std::unique_ptr<AudioStreamPacket> packet) override;
    void SendStartListening(ListeningMode mode) override;
    void SendStopListening() override;
    void SendAbortSpeaking() override;
    void SendMcpMessage(const std::string&) override {}
    bool AskText(const std::string& question) override;
#if CONFIG_VALET_DEV_LINK
    static void SetTestQuestion(const std::string& text);
#endif

    struct Session;

private:
    bool SendText(const std::string&) override { return false; }
    void Event(const char* type, const char* state, const std::string& text = {});
    VoiceEngine* Engine();
    void StartWorker();
    void StopWorker();
    void RunWorker();
    bool SubmitRecording();
    bool SubmitText(const std::string& question);

    EventGroupHandle_t events_ = nullptr;
    std::unique_ptr<WebSocket> socket_;
    std::unique_ptr<OpusDecoderWrapper> input_decoder_;

    std::mutex rx_mutex_;
    std::deque<std::vector<uint8_t>> rx_queue_;
    std::vector<uint8_t> rx_partial_;

    std::mutex record_mutex_;
    std::vector<int16_t> recording_pcm_;
    std::string pending_text_;

    std::atomic<bool> opened_{false};
    std::atomic<bool> closing_{false};
    std::atomic<bool> recording_{false};
    std::atomic<bool> submit_pending_{false};
    std::atomic<bool> abort_reply_{false};
    std::atomic<bool> worker_stop_{false};
    int64_t submit_at_us_ = 0;

    TaskHandle_t worker_ = nullptr;
    SemaphoreHandle_t worker_done_ = nullptr;

    std::unique_ptr<Session> session_;
};
