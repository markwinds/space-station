# ESP32-C3 SuperMini 远程红外遥控固件

配合 Space Station 的「红外遥控」工具使用，通过 mTLS WSS 长连接（默认 10 秒心跳 / 25 秒超时自动重连）接收网页/iPhone PWA 下发的格力空调与通用红外指令，并支持 **NVS 持久化配置与串口交互命令**。

## 硬件连线（ESP32-C3 SuperMini）

| 模块 | 模块引脚 | ESP32-C3 SuperMini |
| :--- | :--- | :--- |
| 红外发射（必接） | `VCC` / `GND` / `DAT(S)` | `5V` / `GND` / **`4`** (GPIO 4) |
| 红外接收（可选） | `VCC` / `GND` / `OUT(S)` | `3V3` / `GND` / **`5`** (GPIO 5) |

> 接上红外接收头后，将 `esp32-ir.ino` 中的 `#define ENABLE_IR_RX 0` 改为 `1` 并重新上传，即可在网页里开启「红外学习/抓包」识别任意遥控器。

## Arduino IDE 配置

1. **安装 ESP32 开发板支持包**：`File -> Preferences -> Additional Boards Manager URLs` 添加：
   `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`
2. **安装 2 个库**（Library Manager 搜索安装）：
   - `IRremoteESP8266`（by David Conran / crankyoldgit）
   - `ArduinoJson`（by Benoit Blanchon，v7.x）
3. **工具菜单设置**：
   - 开发板：`ESP32C3 Dev Module`
   - **USB CDC On Boot**：**`Enabled`**（必开，否则串口无输出）
   - 端口：选择 `/dev/cu.usbmodem*`
4. 打开 `esp32-ir.ino` 上传即可（`secrets.h` 已预填 30 年 mTLS 证书；Wi-Fi 可以直接填在 `secrets.h`，也可以烧录后通过串口命令设置）。

## 串口交互命令（115200 波特率，掉电持久保存至 NVS）

打开 Arduino 串口监视器（换行符选 `Newline` 或 `Both NL & CR`）或 Space Station 的「串口终端」，即可随时修改配置，无需重新编译：

```text
help                                     查看命令列表
show                                     查看当前生效配置与连接状态
set wifi <ssid> <password>               设置 Wi-Fi（SSID 无空格时一步到位）
set ssid <ssid>                          单独设置 Wi-Fi 名（支持空格）
set pass <password>                      单独设置 Wi-Fi 密码（支持空格）
set server <host> [port] [path]          修改远程服务器地址
set device <id> [name]                   修改设备 ID 与显示名称
set heartbeat <interval_s> [timeout_s]   修改心跳间隔（3-300秒，默认 10s/25s；建议 <=20s）
set cert                                 多行粘贴新 mTLS 客户端证书 PEM（自动识别 END 保存）
set key                                  多行粘贴新 mTLS 客户端私钥 PEM（自动识别 END 保存）
reconnect                                立即应用配置并重连 Wi-Fi/WSS
reset                                    清空 NVS，恢复 secrets.h 编译默认值
reboot                                   重启 ESP32
```
