#pragma once
#include <cJSON.h>
#include <cstdint>
#include <string>
#include <vector>
namespace valet::wire {
const char* String(const cJSON* object, const char* key);
std::string Base64(const uint8_t* data, size_t length, bool url = false);
std::vector<uint8_t> Unbase64(std::string encoded);
cJSON* Request(const char* id, const char* method);
// Signed protocol v3 identity: same scope order and fields as Passport.
cJSON* Connect(const uint8_t secret[64], const uint8_t public_key[32], const std::string& identity,
               const std::string& token, bool bootstrap, const std::string& nonce, int64_t timestamp);
std::string Endpoint(std::string url);
std::string PairToken(const std::string& code);
std::string MessageText(const cJSON* message);
// 一条 chat.history 消息是不是这一轮的结尾：1 = 最终回答，-1 = 失败/中止，0 = 还没完（过程说明、工具调用……）。
// 规则照 OpenClaw 自己的聊天界面：codex 转来的消息只认 __openclaw.runTerminal，别的消息 stop/end_turn 就算；
// commentary（「我查一下……」这种过程说明）一律不算（用户 2026-12-10：问明天天气，屏幕上只有「我查一下」）。
int ReplyEnd(const cJSON* message);
uint8_t MuLaw(int16_t sample);
std::vector<uint8_t> Wav(std::vector<uint8_t> mulaw);
}
