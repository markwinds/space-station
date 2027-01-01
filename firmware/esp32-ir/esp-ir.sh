#!/usr/bin/env bash
set -euo pipefail

CLI="/Volumes/samsung/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli"
SKETCH="/Volumes/samsung/code/space-station/firmware/esp32-ir"
LIBS_DIR="${HOME}/Library/Arduino15/libraries"
FQBN="esp32:esp32:esp32c3:CDCOnBoot=cdc,PartitionScheme=huge_app"

detect_port() {
  if [[ -n "${ESP_PORT:-}" && -e "${ESP_PORT}" ]]; then
    echo "${ESP_PORT}"
    return
  fi
  local port
  port="$(ls /dev/cu.usbmodem* 2>/dev/null | head -n 1 || true)"
  if [[ -z "${port}" ]]; then
    echo "未检测到 ESP32-C3 USB 串口 (/dev/cu.usbmodem*)，请确认已用数据线连接电脑。" >&2
    exit 1
  fi
  echo "${port}"
}

cmd="${1:-help}"
shift || true

case "${cmd}" in
  flash)
    PORT="$(detect_port)"
    echo "[esp-ir] Compiling & flashing to ${PORT} ..."
    "${CLI}" compile --fqbn "${FQBN}" --libraries "${LIBS_DIR}" --upload -p "${PORT}" "${SKETCH}"
    ;;
  build)
    echo "[esp-ir] Compiling only ..."
    "${CLI}" compile --fqbn "${FQBN}" --libraries "${LIBS_DIR}" "${SKETCH}"
    ;;
  monitor|mon)
    PORT="$(detect_port)"
    echo "[esp-ir] Opening serial monitor on ${PORT} (115200). Press Ctrl-C to exit."
    "${CLI}" monitor -p "${PORT}" -c baudrate=115200
    ;;
  cmd)
    if [[ $# -lt 1 ]]; then
      echo "用法: esp-cmd \"<串口命令>\"  例如: esp-cmd \"show\"" >&2
      exit 1
    fi
    PORT="$(detect_port)"
    CMD_STR="$*"
    python3 - "${PORT}" "${CMD_STR}" <<'PY_EOF'
import os, sys, termios, time, select
port, cmd_str = sys.argv[1], sys.argv[2]
fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
attrs = termios.tcgetattr(fd)
attrs[0] = 0; attrs[1] = 0
attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
attrs[3] = 0
attrs[4] = termios.B115200; attrs[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, attrs)
# Drain pending buffer
end = time.time() + 0.15
while time.time() < end:
    r, _, _ = select.select([fd], [], [], 0.05)
    if r:
        try: os.read(fd, 4096)
        except BlockingIOError: pass
os.write(fd, (cmd_str + "\n").encode("utf-8"))
out = bytearray()
end = time.time() + 1.5
while time.time() < end:
    r, _, _ = select.select([fd], [], [], 0.1)
    if r:
        try:
            chunk = os.read(fd, 4096)
            if chunk: out.extend(chunk)
        except BlockingIOError: pass
os.close(fd)
print(out.decode("utf-8", errors="replace").strip())
PY_EOF
    ;;
  *)
    cat <<'EOF'
ESP32-C3 红外固件快捷工具（v1.2.0，自动识别 /dev/cu.usbmodem*）：
  esp-help               显示本帮助信息
  esp-flash              编译并烧录固件到已连接的 ESP32-C3
  esp-mon                打开 115200 交互式串口终端（Ctrl-C 退出）
  esp-cmd "<命令>"       单次发送一条串口命令并打印回显

常用串口命令（配合 esp-cmd 或在 esp-mon 内输入）：
  help                                    查看 ESP32 内置串口帮助
  show                                    查看 Wi-Fi/服务器/在线状态/心跳/证书
  set wifi <ssid> <password>              设置 Wi-Fi 并重连
  set ssid <ssid> / set pass <password>   分别设置（支持含空格的名称/密码）
  set server <host> [port] [path]         修改远程服务器地址
  set device <id> [name]                  修改设备 ID 与网页显示名称
  set heartbeat <interval_s> [timeout_s]  修改心跳间隔与超时（建议 <=20s）
  set cert / set key                      在 esp-mon 中多行粘贴新 PEM 证书/私钥
  test gree [heat|cool|off] [temp] [yap0f|yaw1f|ybofb]  本地测试格力红外发射
  reconnect / reset / reboot              重连 / 恢复默认 / 重启
EOF
    ;;
esac
