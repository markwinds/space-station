# ESP32-C3 SuperMini 远程红外遥控固件（v1.2.0）

配合 Space Station 的「红外遥控」工具使用，通过双向 mTLS WSS 长连接（默认 10 秒心跳 / 25 秒超时自动重连）接收网页/iPhone PWA 下发的格力（含 `YAP0F20` 128 位协议）与通用红外指令，内置按需红外接收学习与 NVS 掉电持久化配置。

## 硬件连线（ESP32-C3 SuperMini）

| 模块 | 模块引脚 | ESP32-C3 SuperMini |
| :--- | :--- | :--- |
| 红外发射（必接） | `VCC` / `GND` / `DAT(S)` | `5V` / `GND` / **`4`** (GPIO 4) |
| 红外接收（可选，即插即用） | `VCC` / `GND` / `OUT(S)` | `3V3` / `GND` / **`5`** (GPIO 5) |

> 接收功能已默认编译进固件（平时关闭并开内部上拉，不接接收头零干扰）；插上接收头后直接在网页点「红外学习/抓包」即可，无需重新烧录。

## Mac 快捷命令（已在 `~/.zshrc` 配置别名）

```zsh
esp-help                 # 查看所有快捷命令与常用串口指令说明
esp-flash                # 自动识别串口，增量编译并烧录固件
esp-mon                  # 打开 115200 交互式串口终端（Ctrl-C 退出）
esp-cmd "<串口命令>"      # 单次发送一条串口命令并打印回显
```

## 常用串口交互命令（115200 波特率，掉电保存至 NVS）

```text
help                                     查看 ESP32 内置帮助
show                                     查看当前配置与连接状态
set wifi <ssid> <password>               设置 Wi-Fi（SSID 无空格时一步到位）
set ssid <ssid>                          单独设置 Wi-Fi 名（支持空格）
set pass <password>                      单独设置 Wi-Fi 密码（支持空格）
set server <host> [port] [path]          修改远程服务器地址
set device <id> [name]                   修改设备 ID 与网页显示名称
set heartbeat <interval_s> [timeout_s]   修改心跳间隔（3-300秒，默认 10s/25s；建议 <=20s）
set cert                                 多行粘贴新 mTLS 客户端证书 PEM（自动识别 END 保存）
set key                                  多行粘贴新 mTLS 客户端私钥 PEM（自动识别 END 保存）
test gree [heat|cool|off] [temp] [model] 本地测试格力红外发射（model 默认 yap0f）
reconnect / reset / reboot               立即重连 / 恢复 secrets.h 默认值 / 重启
```
