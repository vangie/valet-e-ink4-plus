#pragma once

#include <cstdint>

namespace valet::muse {

struct Credentials {
    char access[1025] = {};
    char refresh[2049] = {};
    uint8_t proof[32] = {};
};

bool SaveSdkToken(const char* token);
bool LoadSdkToken(char token[49]);
bool ClearSdkToken();
bool HasSdkToken();

bool LoadCredentials(Credentials* credentials);
bool SaveCredentials(const Credentials* credentials);
bool ClearCredentials();
bool IsPaired();

void GetNodeId(char node[16]);
bool ActivateProfile();

} // namespace valet::muse
