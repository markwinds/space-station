# ESP32-C3 SuperMini 远程红外遥控固件

配合 Space Station 的「红外遥控」工具使用，通过 mTLS WSS 长连接（15 秒心跳 + 自动重连）接收网页/iPhone PWA 下发的格力空调与通用红外指令。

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
4. **配置 `secrets.h`**：
   - 在 `secrets.h` 中填入你家的 `WIFI_SSID` 和 `WIFI_PASSWORD`（mTLS 客户端证书已预填）。
5. 打开 `esp32-ir.ino`，点击上传，打开串口监视器（115200 波特率）看到 `[WS] Connected (mTLS WSS)!` 即表示上线成功。
