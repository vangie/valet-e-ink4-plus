# Flash 分区布局

[English](README.md)

当前两块 16 MB 硬件共用 [16m.csv](16m.csv)。分区名称、类型、偏移和容量以该文件为唯一权威源，国内版与国际版使用相同布局。

公共 `sdkconfig.defaults` 统一选择该表，芯片和板级默认配置不再重复覆盖。已有配置的 `CONFIG_PARTITION_TABLE_CUSTOM_FILENAME` 应指向 `partitions/16m.csv`；`CONFIG_PARTITION_TABLE_FILENAME` 由 ESP-IDF 在配置时派生。

该表提供 NVS、OTA 元数据、PHY 初始化、预留模型区、双 OTA 应用槽、图片资源、字体数据和崩溃转储分区。字体包写入 `font_data`，图片资源使用 `resources`。

Valet 多一个分区 `valet`（NVS，32 KB，位于 `0x74000`），放在官方布局里 `model` 和 `ota_0` 之间没有用到的空隙；其余各项与官方 2.0.89 相同。Valet 自己的设置（助理、Muse 配对、代理、书库、微信读书、设备身份）存在这里，与官方固件共用的 16 KB `nvs` 才有空间存官方设置。换上新分区表后首次开机，Valet 会把这些数据从 `nvs` 搬过来；仍是官方分区表的设备，数据继续留在 `nvs`。网页「保留配置」刷写只在设备分区表与官方完全一致时写入 Valet 分区表；完整安装和整片擦除会连同 `nvs` 一起清掉 `valet`。

仅维护当前硬件支持的布局。新增布局时按 Flash 容量和用途命名，不使用板型名称或版本目录分类。

文件改名不会迁移设备数据。修改分区名称、偏移或容量时，需要单独评估已安装设备、存量数据及 OTA 兼容性。字体包和应用镜像不得超过 CSV 中定义的对应分区容量。
