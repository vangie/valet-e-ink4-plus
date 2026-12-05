#pragma once

#include <cstdint>

namespace valet::muse {

enum class PairState : uint8_t {
    kOff = 0,
    kWaiting = 1,
    kConfirm = 2,
    kSaving = 3,
    kDone = 4,
    kFailed = 5,
};

bool OpenPairing();
void ClosePairing();
PairState GetPairState();
/** @brief True while a phone is connected over BLE to the Muse pairing service (for the status bar icon). */
bool IsPairingConnected();
unsigned GetPairPromptId();
bool ConfirmPairing(unsigned prompt_id = 0);
const char* GetPairDeviceName();

} // namespace valet::muse
