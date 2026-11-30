file(SIZE "${IMAGE}" image_size)
math(EXPR headroom_primary "${OTA_PRIMARY} - ${image_size}")
math(EXPR headroom_secondary "${OTA_SECONDARY} - ${image_size}")
message(STATUS "OTA headroom: ${headroom_primary} bytes (ota_0), ${headroom_secondary} bytes (ota_1)")
# 2.0.85 起上游开了 C++ 异常（内存不足时的恢复靠它），镜像大了约 300 KB；上游自己也只留约 29 KB。
# 门槛从 96 KiB 降到 24 KiB（2026-11-30）；下一轮同步前先看构建日志里的 OTA headroom。
if(headroom_primary LESS 24576 OR headroom_secondary LESS 24576)
    message(FATAL_ERROR "Each Valet OTA slot must retain at least 24 KiB of app headroom")
endif()
