#pragma once
#include <nvs.h>

// Valet keeps its own settings (assistants, Muse pairing, proxy, libraries, WeRead,
// device identity) in a separate "valet" NVS partition, so the 16 KB partition the
// official firmware uses has room for its own settings. Devices still on the old
// partition table have no such partition; everything then stays in the shared one.

inline constexpr const char* kValetNvsPartition = "valet";

/**
 * @brief Mount the Valet partition and move Valet data out of the shared partition.
 * Call once after nvs_flash_init(), before anything opens a Valet namespace.
 */
void ValetNvsInit();

/**
 * @brief Copy every key of namespace `from` into `to` in the shared partition; keys already in `to` win.
 * @return keys copied, or -1 when `from` has nothing stored or cannot be opened
 */
int ValetNvsCopySharedNamespace(const char* from, const char* to);

/** @brief True when the Valet partition is mounted. */
bool ValetNvsMounted();

/** @brief True when the assistant list lives in "valet_assist" (Valet partition), not "chat_cloud". */
bool ValetNvsAssistantsMoved();

/** @brief nvs_open on the partition that holds `ns`. */
esp_err_t ValetNvsOpen(const char* ns, nvs_open_mode_t mode, nvs_handle_t* handle);

/** @brief Erase every Valet setting (factory reset). ESP_OK when there is no Valet partition. */
esp_err_t ValetNvsErase();

/**
 * @brief Factory reset: on the next start, rewrite the shared NVS partition from its live entries.
 * NVS only marks erased entries; without this the old Wi-Fi passwords and tokens stay readable on the chip.
 */
esp_err_t ValetNvsRequestScrub();

/**
 * @brief Call right after nvs_flash_init(), before ValetNvsInit() and before anything else opens NVS.
 * When a scrub was requested (or one was cut short), copy the live entries aside, erase the whole
 * shared partition, write them back, and clear the core dump.
 */
void ValetNvsScrubIfRequested();
