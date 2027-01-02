#!/usr/bin/env bash
set -euo pipefail

CLI="/Volumes/samsung/Applications/Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli"
SKETCH="/Volumes/samsung/code/space-station/firmware/esp32-ir"
LIBS_DIR="${HOME}/Library/Arduino15/libraries"
# Dual 1.9MB OTA partitions (ota_0 + ota_1) with automatic rollback support
FQBN="esp32:esp32:esp32c3:CDCOnBoot=cdc,PartitionScheme=min_spiffs"
SIGN_KEY="${SKETCH}/certs/ota-sign-key.pem"
DIST_DIR="${SKETCH}/dist"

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
    echo "[esp-ir] Compiling & flashing (min_spiffs dual-OTA) to ${PORT} ..."
    "${CLI}" compile --fqbn "${FQBN}" --libraries "${LIBS_DIR}" --upload -p "${PORT}" "${SKETCH}"
    ;;
  build)
    echo "[esp-ir] Compiling only (min_spiffs dual-OTA) ..."
    "${CLI}" compile --fqbn "${FQBN}" --libraries "${LIBS_DIR}" "${SKETCH}"
    ;;
  pkg|package)
    if [[ ! -f "${SIGN_KEY}" ]]; then
      echo "找不到 OTA 签名私钥: ${SIGN_KEY}" >&2
      exit 1
    fi
    VER="$(grep -E 'kFirmwareVersion\s*=' "${SKETCH}/esp32-ir.ino" | head -n 1 | sed -E 's/.*"([^"]+)".*/\1/')"
    if [[ -z "${VER}" ]]; then
      echo "无法从 esp32-ir.ino 解析 kFirmwareVersion" >&2
      exit 1
    fi
    BUILD_OUT="${DIST_DIR}/build"
    mkdir -p "${BUILD_OUT}"
    echo "[esp-ir] Compiling v${VER} (min_spiffs dual-OTA) ..."
    "${CLI}" compile --fqbn "${FQBN}" --libraries "${LIBS_DIR}" --output-dir "${BUILD_OUT}" "${SKETCH}"
    BIN_FILE="${BUILD_OUT}/esp32-ir.ino.bin"
    if [[ ! -f "${BIN_FILE}" ]]; then
      echo "编译未产出 ${BIN_FILE}" >&2
      exit 1
    fi
    SIG_DER="${BUILD_OUT}/esp32-ir.sig.der"
    openssl dgst -sha256 -sign "${SIGN_KEY}" -out "${SIG_DER}" "${BIN_FILE}"
    OUT_PKG="${DIST_DIR}/esp32-ir-v${VER}.ssfw"
    python3 - "${BIN_FILE}" "${SIG_DER}" "${VER}" "${OUT_PKG}" <<'PY_EOF'
import base64, hashlib, json, struct, sys
bin_path, sig_path, version, out_path = sys.argv[1:5]
raw = open(bin_path, "rb").read()
sig_der = open(sig_path, "rb").read()
sha256_hex = hashlib.sha256(raw).hexdigest()
header = json.dumps({
    "version": version,
    "size": len(raw),
    "sha256": sha256_hex,
    "sig": base64.b64encode(sig_der).decode("ascii"),
}, separators=(",", ":")).encode("utf-8")
with open(out_path, "wb") as f:
    f.write(b"SSFW")
    f.write(struct.pack("<I", len(header)))
    f.write(header)
    f.write(raw)
print(f"[esp-ir] Signed OTA package ready: {out_path}")
print(f"         version={version} size={len(raw)} bytes sha256={sha256_hex}")
PY_EOF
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
ESP32-C3 红外固件快捷工具（v1.7.0，双 OTA 分区 + ECDSA 签名）：
  esp-help               显示本帮助信息
  esp-flash              USB 编译并烧录固件（首次切换双 OTA 分区需跑一次）
  esp-pkg                编译并生成 ECDSA 签名无线升级包 (.ssfw)
  esp-mon                打开 115200 交互式串口终端（Ctrl-C 退出）
  esp-cmd "<命令>"       单次发送一条串口命令并打印回显
EOF
    ;;
esac
