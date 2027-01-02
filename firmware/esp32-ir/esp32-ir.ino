// Space Station Generic IR Remote Firmware for ESP32-C3 SuperMini
// Supports:
// - Wi-Fi + mTLS WebSocket Secure (WSS) persistent connection to Space Station
// - Configurable heartbeat & timeout (default 10s ping / 25s timeout) + auto reconnect
// - NVS (Preferences) persistent config + Serial CLI interactive commands (115200 baud)
//   for Wi-Fi, server, device ID/name, heartbeat, and mTLS client cert/key
// - Generic IR TX via IRremoteESP8266: Gree AC (IRGreeAC), multi-brand AC (IRac),
//   standard key protocols (NEC/Sony/Samsung/LG/RC5/RC6/Panasonic), and Raw timings
// - Optional IR RX learning/debug mode (set ENABLE_IR_RX to 1 when receiver is wired)

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiUdp.h>
#include <driver/rmt_tx.h>
#include <esp_ota_ops.h>
#include <mbedtls/base64.h>
#include <mbedtls/md.h>
#include <mbedtls/pk.h>
#include <stdarg.h>
#include <vector>

#include <IRremoteESP8266.h>
#include <IRsend.h>
#include <IRac.h>
#include <IRutils.h>
#include <ir_Gree.h>
#include <ir_Kelvinator.h>

#include "secrets.h"

// ================= Hardware Pins (ESP32-C3 SuperMini) =================
#define LED_PIN        8   // Onboard blue LED (active LOW)
#define BOOT_BTN_PIN   9   // Onboard BOOT button (active LOW, hold 5s to enter SoftAP config portal)
#define IR_TX_PIN      4   // IR transmitter module DAT/S pin
#define IR_RX_PIN      5   // IR receiver module OUT pin (enabled on demand in learn mode)
#define ENABLE_IR_RX   1   // Compiled in by default; only listens when learnMode is ON

#if ENABLE_IR_RX
#include <IRrecv.h>
static const uint16_t kCaptureBufferSize = 1024;
static const uint8_t kIrRxTimeoutMs = 65;
IRrecv irrecv(IR_RX_PIN, kCaptureBufferSize, kIrRxTimeoutMs, true);
decode_results rxResults;
#endif

// ================= Constants & Runtime Config =================
static const char* kFirmwareVersion = "1.8.2";
static const char* kNvsNamespace    = "ir_cfg";
static const uint32_t kWifiRetryMs  = 5000;

// ECDSA P-256 public key (ai.com CA) for verifying signed OTA firmware packages
static const char kOtaVerifyPubKeyPem[] =
"-----BEGIN PUBLIC KEY-----\n"
"MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEah5VHtkKDMLLRsbWhO4Zjn8JHM3l\n"
"uEbbCURu/Cn7Y3x3SfNSFMM0Qd71G5/lNRtZ6N2xNdQS3mhWC0JtQHuXZg==\n"
"-----END PUBLIC KEY-----\n";

static String* gCliCapture = nullptr;
static bool gPendingReboot = false;
static bool gPendingPortal = false;
static bool gPortalActive = false;
static uint32_t gBootHoldStartMs = 0;
static WiFiServer gPortalHttp(80);
static WiFiUDP gPortalDns;
static std::vector<String> gScannedSsids;
void startProvisioningPortal();

void cliPrintln(const String& line) {
  Serial.println(line);
  if (gCliCapture) {
    *gCliCapture += line;
    *gCliCapture += "\n";
  }
}

void cliPrintf(const char* fmt, ...) {
  char buf[384];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.print(buf);
  if (gCliCapture) {
    *gCliCapture += buf;
  }
}

// Let's Encrypt ISRG Root X1 (valid until 2035-06-04)
static const char kIsrgRootX1Pem[] =
"-----BEGIN CERTIFICATE-----\n"
"MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw\n"
"TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh\n"
"cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4\n"
"WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu\n"
"ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY\n"
"MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc\n"
"h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+\n"
"0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U\n"
"A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW\n"
"T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH\n"
"B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC\n"
"B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv\n"
"KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn\n"
"OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn\n"
"jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw\n"
"qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI\n"
"rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV\n"
"HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq\n"
"hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL\n"
"ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ\n"
"3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK\n"
"NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5\n"
"ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur\n"
"TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC\n"
"jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc\n"
"oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq\n"
"4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA\n"
"mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d\n"
"emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=\n"
"-----END CERTIFICATE-----\n";

bool ntpSynced = false;

struct RuntimeConfig {
  String wifiSsid;
  String wifiPassword;
  String serverHost;
  uint16_t serverPort;
  String serverPath;
  String deviceId;
  String deviceName;
  uint32_t heartbeatIntervalSec;
  uint32_t heartbeatTimeoutSec;
  String clientCertPem;
  String clientKeyPem;
};

Preferences prefs;
RuntimeConfig cfg;

IRsend irsend(IR_TX_PIN);
IRGreeAC greeAc(IR_TX_PIN);
IRKelvinatorAC kelvinatorAc(IR_TX_PIN);
IRac universalAc(IR_TX_PIN);

// ================= Hardware RMT 38kHz TX (Zero-Jitter) =================
rmt_channel_handle_t rmtTxChan = nullptr;
rmt_encoder_handle_t rmtCopyEncoder = nullptr;
uint32_t rmtCurrentCarrierHz = 0;

bool rmtEnsureCarrier(uint32_t freqHz) {
  if (!rmtTxChan) return false;
  if (freqHz < 20000 || freqHz > 60000) freqHz = 38000;
  if (rmtCurrentCarrierHz == freqHz) return true;

  rmt_carrier_config_t carrierCfg = {};
  carrierCfg.frequency_hz = freqHz;
  carrierCfg.duty_cycle = 0.50f;  // 50% duty cycle matching IRremoteESP8266 for max range
  carrierCfg.flags.polarity_active_low = false;
  if (rmt_apply_carrier(rmtTxChan, &carrierCfg) != ESP_OK) {
    return false;
  }
  rmtCurrentCarrierHz = freqHz;
  return true;
}

bool rmtInit() {
  rmt_tx_channel_config_t txCfg = {};
  txCfg.gpio_num = static_cast<gpio_num_t>(IR_TX_PIN);
  txCfg.clk_src = RMT_CLK_SRC_DEFAULT;
  txCfg.resolution_hz = 1000000;  // 1 tick = 1 microsecond
  txCfg.mem_block_symbols = 48;   // ESP32-C3 hardware block size
  txCfg.trans_queue_depth = 4;
  txCfg.flags.invert_out = false;
  txCfg.flags.with_dma = false;

  if (rmt_new_tx_channel(&txCfg, &rmtTxChan) != ESP_OK) {
    Serial.println("[RMT] Failed to create TX channel");
    return false;
  }
  rmt_copy_encoder_config_t encCfg = {};
  if (rmt_new_copy_encoder(&encCfg, &rmtCopyEncoder) != ESP_OK) {
    Serial.println("[RMT] Failed to create copy encoder");
    return false;
  }
  if (!rmtEnsureCarrier(38000)) {
    Serial.println("[RMT] Failed to apply 38kHz carrier");
    return false;
  }
  if (rmt_enable(rmtTxChan) != ESP_OK) {
    Serial.println("[RMT] Failed to enable TX channel");
    return false;
  }
  Serial.printf("[RMT] Hardware 38kHz TX ready on GPIO %d\n", IR_TX_PIN);
  return true;
}

void rmtAppendPair(std::vector<rmt_symbol_word_t>& syms, uint32_t markUs, uint32_t spaceUs) {
  const uint32_t kMaxDur = 32000;
  // Split long marks if needed
  while (markUs > kMaxDur) {
    rmt_symbol_word_t w = {};
    w.level0 = 1; w.duration0 = kMaxDur;
    w.level1 = 1; w.duration1 = 1;
    syms.push_back(w);
    markUs -= (kMaxDur + 1);
  }
  if (spaceUs <= kMaxDur) {
    rmt_symbol_word_t w = {};
    w.level0 = 1; w.duration0 = static_cast<uint16_t>(markUs > 0 ? markUs : 1);
    w.level1 = 0; w.duration1 = static_cast<uint16_t>(spaceUs);
    syms.push_back(w);
  } else {
    rmt_symbol_word_t w = {};
    w.level0 = 1; w.duration0 = static_cast<uint16_t>(markUs > 0 ? markUs : 1);
    w.level1 = 0; w.duration1 = kMaxDur;
    syms.push_back(w);
    spaceUs -= kMaxDur;
    while (spaceUs > 0) {
      uint32_t total = min(spaceUs, kMaxDur * 2);
      spaceUs -= total;
      uint32_t chunk0 = (total >= 2) ? (total / 2) : 1;
      uint32_t chunk1 = (total >= 2) ? (total - chunk0) : 1;
      rmt_symbol_word_t sp = {};
      sp.level0 = 0; sp.duration0 = static_cast<uint16_t>(chunk0);
      sp.level1 = 0; sp.duration1 = static_cast<uint16_t>(chunk1);
      syms.push_back(sp);
    }
  }
}

bool rmtSendSymbols(const std::vector<rmt_symbol_word_t>& syms, uint32_t freqHz = 38000) {
  if (!rmtTxChan || !rmtCopyEncoder || syms.empty()) return false;
  if (!rmtEnsureCarrier(freqHz)) return false;

  rmt_transmit_config_t txCfg = {};
  txCfg.loop_count = 0;
  txCfg.flags.eot_level = 0;  // Idle LOW when done

  esp_err_t err = rmt_transmit(rmtTxChan, rmtCopyEncoder, syms.data(),
                               syms.size() * sizeof(rmt_symbol_word_t), &txCfg);
  if (err != ESP_OK) {
    Serial.printf("[RMT] transmit failed: %d\n", static_cast<int>(err));
    return false;
  }
  err = rmt_tx_wait_all_done(rmtTxChan, 500);
  if (err != ESP_OK) {
    Serial.printf("[RMT] wait done failed: %d\n", static_cast<int>(err));
    return false;
  }
  return true;
}

bool rmtSendRawArray(const uint16_t* timings, size_t count, uint32_t freqHz = 38000) {
  std::vector<rmt_symbol_word_t> syms;
  syms.reserve((count + 1) / 2 + 4);
  for (size_t i = 0; i < count; i += 2) {
    uint32_t markUs = timings[i];
    uint32_t spaceUs = (i + 1 < count) ? timings[i + 1] : 1000;
    rmtAppendPair(syms, markUs, spaceUs);
  }
  return rmtSendSymbols(syms, freqHz);
}

void rmtAppendBytesLsb(std::vector<rmt_symbol_word_t>& syms, const uint8_t* data, size_t nbytes,
                       uint16_t bitMark, uint16_t oneSpace, uint16_t zeroSpace) {
  for (size_t i = 0; i < nbytes; ++i) {
    uint8_t b = data[i];
    for (int bit = 0; bit < 8; ++bit) {
      rmtAppendPair(syms, bitMark, (b & (1 << bit)) ? oneSpace : zeroSpace);
    }
  }
}

void rmtAppendBitsLsb(std::vector<rmt_symbol_word_t>& syms, uint64_t val, int nbits,
                      uint16_t bitMark, uint16_t oneSpace, uint16_t zeroSpace) {
  for (int bit = 0; bit < nbits; ++bit) {
    rmtAppendPair(syms, bitMark, ((val >> bit) & 1ULL) ? oneSpace : zeroSpace);
  }
}

bool rmtSendKelvinator(const uint8_t* raw16) {
  // Exact IRremoteESP8266 Kelvinator / Gree YAP0F timings (tick = 85us)
  constexpr uint16_t kHdrMark   = 9010;
  constexpr uint16_t kHdrSpace  = 4505;
  constexpr uint16_t kBitMark   = 680;
  constexpr uint16_t kOneSpace  = 1530;
  constexpr uint16_t kZeroSpace = 510;
  constexpr uint16_t kGapSpace  = 19975;

  std::vector<rmt_symbol_word_t> syms;
  syms.reserve(160);

  for (int blk = 0; blk < 2; ++blk) {
    const uint8_t* p = raw16 + blk * 8;
    rmtAppendPair(syms, kHdrMark, kHdrSpace);
    rmtAppendBytesLsb(syms, p, 4, kBitMark, kOneSpace, kZeroSpace);
    rmtAppendBitsLsb(syms, 0b010, 3, kBitMark, kOneSpace, kZeroSpace);
    rmtAppendPair(syms, kBitMark, kGapSpace);
    rmtAppendBytesLsb(syms, p + 4, 4, kBitMark, kOneSpace, kZeroSpace);
    rmtAppendPair(syms, kBitMark, static_cast<uint32_t>(kGapSpace) * 2);
  }
  return rmtSendSymbols(syms, 38000);
}

bool rmtSendGree(const uint8_t* raw8) {
  constexpr uint16_t kHdrMark   = 9000;
  constexpr uint16_t kHdrSpace  = 4500;
  constexpr uint16_t kBitMark   = 620;
  constexpr uint16_t kOneSpace  = 1600;
  constexpr uint16_t kZeroSpace = 540;
  constexpr uint16_t kMsgSpace  = 19980;

  std::vector<rmt_symbol_word_t> syms;
  syms.reserve(80);

  rmtAppendPair(syms, kHdrMark, kHdrSpace);
  rmtAppendBytesLsb(syms, raw8, 4, kBitMark, kOneSpace, kZeroSpace);
  rmtAppendBitsLsb(syms, 0b010, 3, kBitMark, kOneSpace, kZeroSpace);
  rmtAppendPair(syms, kBitMark, kMsgSpace);
  rmtAppendBytesLsb(syms, raw8 + 4, 4, kBitMark, kOneSpace, kZeroSpace);
  rmtAppendPair(syms, kBitMark, kMsgSpace);
  return rmtSendSymbols(syms, 38000);
}

bool rmtSendNec(uint64_t code, uint16_t bits) {
  std::vector<rmt_symbol_word_t> syms;
  syms.reserve(bits + 4);
  rmtAppendPair(syms, 9000, 4500);
  for (int i = bits - 1; i >= 0; --i) {
    rmtAppendPair(syms, 560, ((code >> i) & 1ULL) ? 1690 : 560);
  }
  rmtAppendPair(syms, 560, 40000);
  return rmtSendSymbols(syms, 38000);
}

WiFiClientSecure tlsClient;

bool wsConnected = false;
bool learnMode = false;
uint32_t lastPingSentMs = 0;
uint32_t lastPongRecvMs = 0;
uint32_t nextReconnectMs = 0;
uint32_t reconnectBackoffMs = 2000;
uint32_t lastWifiAttemptMs = 0;

// Serial CLI state
enum class SerialInputMode {
  Command,
  PasteCert,
  PasteKey,
};
SerialInputMode serialMode = SerialInputMode::Command;
String serialLineBuf;
String pemPasteBuf;

// ================= NVS Config Management =================

void loadConfig() {
  prefs.begin(kNvsNamespace, true);  // read-only
  cfg.wifiSsid             = prefs.getString("wifi_ssid", WIFI_SSID);
  cfg.wifiPassword         = prefs.getString("wifi_pass", WIFI_PASSWORD);
  cfg.serverHost           = prefs.getString("srv_host", SERVER_HOST);
  cfg.serverPort           = prefs.getUShort("srv_port", SERVER_PORT);
  cfg.serverPath           = prefs.getString("srv_path", SERVER_WS_PATH);
  cfg.deviceId             = prefs.getString("dev_id", DEVICE_ID);
  cfg.deviceName           = prefs.getString("dev_name", DEVICE_NAME);
  cfg.heartbeatIntervalSec = prefs.getUInt("hb_sec", 10);
  cfg.heartbeatTimeoutSec  = prefs.getUInt("hb_to_sec", 25);
  cfg.clientCertPem        = prefs.getString("cli_cert", CLIENT_CERT_PEM);
  cfg.clientKeyPem         = prefs.getString("cli_key", CLIENT_KEY_PEM);
  prefs.end();

  cfg.clientCertPem.trim();
  cfg.clientKeyPem.trim();

  if (cfg.heartbeatIntervalSec < 3) cfg.heartbeatIntervalSec = 3;
  if (cfg.heartbeatIntervalSec > 300) cfg.heartbeatIntervalSec = 300;
  if (cfg.heartbeatTimeoutSec < cfg.heartbeatIntervalSec * 2) {
    cfg.heartbeatTimeoutSec = cfg.heartbeatIntervalSec * 2 + 5;
  }
}

void saveStringPref(const char* key, const String& value) {
  prefs.begin(kNvsNamespace, false);
  prefs.putString(key, value);
  prefs.end();
}

void saveUShortPref(const char* key, uint16_t value) {
  prefs.begin(kNvsNamespace, false);
  prefs.putUShort(key, value);
  prefs.end();
}

void saveUIntPref(const char* key, uint32_t value) {
  prefs.begin(kNvsNamespace, false);
  prefs.putUInt(key, value);
  prefs.end();
}

void resetConfigToDefaults() {
  prefs.begin(kNvsNamespace, false);
  prefs.clear();
  prefs.end();
  loadConfig();
}

// ================= Helpers =================

void blinkLed(int count, int onMs = 80, int offMs = 80) {
  for (int i = 0; i < count; ++i) {
    digitalWrite(LED_PIN, LOW);   // Active LOW: ON
    delay(onMs);
    digitalWrite(LED_PIN, HIGH);  // OFF
    if (i + 1 < count) delay(offMs);
  }
}

bool readExact(uint8_t* buf, size_t len, uint32_t timeoutMs = 3000) {
  size_t got = 0;
  uint32_t start = millis();
  while (got < len) {
    if (!tlsClient.connected()) return false;
    int avail = tlsClient.available();
    if (avail > 0) {
      int n = tlsClient.read(buf + got, len - got);
      if (n > 0) got += static_cast<size_t>(n);
    } else {
      if (millis() - start > timeoutMs) return false;
      delay(2);
    }
  }
  return true;
}

bool wsSendFrame(uint8_t opcode, const uint8_t* data, size_t len) {
  if (!wsConnected || !tlsClient.connected()) return false;

  uint8_t header[14];
  size_t hlen = 0;
  header[hlen++] = 0x80 | (opcode & 0x0F);  // FIN=1

  if (len < 126) {
    header[hlen++] = 0x80 | static_cast<uint8_t>(len);  // MASK=1
  } else if (len <= 0xFFFF) {
    header[hlen++] = 0x80 | 126;
    header[hlen++] = (len >> 8) & 0xFF;
    header[hlen++] = len & 0xFF;
  } else {
    return false;
  }

  uint8_t mask[4];
  uint32_t r = esp_random();
  mask[0] = (r >> 24) & 0xFF;
  mask[1] = (r >> 16) & 0xFF;
  mask[2] = (r >> 8) & 0xFF;
  mask[3] = r & 0xFF;
  memcpy(header + hlen, mask, 4);
  hlen += 4;

  if (tlsClient.write(header, hlen) != hlen) return false;

  uint8_t chunk[256];
  size_t sent = 0;
  while (sent < len) {
    size_t n = min(sizeof(chunk), len - sent);
    for (size_t i = 0; i < n; ++i) {
      chunk[i] = data[sent + i] ^ mask[(sent + i) & 3];
    }
    if (tlsClient.write(chunk, n) != n) return false;
    sent += n;
  }
  return true;
}

bool wsSendText(const String& text) {
  return wsSendFrame(0x1, reinterpret_cast<const uint8_t*>(text.c_str()), text.length());
}

void wsDisconnect(const char* reason) {
  if (wsConnected) {
    Serial.printf("[WS] Disconnecting: %s\n", reason);
  }
  wsConnected = false;
  tlsClient.stop();
  nextReconnectMs = millis() + reconnectBackoffMs;
  reconnectBackoffMs = min<uint32_t>(reconnectBackoffMs * 2, 30000);
}

String getHardwareMac() {
  String mac = WiFi.macAddress();
  mac.toLowerCase();
  return mac;
}

void sendHello() {
  String mac = getHardwareMac();
  JsonDocument doc;
  doc["type"] = "hello";
  doc["mac"] = mac;
  doc["deviceId"] = mac;
  doc["name"] = cfg.deviceName;
  doc["firmware"] = kFirmwareVersion;
  doc["ip"] = WiFi.localIP().toString();
  doc["rssi"] = WiFi.RSSI();
  doc["irTxPin"] = IR_TX_PIN;
  doc["irRxPin"] = ENABLE_IR_RX ? IR_RX_PIN : -1;
  doc["hasRx"] = (ENABLE_IR_RX == 1);

  String out;
  serializeJson(doc, out);
  wsSendText(out);
}

void sendTxAck(const String& requestId, bool ok, const String& msg) {
  JsonDocument doc;
  doc["type"] = "tx_ack";
  doc["deviceId"] = getHardwareMac();
  doc["requestId"] = requestId;
  doc["ok"] = ok;
  doc["message"] = msg;
  String out;
  serializeJson(doc, out);
  wsSendText(out);
}

void ensureNtpTime() {
  if (ntpSynced) return;
  time_t now = time(nullptr);
  if (now > 1700000000) {
    ntpSynced = true;
    return;
  }
  Serial.println("[NTP] Syncing system time for TLS verification...");
  configTime(8 * 3600, 0, "ntp.aliyun.com", "ntp.tencent.com", "pool.ntp.org");
  uint32_t start = millis();
  while (millis() - start < 4000) {
    now = time(nullptr);
    if (now > 1700000000) {
      ntpSynced = true;
      Serial.printf("[NTP] Time synced: %ld\n", static_cast<long>(now));
      return;
    }
    delay(100);
  }
  Serial.println("[NTP] Sync timeout, continuing...");
}

bool wsConnect() {
  ensureNtpTime();
  Serial.printf("[WS] Connecting to wss://%s:%u%s ...\n",
                cfg.serverHost.c_str(), cfg.serverPort, cfg.serverPath.c_str());

  tlsClient.stop();
  tlsClient.setCACert(kIsrgRootX1Pem);
  tlsClient.setCertificate(cfg.clientCertPem.c_str());
  tlsClient.setPrivateKey(cfg.clientKeyPem.c_str());
  tlsClient.setTimeout(5000);

  if (!tlsClient.connect(cfg.serverHost.c_str(), cfg.serverPort)) {
    char errBuf[128] = {0};
    int errCode = tlsClient.lastError(errBuf, sizeof(errBuf));
    Serial.printf("[WS] TLS connect failed: code=%d (%s)\n", errCode, errBuf);
    return false;
  }

  String req = String("GET ") + cfg.serverPath + " HTTP/1.1\r\n" +
               "Host: " + cfg.serverHost + "\r\n" +
               "Upgrade: websocket\r\n" +
               "Connection: Upgrade\r\n" +
               "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n" +
               "Sec-WebSocket-Version: 13\r\n\r\n";
  tlsClient.print(req);

  String statusLine = tlsClient.readStringUntil('\n');
  statusLine.trim();
  if (!statusLine.startsWith("HTTP/1.1 101")) {
    Serial.printf("[WS] Handshake failed: %s\n", statusLine.c_str());
    tlsClient.stop();
    return false;
  }
  while (tlsClient.connected()) {
    String line = tlsClient.readStringUntil('\n');
    if (line == "\r" || line.length() == 0) break;
  }

  wsConnected = true;
  reconnectBackoffMs = 2000;
  lastPingSentMs = millis();
  lastPongRecvMs = millis();
  Serial.println("[WS] Connected (mTLS WSS)!");
  sendHello();
  blinkLed(2, 60, 60);
  return true;
}

// ================= IR Execution =================

gree_ac_remote_model_t parseGreeModel(const String& m) {
  if (m.equalsIgnoreCase("ybofb"))  return gree_ac_remote_model_t::YBOFB;
  if (m.equalsIgnoreCase("yx1fsf")) return gree_ac_remote_model_t::YX1FSF;
  return gree_ac_remote_model_t::YAW1F;
}

bool executeKelvinatorAc(JsonObject state, String& outMsg) {
  bool power  = state["power"]  | false;
  String mode = state["mode"]   | "cool";
  uint8_t temp = state["temp"]  | 26;
  String fan  = state["fan"]    | "auto";
  bool swingV = state["swingV"] | true;
  bool swingH = state["swingH"] | false;
  bool turbo  = state["turbo"]  | false;
  bool light  = state["light"]  | true;
  bool quiet  = state["quiet"]  | false;

  kelvinatorAc.setPower(power);
  if (mode == "auto")      kelvinatorAc.setMode(kKelvinatorAuto);
  else if (mode == "dry")  kelvinatorAc.setMode(kKelvinatorDry);
  else if (mode == "fan")  kelvinatorAc.setMode(kKelvinatorFan);
  else if (mode == "heat") kelvinatorAc.setMode(kKelvinatorHeat);
  else                     kelvinatorAc.setMode(kKelvinatorCool);

  kelvinatorAc.setTemp(constrain(temp, 16, 30));

  if (fan == "1" || fan == "low")       kelvinatorAc.setFan(1);
  else if (fan == "2")                  kelvinatorAc.setFan(2);
  else if (fan == "3" || fan == "mid")  kelvinatorAc.setFan(3);
  else if (fan == "4")                  kelvinatorAc.setFan(4);
  else if (fan == "5" || fan == "high") kelvinatorAc.setFan(5);
  else                                  kelvinatorAc.setFan(kKelvinatorFanAuto);

  kelvinatorAc.setSwingVertical(swingV, swingV ? kKelvinatorSwingVAuto : kKelvinatorSwingVOff);
  kelvinatorAc.setSwingHorizontal(swingH);
  kelvinatorAc.setTurbo(turbo);
  kelvinatorAc.setLight(light);
  kelvinatorAc.setQuiet(quiet);
  kelvinatorAc.setXFan(false);

  const uint8_t* raw = kelvinatorAc.getRaw();
  bool ok = rmtSendKelvinator(raw);
  outMsg = String("Gree-YAP0F(RMT) ") + (power ? "ON" : "OFF") + " " + mode + " " + String(temp) + "C";
  Serial.println("[IR TX] " + outMsg);
  return ok;
}

bool executeGreeAc(JsonObject state, String& outMsg) {
  String model = state["model"] | "yap0f";
  if (model.equalsIgnoreCase("yap0f") || model.equalsIgnoreCase("yap0f20") || model.equalsIgnoreCase("kelvinator")) {
    return executeKelvinatorAc(state, outMsg);
  }
  bool power  = state["power"]  | false;
  String mode = state["mode"]   | "cool";
  uint8_t temp = state["temp"]  | 26;
  String fan  = state["fan"]    | "auto";
  bool swingV = state["swingV"] | true;
  bool swingH = state["swingH"] | false;
  bool turbo  = state["turbo"]  | false;
  bool light  = state["light"]  | true;
  bool sleep  = state["sleep"]  | false;
  bool quiet  = state["quiet"]  | false;

  greeAc.setModel(parseGreeModel(model));
  greeAc.setPower(power);

  if (mode == "auto")      greeAc.setMode(kGreeAuto);
  else if (mode == "dry")  greeAc.setMode(kGreeDry);
  else if (mode == "fan")  greeAc.setMode(kGreeFan);
  else if (mode == "heat") greeAc.setMode(kGreeHeat);
  else                     greeAc.setMode(kGreeCool);

  greeAc.setTemp(constrain(temp, 16, 30));

  if (fan == "low" || fan == "1" || fan == "2")       greeAc.setFan(kGreeFanMin);
  else if (fan == "mid" || fan == "3")                greeAc.setFan(kGreeFanMed);
  else if (fan == "high" || fan == "4" || fan == "5") greeAc.setFan(kGreeFanMax);
  else                                                greeAc.setFan(kGreeFanAuto);

  greeAc.setSwingVertical(swingV, swingV ? kGreeSwingAuto : kGreeSwingMiddle);
  greeAc.setSwingHorizontal(swingH ? kGreeSwingHAuto : kGreeSwingHOff);
  greeAc.setTurbo(turbo);
  greeAc.setLight(light);
  greeAc.setSleep(sleep);
  greeAc.setXFan(false);
  (void)quiet;

  const uint8_t* raw = greeAc.getRaw();
  bool ok = rmtSendGree(raw);
  outMsg = String("Gree(RMT ") + model + ") " + (power ? "ON" : "OFF") + " " + mode + " " + String(temp) + "C";
  Serial.println("[IR TX] " + outMsg);
  return ok;
}

bool executeUniversalAc(const String& proto, JsonObject state, String& outMsg) {
  decode_type_t dt = decode_type_t::UNKNOWN;
  if (proto.equalsIgnoreCase("midea"))          dt = decode_type_t::MIDEA;
  else if (proto.equalsIgnoreCase("daikin"))    dt = decode_type_t::DAIKIN;
  else if (proto.equalsIgnoreCase("haier"))     dt = decode_type_t::HAIER_AC;
  else if (proto.equalsIgnoreCase("panasonic")) dt = decode_type_t::PANASONIC_AC;
  else if (proto.equalsIgnoreCase("tcl"))       dt = decode_type_t::TCL112AC;
  else                                          dt = strToDecodeType(proto.c_str());

  if (dt == decode_type_t::UNKNOWN || !IRac::isProtocolSupported(dt)) {
    outMsg = "Unsupported AC protocol: " + proto;
    return false;
  }

  bool power  = state["power"] | false;
  String mode = state["mode"]  | "cool";
  float temp  = state["temp"]  | 26;
  String fan  = state["fan"]   | "auto";

  universalAc.next.protocol = dt;
  universalAc.next.power = power;
  universalAc.next.degrees = temp;
  universalAc.next.celsius = true;

  if (mode == "auto")      universalAc.next.mode = stdAc::opmode_t::kAuto;
  else if (mode == "dry")  universalAc.next.mode = stdAc::opmode_t::kDry;
  else if (mode == "fan")  universalAc.next.mode = stdAc::opmode_t::kFan;
  else if (mode == "heat") universalAc.next.mode = stdAc::opmode_t::kHeat;
  else                     universalAc.next.mode = stdAc::opmode_t::kCool;

  if (fan == "low")       universalAc.next.fanspeed = stdAc::fanspeed_t::kLow;
  else if (fan == "mid")  universalAc.next.fanspeed = stdAc::fanspeed_t::kMedium;
  else if (fan == "high") universalAc.next.fanspeed = stdAc::fanspeed_t::kHigh;
  else                    universalAc.next.fanspeed = stdAc::fanspeed_t::kAuto;

  universalAc.next.swingv = (state["swingV"] | true) ? stdAc::swingv_t::kAuto : stdAc::swingv_t::kOff;
  universalAc.next.swingh = (state["swingH"] | false) ? stdAc::swingh_t::kAuto : stdAc::swingh_t::kOff;
  universalAc.next.turbo  = state["turbo"] | false;
  universalAc.next.light  = state["light"] | true;
  universalAc.next.quiet  = state["quiet"] | false;
  universalAc.next.sleep  = (state["sleep"] | false) ? 0 : -1;

  universalAc.sendAc();
  outMsg = proto + " AC " + (power ? "ON" : "OFF") + " " + mode + " " + String(static_cast<int>(temp)) + "C";
  Serial.println("[IR TX] " + outMsg);
  return true;
}

// Konka 16-bit TV protocol via hardware RMT (3000/3000 hdr, 500/1500=0, 500/2500=1, 500/4000+500 end, 2 frames)
bool rmtSendKonka(uint16_t code) {
  // Each frame: 2 (hdr) + 32 (16 bits) + 3 (500, 4000, 500) = 37 timings
  // 2 frames + 1 inter-frame gap (22750us) = 75 timings
  uint16_t timings[75];
  size_t idx = 0;
  for (int rep = 0; rep < 2; ++rep) {
    if (rep > 0) {
      timings[idx++] = 22750;
    }
    timings[idx++] = 3000;
    timings[idx++] = 3000;
    for (int bit = 15; bit >= 0; --bit) {
      timings[idx++] = 520;
      timings[idx++] = ((code >> bit) & 1U) ? 2480 : 1480;
    }
    timings[idx++] = 520;
    timings[idx++] = 3980;
    timings[idx++] = 520;
  }
  return rmtSendRawArray(timings, idx, 38000);
}

bool executeKey(const String& proto, const String& codeStr, uint16_t bits, String& outMsg) {
  uint64_t code = strtoull(codeStr.c_str(), nullptr, 0);
  if (proto.equalsIgnoreCase("nec")) {
    bool ok = rmtSendNec(code, bits);
    outMsg = "Key(RMT) nec " + codeStr + " (" + String(bits) + "b)";
    Serial.println("[IR TX] " + outMsg);
    return ok;
  }
  if (proto.equalsIgnoreCase("konka")) {
    bool ok = rmtSendKonka(static_cast<uint16_t>(code));
    outMsg = "Key(RMT) konka " + codeStr + " (16b)";
    Serial.println("[IR TX] " + outMsg);
    return ok;
  }
  if (proto.equalsIgnoreCase("sony"))           irsend.sendSony(code, bits, 2);
  else if (proto.equalsIgnoreCase("samsung"))   irsend.sendSAMSUNG(code, bits);
  else if (proto.equalsIgnoreCase("lg"))        irsend.sendLG(code, bits);
  else if (proto.equalsIgnoreCase("rc5"))       irsend.sendRC5(code, bits);
  else if (proto.equalsIgnoreCase("rc6"))       irsend.sendRC6(code, bits);
  else if (proto.equalsIgnoreCase("panasonic")) irsend.sendPanasonic64(code, bits);
  else {
    String upper = proto;
    upper.toUpperCase();
    decode_type_t dt = strToDecodeType(upper.c_str());
    if (dt != decode_type_t::UNKNOWN && irsend.send(dt, code, bits)) {
      outMsg = "Key(" + upper + ") " + codeStr + " (" + String(bits) + "b)";
      Serial.println("[IR TX] " + outMsg);
      return true;
    }
    outMsg = "Unsupported key protocol: " + proto;
    return false;
  }
  outMsg = "Key " + proto + " " + codeStr + " (" + String(bits) + "b)";
  Serial.println("[IR TX] " + outMsg);
  return true;
}

bool executeRaw(JsonArray timingsArr, uint16_t freqKhz, String& outMsg) {
  size_t count = timingsArr.size();
  if (count == 0 || count > 600) {
    outMsg = "Invalid raw timings length: " + String(count);
    return false;
  }
  uint16_t* buf = new uint16_t[count];
  for (size_t i = 0; i < count; ++i) {
    buf[i] = timingsArr[i].as<uint16_t>();
  }
  bool ok = rmtSendRawArray(buf, count, static_cast<uint32_t>(freqKhz) * 1000UL);
  delete[] buf;
  outMsg = "Raw(RMT) " + String(freqKhz) + "kHz (" + String(count) + " timings)";
  Serial.println("[IR TX] " + outMsg);
  return ok;
}

void applyLearnMode(bool enabled) {
  learnMode = enabled;
#if ENABLE_IR_RX
  if (learnMode) {
    irrecv.enableIRIn(true);  // Enable with internal pullup
    Serial.printf("[IR] Learn mode ON (listening on GPIO %d)\n", IR_RX_PIN);
  } else {
    irrecv.disableIRIn();
    pinMode(IR_RX_PIN, INPUT_PULLUP);
    Serial.println("[IR] Learn mode OFF");
  }
#endif
}

void sendOtaStatus(const String& state, int progress, const String& version, const String& msg) {
  if (!wsConnected) return;
  JsonDocument doc;
  doc["type"] = "ota_status";
  doc["deviceId"] = getHardwareMac();
  doc["state"] = state;
  doc["progress"] = progress;
  doc["version"] = version;
  doc["message"] = msg;
  String out;
  serializeJson(doc, out);
  wsSendText(out);
}

bool verifyOtaEcdsaSignature(const uint8_t hash[32], const String& sigBase64, String& errOut) {
  if (sigBase64.length() == 0) {
    errOut = "Missing ECDSA signature";
    return false;
  }
  uint8_t sigDer[128];
  size_t sigLen = 0;
  int rc = mbedtls_base64_decode(
      sigDer, sizeof(sigDer), &sigLen,
      reinterpret_cast<const unsigned char*>(sigBase64.c_str()), sigBase64.length());
  if (rc != 0 || sigLen < 8) {
    errOut = "Base64 decode signature failed (" + String(rc) + ")";
    return false;
  }

  mbedtls_pk_context pk;
  mbedtls_pk_init(&pk);
  rc = mbedtls_pk_parse_public_key(
      &pk,
      reinterpret_cast<const unsigned char*>(kOtaVerifyPubKeyPem),
      strlen(kOtaVerifyPubKeyPem) + 1);
  if (rc != 0) {
    mbedtls_pk_free(&pk);
    errOut = "Parse OTA public key failed (" + String(rc) + ")";
    return false;
  }

  rc = mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, 32, sigDer, sigLen);
  mbedtls_pk_free(&pk);
  if (rc != 0) {
    errOut = "ECDSA signature verification FAILED (" + String(rc) + ")";
    return false;
  }
  return true;
}

void performSignedOta(
    const String& urlPath,
    const String& targetVersion,
    size_t expectedSize,
    const String& expectedSha256,
    const String& sigBase64) {
  Serial.printf("[OTA] Starting signed OTA v%s (%u bytes) from %s\n",
                targetVersion.c_str(), static_cast<unsigned int>(expectedSize), urlPath.c_str());
  sendOtaStatus("downloading", 0, targetVersion, "正在连接固件下载服务...");

  if (expectedSize < 65536 || expectedSha256.length() != 64 || sigBase64.length() < 16) {
    sendOtaStatus("error", 0, targetVersion, "OTA 参数不完整（缺少大小/SHA256/签名）");
    return;
  }

  // Temporarily disable IR RX & Wi-Fi sleep during OTA for maximum download speed
  bool wasLearn = learnMode;
  if (wasLearn) applyLearnMode(false);
  WiFi.setSleep(WIFI_PS_NONE);

  auto restoreAfterOtaError = [&]() {
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    if (wasLearn) applyLearnMode(true);
  };

  WiFiClientSecure otaClient;
  otaClient.setCACert(kIsrgRootX1Pem);
  otaClient.setCertificate(cfg.clientCertPem.c_str());
  otaClient.setPrivateKey(cfg.clientKeyPem.c_str());
  otaClient.setTimeout(15000);

  if (!otaClient.connect(cfg.serverHost.c_str(), cfg.serverPort)) {
    sendOtaStatus("error", 0, targetVersion, "连接固件服务器失败");
    restoreAfterOtaError();
    return;
  }

  String req = "GET " + urlPath + " HTTP/1.1\r\n"
               "Host: " + cfg.serverHost + "\r\n"
               "Connection: close\r\n\r\n";
  otaClient.print(req);

  String statusLine = otaClient.readStringUntil('\n');
  statusLine.trim();
  if (statusLine.indexOf(" 200 ") < 0) {
    otaClient.stop();
    sendOtaStatus("error", 0, targetVersion, "下载失败: " + statusLine);
    if (wasLearn) applyLearnMode(true);
    return;
  }

  size_t contentLen = expectedSize;
  while (otaClient.connected()) {
    String h = otaClient.readStringUntil('\n');
    h.trim();
    if (h.length() == 0) break;
    if (h.startsWith("Content-Length:") || h.startsWith("content-length:")) {
      contentLen = static_cast<size_t>(h.substring(15).toInt());
    }
  }
  if (contentLen != expectedSize) {
    otaClient.stop();
    sendOtaStatus("error", 0, targetVersion, "固件大小不匹配");
    if (wasLearn) applyLearnMode(true);
    return;
  }

  if (!Update.begin(expectedSize, U_FLASH)) {
    String err = Update.errorString();
    otaClient.stop();
    sendOtaStatus("error", 0, targetVersion, "无法初始化 OTA 分区(请确认已刷入 min_spiffs 双分区): " + err);
    if (wasLearn) applyLearnMode(true);
    return;
  }

  mbedtls_md_context_t mdCtx;
  mbedtls_md_init(&mdCtx);
  const mbedtls_md_info_t* mdInfo = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (!mdInfo || mbedtls_md_setup(&mdCtx, mdInfo, 0) != 0 || mbedtls_md_starts(&mdCtx) != 0) {
    mbedtls_md_free(&mdCtx);
    Update.abort();
    otaClient.stop();
    sendOtaStatus("error", 0, targetVersion, "初始化 SHA-256 失败");
    if (wasLearn) applyLearnMode(true);
    return;
  }

  uint8_t buf[2048];
  size_t written = 0;
  int lastReportedPct = 0;
  uint32_t lastReadMs = millis();

  while (written < expectedSize) {
    int avail = otaClient.available();
    if (avail > 0) {
      size_t toRead = static_cast<size_t>(avail);
      if (toRead > sizeof(buf)) toRead = sizeof(buf);
      if (toRead > expectedSize - written) toRead = expectedSize - written;
      int n = otaClient.read(buf, toRead);
      if (n > 0) {
        lastReadMs = millis();
        mbedtls_md_update(&mdCtx, buf, static_cast<size_t>(n));
        if (Update.write(buf, static_cast<size_t>(n)) != static_cast<size_t>(n)) {
          mbedtls_md_free(&mdCtx);
          Update.abort();
          otaClient.stop();
          sendOtaStatus("error", lastReportedPct, targetVersion, String("写入 Flash 失败: ") + Update.errorString());
          if (wasLearn) applyLearnMode(true);
          return;
        }
        written += static_cast<size_t>(n);
        int pct = static_cast<int>((written * 90ULL) / expectedSize);
        if (pct - lastReportedPct >= 15 || written == expectedSize) {
          lastReportedPct = pct;
          sendOtaStatus("downloading", pct, targetVersion, "正在下载并写入固件...");
        }
      }
    } else {
      if (!otaClient.connected() || millis() - lastReadMs > 15000) break;
      delay(2);
    }
  }
  otaClient.stop();

  if (written != expectedSize) {
    mbedtls_md_free(&mdCtx);
    Update.abort();
    sendOtaStatus("error", lastReportedPct, targetVersion, "下载中断（已收 " + String(written) + "/" + String(expectedSize) + "）");
    if (wasLearn) applyLearnMode(true);
    return;
  }

  sendOtaStatus("verifying", 94, targetVersion, "正在校验 SHA-256 与 ECDSA 签名...");
  uint8_t hash[32];
  mbedtls_md_finish(&mdCtx, hash);
  mbedtls_md_free(&mdCtx);

  char hexHash[65];
  for (int i = 0; i < 32; ++i) {
    snprintf(hexHash + i * 2, 3, "%02x", hash[i]);
  }
  hexHash[64] = '\0';

  if (!expectedSha256.equalsIgnoreCase(String(hexHash))) {
    Update.abort();
    sendOtaStatus("error", 95, targetVersion, "SHA-256 校验失败，已拒绝刷入");
    if (wasLearn) applyLearnMode(true);
    return;
  }

  String sigErr;
  if (!verifyOtaEcdsaSignature(hash, sigBase64, sigErr)) {
    Update.abort();
    Serial.println("[OTA] " + sigErr);
    sendOtaStatus("error", 96, targetVersion, "签名验证失败，已拒绝刷入: " + sigErr);
    if (wasLearn) applyLearnMode(true);
    return;
  }

  if (!Update.end(true)) {
    String err = Update.errorString();
    sendOtaStatus("error", 98, targetVersion, "切换启动分区失败: " + err);
    if (wasLearn) applyLearnMode(true);
    return;
  }

  Serial.printf("[OTA] Verified & flashed v%s successfully! Rebooting...\n", targetVersion.c_str());
  sendOtaStatus("rebooting", 100, targetVersion, "验签通过，正在重启切换至 v" + targetVersion + "...");
  delay(450);
  ESP.restart();
}

void handleCliCommand(String line);

void handleServerMessage(const String& payload) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    Serial.printf("[WS] JSON parse error: %s\n", err.c_str());
    return;
  }

  String msgType = doc["type"] | "";
  if (msgType == "pong") {
    lastPongRecvMs = millis();
    return;
  }
  if (msgType == "welcome") {
    lastPongRecvMs = millis();
    // Confirm current OTA slot is healthy (cancels automatic rollback)
    esp_ota_mark_app_valid_cancel_rollback();
    applyLearnMode(doc["learnMode"] | false);
    Serial.printf("[WS] Welcome received, learnMode=%d\n", learnMode ? 1 : 0);
    return;
  }

  String cmd = doc["cmd"] | "";
  String reqId = doc["requestId"] | "";

  if (cmd == "set_learn_mode") {
    applyLearnMode(doc["enabled"] | false);
    blinkLed(1, 120, 0);
    return;
  }

  if (cmd == "cli_exec") {
    String cliLine = doc["command"] | "";
    String captured;
    gCliCapture = &captured;
    gPendingReboot = false;
    handleCliCommand(cliLine);
    gCliCapture = nullptr;

    JsonDocument ack;
    ack["type"] = "cli_result";
    ack["requestId"] = reqId;
    ack["deviceId"] = getHardwareMac();
    ack["command"] = cliLine;
    ack["output"] = captured;
    ack["ok"] = true;
    String out;
    serializeJson(ack, out);
    wsSendText(out);

    if (gPendingReboot) {
      delay(300);
      ESP.restart();
    }
    if (gPendingPortal) {
      gPendingPortal = false;
      delay(300);
      startProvisioningPortal();
    }
    return;
  }

  if (cmd == "ota_start") {
    String urlPath = doc["url"] | "/api/tools/ir/firmware/download";
    String targetVer = doc["version"] | "";
    size_t expectedSize = doc["size"] | 0;
    String expectedSha = doc["sha256"] | "";
    String sigB64 = doc["sig"] | "";
    performSignedOta(urlPath, targetVer, expectedSize, expectedSha, sigB64);
    return;
  }

  if (cmd == "send") {
    String irType = doc["type"] | "";
    String outMsg;
    bool ok = false;

    if (irType == "test_led") {
      blinkLed(3, 100, 100);
      ok = true;
      outMsg = "板载蓝灯已闪烁 3 次";
    } else if (irType == "ac") {
      String proto = doc["protocol"] | "gree";
      JsonObject state = doc["state"].as<JsonObject>();
      if (proto.equalsIgnoreCase("kelvinator")) {
        ok = executeKelvinatorAc(state, outMsg);
      } else if (proto.equalsIgnoreCase("gree")) {
        ok = executeGreeAc(state, outMsg);
      } else {
        ok = executeUniversalAc(proto, state, outMsg);
      }
      if (ok) blinkLed(1, 60, 0);
    } else if (irType == "key") {
      ok = executeKey(doc["protocol"] | "nec", doc["code"] | "0x0", doc["bits"] | 32, outMsg);
      if (ok) blinkLed(1, 60, 0);
    } else if (irType == "raw") {
      ok = executeRaw(doc["timings"].as<JsonArray>(), doc["freqKhz"] | 38, outMsg);
      if (ok) blinkLed(1, 60, 0);
    } else {
      outMsg = "Unknown IR command type: " + irType;
    }

    sendTxAck(reqId, ok, outMsg);
  }
}

void wsPollIncoming() {
  if (!wsConnected) return;
  if (!tlsClient.connected()) {
    wsDisconnect("TCP closed");
    return;
  }
  while (tlsClient.available() >= 2) {
    uint8_t hdr[2];
    if (!readExact(hdr, 2)) {
      wsDisconnect("Header read timeout");
      return;
    }
    uint8_t opcode = hdr[0] & 0x0F;
    bool masked = (hdr[1] & 0x80) != 0;
    uint64_t payloadLen = hdr[1] & 0x7F;

    if (payloadLen == 126) {
      uint8_t ext[2];
      if (!readExact(ext, 2)) {
        wsDisconnect("Len16 read timeout");
        return;
      }
      payloadLen = (static_cast<uint64_t>(ext[0]) << 8) | ext[1];
    } else if (payloadLen == 127) {
      uint8_t ext[8];
      if (!readExact(ext, 8)) {
        wsDisconnect("Len64 read timeout");
        return;
      }
      payloadLen = 0;
      for (int i = 0; i < 8; ++i) payloadLen = (payloadLen << 8) | ext[i];
    }

    uint8_t maskKey[4] = {0, 0, 0, 0};
    if (masked && !readExact(maskKey, 4)) {
      wsDisconnect("Mask read timeout");
      return;
    }

    if (payloadLen > 16384) {
      wsDisconnect("Frame too large");
      return;
    }

    String body;
    if (payloadLen > 0) {
      body.reserve(static_cast<unsigned int>(payloadLen));
      uint8_t* buf = new uint8_t[payloadLen];
      bool ok = readExact(buf, static_cast<size_t>(payloadLen));
      if (!ok) {
        delete[] buf;
        wsDisconnect("Payload read timeout");
        return;
      }
      if (masked) {
        for (size_t i = 0; i < payloadLen; ++i) buf[i] ^= maskKey[i & 3];
      }
      body.concat(reinterpret_cast<const char*>(buf), static_cast<unsigned int>(payloadLen));
      delete[] buf;
    }

    if (opcode == 0x1) {  // Text
      handleServerMessage(body);
    } else if (opcode == 0x8) {  // Close
      wsDisconnect("Server sent Close");
      return;
    } else if (opcode == 0x9) {  // Ping
      wsSendFrame(0xA, reinterpret_cast<const uint8_t*>(body.c_str()), body.length());
      lastPongRecvMs = millis();
    } else if (opcode == 0xA) {  // Pong
      lastPongRecvMs = millis();
    }
  }
}

void ensureWifi(bool force = false) {
  if (!force && WiFi.status() == WL_CONNECTED) return;
  if (!force && lastWifiAttemptMs != 0 && millis() - lastWifiAttemptMs < kWifiRetryMs) return;
  lastWifiAttemptMs = millis();

  if (cfg.wifiSsid.length() == 0 || cfg.wifiSsid == "YOUR_WIFI_SSID") {
    Serial.println("[WiFi] SSID not configured. Run: set wifi <ssid> <password>");
    return;
  }

  Serial.printf("[WiFi] Connecting to %s ...\n", cfg.wifiSsid.c_str());
  WiFi.disconnect(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(WIFI_PS_MIN_MODEM);     // Modem-sleep between DTIM beacons to cut idle power & heat
  WiFi.setTxPower(WIFI_POWER_8_5dBm);  // Improves stability on ESP32-C3 SuperMini ceramic antenna
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
}

// ================= Serial CLI =================

void printHelp() {
  Serial.println("\n--- ESP32-C3 IR Remote Serial CLI ---");
  Serial.println("  help                                  Show this help");
  Serial.println("  show                                  Show active config & connection status");
  Serial.println("  set wifi <ssid> <password>            Set Wi-Fi SSID & password (no space in SSID)");
  Serial.println("  set ssid <ssid>                       Set Wi-Fi SSID (supports spaces)");
  Serial.println("  set pass <password>                   Set Wi-Fi password (supports spaces)");
  Serial.println("  set server <host> [port] [path]       Set remote server (e.g. set server ss.aifree.fyi 443 /api/tools/ir/device/ws)");
  Serial.println("  set device <id> [name]                Set device ID and display name");
  Serial.println("  set heartbeat <interval_s> [timeout_s] Set heartbeat interval (3-300s) & timeout (server timeout is 45s)");
  Serial.println("  set cert                              Paste multi-line mTLS client certificate PEM");
  Serial.println("  set key                               Paste multi-line mTLS client private key PEM");
  Serial.println("  learn <on|off>                        Toggle local IR capture (offline prints decoded info to Serial)");
  Serial.println("  test gree [heat|cool|off] [temp] [model] Send Gree AC test frame locally (no Wi-Fi needed)");
  Serial.println("  reconnect                             Reconnect Wi-Fi & WSS with current config");
  Serial.println("  reset                                 Clear NVS and revert to compiled secrets.h defaults");
  Serial.println("  reboot                                Reboot ESP32");
  Serial.println("-------------------------------------\n");
}

void printConfig() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  cliPrintln("--- Active Configuration ---");
  cliPrintf("  Firmware:   v%s (slot: %s)\n", kFirmwareVersion, running ? running->label : "?");
  cliPrintf("  Uptime:     %lus | CPU: %luMHz | Free Heap: %u bytes\n",
            static_cast<unsigned long>(millis() / 1000UL),
            static_cast<unsigned long>(getCpuFrequencyMhz()),
            static_cast<unsigned int>(ESP.getFreeHeap()));
  cliPrintf("  Wi-Fi SSID: %s (%s, RSSI=%d dBm, IP=%s)\n",
            cfg.wifiSsid.c_str(),
            WiFi.status() == WL_CONNECTED ? "CONNECTED" : "DISCONNECTED",
            WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0,
            WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "-");
  cliPrintf("  Wi-Fi Pass: %s (len=%u)\n", cfg.wifiPassword.length() > 0 ? "******" : "(empty)",
            static_cast<unsigned int>(cfg.wifiPassword.length()));
  cliPrintf("  Server:     wss://%s:%u%s (%s)\n",
            cfg.serverHost.c_str(), cfg.serverPort, cfg.serverPath.c_str(),
            wsConnected ? "ONLINE" : "OFFLINE");
  cliPrintf("  Device:     mac=%s, name=%s\n", getHardwareMac().c_str(), cfg.deviceName.c_str());
  cliPrintf("  Heartbeat:  interval=%lus, timeout=%lus\n",
            static_cast<unsigned long>(cfg.heartbeatIntervalSec),
            static_cast<unsigned long>(cfg.heartbeatTimeoutSec));
  cliPrintf("  ClientCert: %s (len=%u)\n",
            cfg.clientCertPem.indexOf("BEGIN CERTIFICATE") >= 0 ? "LOADED" : "MISSING",
            static_cast<unsigned int>(cfg.clientCertPem.length()));
  cliPrintf("  ClientKey:  %s (len=%u)\n",
            cfg.clientKeyPem.indexOf("PRIVATE KEY") >= 0 ? "LOADED" : "MISSING",
            static_cast<unsigned int>(cfg.clientKeyPem.length()));
  cliPrintln("----------------------------");
}

void handleCliCommand(String line) {
  line.trim();
  if (line.length() == 0) return;

  if (line.equalsIgnoreCase("help") || line == "?") {
    cliPrintln("Commands: show | portal | test gree [heat|cool|off] [temp] | learn on|off | set wifi <ssid> <pass> | set heartbeat <sec> | reconnect | reboot");
    if (!gCliCapture) printHelp();
    return;
  }
  if (line.equalsIgnoreCase("portal") || line.equalsIgnoreCase("ap")) {
    cliPrintln("[CLI] Starting SoftAP Wi-Fi provisioning portal (SpaceIR-XXXX)...");
    if (gCliCapture) {
      gPendingPortal = true;
      return;
    }
    startProvisioningPortal();
    return;
  }
  if (line.equalsIgnoreCase("show") || line.equalsIgnoreCase("status")) {
    printConfig();
    return;
  }
  if (line.equalsIgnoreCase("reboot") || line.equalsIgnoreCase("restart")) {
    cliPrintln("[CLI] Rebooting...");
    if (gCliCapture) {
      gPendingReboot = true;
      return;
    }
    delay(150);
    ESP.restart();
    return;
  }
  if (line.equalsIgnoreCase("reset")) {
    resetConfigToDefaults();
    cliPrintln("[CLI] NVS cleared; reverted to secrets.h defaults. Run 'reconnect' or 'reboot'.");
    printConfig();
    return;
  }
  if (line.startsWith("learn ")) {
    String arg = line.substring(6);
    arg.trim();
    bool on = (arg.equalsIgnoreCase("on") || arg == "1");
    applyLearnMode(on);
    cliPrintf("[CLI] Learn mode %s\n", on ? "ON" : "OFF");
    return;
  }

  if (line.startsWith("test gree")) {
    String args = line.substring(9);
    args.trim();
    String mode = "heat";
    uint8_t temp = 23;
    String model = "yap0f";
    bool power = true;

    if (args.length() > 0) {
      int sp1 = args.indexOf(' ');
      String tok1 = (sp1 < 0) ? args : args.substring(0, sp1);
      tok1.toLowerCase();
      if (tok1 == "off") {
        power = false;
      } else if (tok1 == "heat" || tok1 == "cool" || tok1 == "auto" || tok1 == "dry" || tok1 == "fan") {
        mode = tok1;
      }
      if (sp1 >= 0) {
        String tail = args.substring(sp1 + 1);
        tail.trim();
        int sp2 = tail.indexOf(' ');
        String tok2 = (sp2 < 0) ? tail : tail.substring(0, sp2);
        long t = tok2.toInt();
        if (t >= 16 && t <= 30) temp = static_cast<uint8_t>(t);
        if (sp2 >= 0) {
          model = tail.substring(sp2 + 1);
          model.trim();
        }
      }
    }

    JsonDocument doc;
    JsonObject st = doc.to<JsonObject>();
    st["power"] = power;
    st["mode"] = mode;
    st["temp"] = temp;
    st["fan"] = "auto";
    st["swingV"] = true;
    st["swingH"] = false;
    st["turbo"] = false;
    st["light"] = true;
    st["sleep"] = false;
    st["quiet"] = false;
    st["model"] = model;

    String outMsg;
    executeGreeAc(st, outMsg);
    blinkLed(2, 80, 60);
    cliPrintln("[CLI] Local IR sent: " + outMsg);
    return;
  }

  if (line.equalsIgnoreCase("reconnect")) {
    wsDisconnect("CLI reconnect");
    reconnectBackoffMs = 1000;
    nextReconnectMs = millis() + 500;
    ensureWifi(true);
    cliPrintln("[CLI] Reconnecting Wi-Fi & WSS...");
    return;
  }

  if (line.startsWith("set ")) {
    String rest = line.substring(4);
    rest.trim();

    if (rest.startsWith("wifi ")) {
      String args = rest.substring(5);
      args.trim();
      int sp = args.indexOf(' ');
      if (sp <= 0) {
        Serial.println("[CLI] Usage: set wifi <ssid> <password> (or use 'set ssid' & 'set pass')");
        return;
      }
      cfg.wifiSsid = args.substring(0, sp);
      cfg.wifiPassword = args.substring(sp + 1);
      saveStringPref("wifi_ssid", cfg.wifiSsid);
      saveStringPref("wifi_pass", cfg.wifiPassword);
      Serial.printf("[CLI] Saved Wi-Fi SSID='%s'. Reconnecting...\n", cfg.wifiSsid.c_str());
      wsDisconnect("Wi-Fi updated");
      ensureWifi(true);
      return;
    }

    if (rest.startsWith("ssid ")) {
      cfg.wifiSsid = rest.substring(5);
      cfg.wifiSsid.trim();
      saveStringPref("wifi_ssid", cfg.wifiSsid);
      Serial.printf("[CLI] Saved Wi-Fi SSID='%s'. Run 'reconnect' after setting pass.\n", cfg.wifiSsid.c_str());
      return;
    }

    if (rest.startsWith("pass ")) {
      cfg.wifiPassword = rest.substring(5);
      saveStringPref("wifi_pass", cfg.wifiPassword);
      Serial.println("[CLI] Saved Wi-Fi password. Run 'reconnect' to apply.");
      return;
    }

    if (rest.startsWith("server ")) {
      String args = rest.substring(7);
      args.trim();
      int sp1 = args.indexOf(' ');
      if (sp1 < 0) {
        cfg.serverHost = args;
      } else {
        cfg.serverHost = args.substring(0, sp1);
        String tail = args.substring(sp1 + 1);
        tail.trim();
        int sp2 = tail.indexOf(' ');
        if (sp2 < 0) {
          long p = tail.toInt();
          if (p >= 1 && p <= 65535) cfg.serverPort = static_cast<uint16_t>(p);
        } else {
          long p = tail.substring(0, sp2).toInt();
          if (p >= 1 && p <= 65535) cfg.serverPort = static_cast<uint16_t>(p);
          cfg.serverPath = tail.substring(sp2 + 1);
          cfg.serverPath.trim();
        }
      }
      saveStringPref("srv_host", cfg.serverHost);
      saveUShortPref("srv_port", cfg.serverPort);
      saveStringPref("srv_path", cfg.serverPath);
      Serial.printf("[CLI] Saved server: wss://%s:%u%s. Reconnecting...\n",
                    cfg.serverHost.c_str(), cfg.serverPort, cfg.serverPath.c_str());
      wsDisconnect("Server updated");
      nextReconnectMs = millis() + 500;
      return;
    }

    if (rest.startsWith("device ")) {
      String args = rest.substring(7);
      args.trim();
      int sp = args.indexOf(' ');
      if (sp < 0) {
        cfg.deviceId = args;
      } else {
        cfg.deviceId = args.substring(0, sp);
        cfg.deviceName = args.substring(sp + 1);
        cfg.deviceName.trim();
      }
      saveStringPref("dev_id", cfg.deviceId);
      saveStringPref("dev_name", cfg.deviceName);
      Serial.printf("[CLI] Saved device: id='%s', name='%s'.\n", cfg.deviceId.c_str(), cfg.deviceName.c_str());
      if (wsConnected) sendHello();
      return;
    }

    if (rest.startsWith("heartbeat ")) {
      String args = rest.substring(10);
      args.trim();
      int sp = args.indexOf(' ');
      uint32_t intervalSec = static_cast<uint32_t>(sp < 0 ? args.toInt() : args.substring(0, sp).toInt());
      uint32_t timeoutSec = (sp < 0) ? (intervalSec * 2 + 5)
                                     : static_cast<uint32_t>(args.substring(sp + 1).toInt());
      if (intervalSec < 3 || intervalSec > 300) {
        Serial.println("[CLI] Heartbeat interval must be between 3 and 300 seconds.");
        return;
      }
      if (timeoutSec < intervalSec * 2) {
        timeoutSec = intervalSec * 2 + 5;
      }
      cfg.heartbeatIntervalSec = intervalSec;
      cfg.heartbeatTimeoutSec = timeoutSec;
      saveUIntPref("hb_sec", cfg.heartbeatIntervalSec);
      saveUIntPref("hb_to_sec", cfg.heartbeatTimeoutSec);
      lastPongRecvMs = millis();
      cliPrintf("[CLI] Saved heartbeat: interval=%lus, timeout=%lus (applied immediately).\n",
                static_cast<unsigned long>(cfg.heartbeatIntervalSec),
                static_cast<unsigned long>(cfg.heartbeatTimeoutSec));
      if (cfg.heartbeatIntervalSec > 20) {
        cliPrintln("[CLI] Note: server evicts idle devices after 45s; <=20s is recommended.");
      }
      return;
    }

    if (rest.equalsIgnoreCase("cert")) {
      pemPasteBuf = "";
      serialMode = SerialInputMode::PasteCert;
      cliPrintln("[CLI] Paste PEM certificate now (ends automatically at -----END CERTIFICATE-----). Type 'cancel' to abort:");
      return;
    }

    if (rest.equalsIgnoreCase("key")) {
      pemPasteBuf = "";
      serialMode = SerialInputMode::PasteKey;
      cliPrintln("[CLI] Paste PEM private key now (ends automatically at -----END ... PRIVATE KEY-----). Type 'cancel' to abort:");
      return;
    }
  }

  cliPrintf("[CLI] Unknown command: '%s'. Type 'help' for usage.\n", line.c_str());
}

void pollSerialCli() {
  while (Serial.available() > 0) {
    char ch = static_cast<char>(Serial.read());
    if (ch == '\r') continue;
    if (ch == '\n') {
      String line = serialLineBuf;
      serialLineBuf = "";

      if (serialMode == SerialInputMode::Command) {
        handleCliCommand(line);
      } else {
        String trimmed = line;
        trimmed.trim();
        if (trimmed.equalsIgnoreCase("cancel")) {
          serialMode = SerialInputMode::Command;
          pemPasteBuf = "";
          Serial.println("[CLI] PEM input cancelled.");
          continue;
        }
        if (pemPasteBuf.length() + line.length() > 4000) {
          serialMode = SerialInputMode::Command;
          pemPasteBuf = "";
          Serial.println("[CLI] PEM too large (>4000 bytes), aborted.");
          continue;
        }
        pemPasteBuf += line;
        pemPasteBuf += "\n";

        if (serialMode == SerialInputMode::PasteCert && trimmed == "-----END CERTIFICATE-----") {
          cfg.clientCertPem = pemPasteBuf;
          saveStringPref("cli_cert", cfg.clientCertPem);
          serialMode = SerialInputMode::Command;
          pemPasteBuf = "";
          Serial.printf("[CLI] Saved client certificate (%u bytes). Run 'reconnect' or 'reboot'.\n",
                        static_cast<unsigned int>(cfg.clientCertPem.length()));
        } else if (serialMode == SerialInputMode::PasteKey &&
                   trimmed.startsWith("-----END ") && trimmed.endsWith("PRIVATE KEY-----")) {
          cfg.clientKeyPem = pemPasteBuf;
          saveStringPref("cli_key", cfg.clientKeyPem);
          serialMode = SerialInputMode::Command;
          pemPasteBuf = "";
          Serial.printf("[CLI] Saved client private key (%u bytes). Run 'reconnect' or 'reboot'.\n",
                        static_cast<unsigned int>(cfg.clientKeyPem.length()));
        }
      }
    } else if (ch == '\b' || ch == 127) {
      if (serialLineBuf.length() > 0) serialLineBuf.remove(serialLineBuf.length() - 1);
    } else if (serialLineBuf.length() < 256) {
      serialLineBuf += ch;
    }
  }
}

#if ENABLE_IR_RX
void pollIrReceiver() {
  if (!irrecv.decode(&rxResults)) return;
  if (learnMode && !rxResults.overflow) {
    uint16_t* raw = resultToRawArray(&rxResults);
    uint16_t rawLen = getCorrectedRawLength(&rxResults);

    if (wsConnected) {
      // Online: send raw microsecond timings straight to dd for unified cloud decoding
      JsonDocument doc;
      doc["type"] = "rx_raw";
      doc["deviceId"] = getHardwareMac();
      doc["freqKhz"] = 38;
      JsonArray timings = doc["timings"].to<JsonArray>();
      for (uint16_t i = 0; i < rawLen && i < 450; ++i) {
        timings.add(raw[i]);
      }
      String out;
      serializeJson(doc, out);
      wsSendText(out);
      Serial.printf("[IR RX] Uploaded %u raw timings to dd cloud decoder\n", rawLen);
    } else {
      // Offline fallback: decode locally and print to Serial
      Serial.printf("[IR RX Offline] Protocol=%s Bits=%u RawLen=%u\n",
                    typeToString(rxResults.decode_type).c_str(),
                    rxResults.bits,
                    rawLen);
      if (rxResults.bits > 0 && rxResults.bits <= 64) {
        Serial.printf("  Code: 0x%llX\n", static_cast<unsigned long long>(rxResults.value));
      }
      String acDesc = IRAcUtils::resultAcToString(&rxResults);
      if (acDesc.length() > 0) {
        Serial.println("  AC: " + acDesc);
      }
    }

    delete[] raw;
    blinkLed(1, 40, 0);
  }
  irrecv.resume();
}
#endif

// ================= Minimal Hand-Rolled SoftAP Captive Portal =================

String urlDecode(const String& in) {
  String out;
  out.reserve(in.length());
  for (size_t i = 0; i < in.length(); ++i) {
    char c = in[i];
    if (c == '+') {
      out += ' ';
    } else if (c == '%' && i + 2 < in.length()) {
      char hex[3] = {in[i + 1], in[i + 2], '\0'};
      out += static_cast<char>(strtol(hex, nullptr, 16));
      i += 2;
    } else {
      out += c;
    }
  }
  return out;
}

String htmlEscape(const String& in) {
  String out;
  out.reserve(in.length() + 16);
  for (size_t i = 0; i < in.length(); ++i) {
    char c = in[i];
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else out += c;
  }
  return out;
}

String getFormField(const String& body, const String& key) {
  String pat = key + "=";
  int pos = 0;
  while (pos < static_cast<int>(body.length())) {
    int amp = body.indexOf('&', pos);
    String pair = (amp < 0) ? body.substring(pos) : body.substring(pos, amp);
    if (pair.startsWith(pat)) {
      return urlDecode(pair.substring(pat.length()));
    }
    if (amp < 0) break;
    pos = amp + 1;
  }
  return "";
}

void startProvisioningPortal() {
  if (wsConnected) wsDisconnect("Entering SoftAP portal");
  WiFi.disconnect(true);
  delay(100);
  WiFi.mode(WIFI_AP_STA);

  // Scan nearby 2.4GHz networks once before starting AP
  gScannedSsids.clear();
  int n = WiFi.scanNetworks(false, false);
  for (int i = 0; i < n && gScannedSsids.size() < 12; ++i) {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    bool dup = false;
    for (const auto& ex : gScannedSsids) {
      if (ex == s) { dup = true; break; }
    }
    if (!dup) gScannedSsids.push_back(s);
  }
  WiFi.scanDelete();

  String mac = getHardwareMac();
  String suffix = mac.length() >= 5 ? mac.substring(mac.length() - 5) : "IR";
  suffix.replace(":", "");
  suffix.toUpperCase();
  String apName = "SpaceIR-" + suffix;

  IPAddress apIp(192, 168, 4, 1);
  WiFi.softAPConfig(apIp, apIp, IPAddress(255, 255, 255, 0));
  WiFi.softAP(apName.c_str());
  delay(100);

  gPortalDns.begin(53);
  gPortalHttp.begin();
  gPortalActive = true;
  blinkLed(5, 70, 70);
  Serial.printf("[Portal] SoftAP '%s' started at http://192.168.4.1/ (scanned %u Wi-Fi networks)\n",
                apName.c_str(), static_cast<unsigned int>(gScannedSsids.size()));
}

void pollPortalDns() {
  int pktSize = gPortalDns.parsePacket();
  if (pktSize < 12 || pktSize > 512) {
    if (pktSize > 0) gPortalDns.flush();
    return;
  }
  uint8_t buf[512];
  int len = gPortalDns.read(buf, sizeof(buf));
  if (len < 12) return;
  // Only respond to standard queries (QR=0)
  if (buf[2] & 0x80) return;

  // Build minimal A-record response pointing any domain to 192.168.4.1
  uint8_t resp[512];
  if (len + 16 > static_cast<int>(sizeof(resp))) return;
  memcpy(resp, buf, len);
  resp[2] = 0x81;  // Response, Recursion Desired
  resp[3] = 0x80;  // Recursion Available, No Error
  resp[6] = 0x00;
  resp[7] = 0x01;  // ANCOUNT = 1
  resp[8] = 0x00; resp[9] = 0x00;
  resp[10] = 0x00; resp[11] = 0x00;

  // Answer section: pointer to QNAME (0xC00C), TYPE=A(1), CLASS=IN(1), TTL=60, RDLENGTH=4, IP=192.168.4.1
  const uint8_t ans[16] = {
      0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01,
      0x00, 0x00, 0x00, 0x3C, 0x00, 0x04,
      192, 168, 4, 1};
  memcpy(resp + len, ans, 16);

  gPortalDns.beginPacket(gPortalDns.remoteIP(), gPortalDns.remotePort());
  gPortalDns.write(resp, len + 16);
  gPortalDns.endPacket();
}

String buildPortalHtml() {
  String curSsid = (cfg.wifiSsid == "YOUR_WIFI_SSID") ? "" : cfg.wifiSsid;
  bool curInList = false;
  String opts;
  for (const auto& s : gScannedSsids) {
    bool sel = (curSsid.length() > 0 && s == curSsid);
    if (sel) curInList = true;
    opts += "<option value=\"" + htmlEscape(s) + "\"" + (sel ? " selected" : "") + ">" + htmlEscape(s) + "</option>";
  }
  bool useManualInit = gScannedSsids.empty() || (curSsid.length() > 0 && !curInList);
  opts += "<option value=\"__manual__\"" + String(useManualInit ? " selected" : "") + ">✏️ 手动输入其他 Wi-Fi...</option>";

  String html;
  html.reserve(3800);
  html += "<!DOCTYPE html><html lang='zh-CN'><head><meta charset='utf-8'>"
          "<meta name='viewport' content='width=device-width,initial-scale=1,maximum-scale=1'>"
          "<title>SpaceIR 配网</title><style>"
          "body{font-family:-apple-system,sans-serif;background:#f1f5f9;color:#0f172a;margin:0;padding:18px}"
          ".card{max-width:420px;margin:0 auto;background:#fff;border-radius:16px;padding:20px;box-shadow:0 4px 20px rgba(15,23,42,.08)}"
          "h2{margin:0 0 6px;font-size:18px}.sub{font-size:12px;color:#64748b;margin-bottom:16px}"
          "label{display:block;font-size:12px;font-weight:600;margin:12px 0 5px;color:#334155}"
          "input,select,textarea{width:100%;box-sizing:border-box;padding:10px 12px;border:1px solid #cbd5e1;border-radius:10px;font-size:15px;background:#fff}"
          "textarea{font-family:monospace;font-size:11px;min-height:70px}"
          ".pw-wrap{position:relative;display:flex;align-items:center}"
          ".pw-wrap input{padding-right:44px}"
          ".pw-eye{position:absolute;right:8px;width:32px;height:32px;margin:0;padding:0;border:none;background:transparent;color:#64748b;font-size:17px;cursor:pointer;display:flex;align-items:center;justify-content:center}"
          ".btn-submit{width:100%;margin-top:18px;padding:12px;border:none;border-radius:12px;background:#2563eb;color:#fff;font-size:15px;font-weight:700;cursor:pointer}"
          "details{margin-top:14px;border-top:1px dashed #e2e8f0;padding-top:10px}summary{font-size:12px;color:#2563eb;cursor:pointer}"
          "</style></head><body><div class='card'>"
          "<h2>📡 SpaceIR 红外设备配网</h2>"
          "<div class='sub'>固件 v" + String(kFirmwareVersion) + " · MAC: " + getHardwareMac() + "</div>"
          "<form method='POST' action='/save' onsubmit=\"var s=document.getElementById('sel');if(s.value!=='__manual__'){document.getElementById('ssid').value=s.value;}\">"
          "<label>Wi-Fi 网络（仅支持 2.4GHz）</label>"
          "<select id='sel' onchange=\"var m=this.value==='__manual__';var w=document.getElementById('manualWrap');w.style.display=m?'block':'none';if(!m){document.getElementById('ssid').value=this.value;}else{document.getElementById('ssid').value='';document.getElementById('ssid').focus();}\">" + opts + "</select>"
          "<div id='manualWrap' style='display:" + String(useManualInit ? "block" : "none") + "'>"
          "<label>手动输入 Wi-Fi 名称</label>"
          "<input id='ssid' name='ssid' value='" + htmlEscape(curSsid) + "' placeholder='输入 2.4GHz Wi-Fi 名称'>"
          "</div>"
          "<label>Wi-Fi 密码</label>"
          "<div class='pw-wrap'><input id='pass' name='pass' type='password' placeholder='输入 Wi-Fi 密码（留空不改）'>"
          "<button type='button' class='pw-eye' aria-label='显示密码' onclick=\"var p=document.getElementById('pass');var show=p.type==='password';p.type=show?'text':'password';this.textContent=show?'🙈':'👁️';\">👁️</button></div>"
          "<label>设备显示名称（可选）</label>"
          "<input name='name' value='" + htmlEscape(cfg.deviceName) + "' placeholder='例如：客厅、主卧'>"
          "<details><summary>高级设置（服务器地址 / mTLS 证书）</summary>"
          "<label>服务器域名</label><input name='host' value='" + htmlEscape(cfg.serverHost) + "'>"
          "<label>端口</label><input name='port' type='number' value='" + String(cfg.serverPort) + "'>"
          "<label>客户端证书 PEM（留空保留现有）</label><textarea name='cert' placeholder='-----BEGIN CERTIFICATE-----'></textarea>"
          "<label>客户端私钥 PEM（留空保留现有）</label><textarea name='key' placeholder='-----BEGIN PRIVATE KEY-----'></textarea>"
          "</details>"
          "<button type='submit' class='btn-submit'>保存并连接 Wi-Fi</button>"
          "</form></div></body></html>";
  return html;
}

void pollPortalHttp() {
  WiFiClient client = gPortalHttp.accept();
  if (!client) return;
  client.setTimeout(2000);

  String reqLine = client.readStringUntil('\n');
  reqLine.trim();
  if (reqLine.length() == 0) {
    client.stop();
    return;
  }

  int sp1 = reqLine.indexOf(' ');
  int sp2 = reqLine.indexOf(' ', sp1 + 1);
  String method = (sp1 > 0) ? reqLine.substring(0, sp1) : "GET";
  String path = (sp1 > 0 && sp2 > sp1) ? reqLine.substring(sp1 + 1, sp2) : "/";

  int contentLen = 0;
  while (client.connected()) {
    String h = client.readStringUntil('\n');
    h.trim();
    if (h.length() == 0) break;
    if (h.startsWith("Content-Length:") || h.startsWith("content-length:")) {
      contentLen = h.substring(15).toInt();
    }
  }

  if (method == "POST" && path == "/save") {
    String body;
    if (contentLen > 0 && contentLen <= 8192) {
      body.reserve(contentLen);
      uint32_t t0 = millis();
      while (static_cast<int>(body.length()) < contentLen && millis() - t0 < 2000) {
        while (client.available() && static_cast<int>(body.length()) < contentLen) {
          body += static_cast<char>(client.read());
        }
        delay(1);
      }
    }

    String ssid = getFormField(body, "ssid");
    String pass = getFormField(body, "pass");
    String name = getFormField(body, "name");
    String host = getFormField(body, "host");
    String portStr = getFormField(body, "port");
    String cert = getFormField(body, "cert");
    String key = getFormField(body, "key");
    ssid.trim(); host.trim(); name.trim();

    if (ssid.length() > 0) {
      cfg.wifiSsid = ssid;
      saveStringPref("wifi_ssid", cfg.wifiSsid);
    }
    if (pass.length() > 0) {
      cfg.wifiPassword = pass;
      saveStringPref("wifi_pass", cfg.wifiPassword);
    }
    if (name.length() > 0) {
      cfg.deviceName = name;
      saveStringPref("dev_name", cfg.deviceName);
    }
    if (host.length() > 0) {
      cfg.serverHost = host;
      saveStringPref("srv_host", cfg.serverHost);
    }
    long p = portStr.toInt();
    if (p >= 1 && p <= 65535) {
      cfg.serverPort = static_cast<uint16_t>(p);
      saveUShortPref("srv_port", cfg.serverPort);
    }
    if (cert.indexOf("BEGIN CERTIFICATE") >= 0) {
      cfg.clientCertPem = cert;
      saveStringPref("cli_cert", cfg.clientCertPem);
    }
    if (key.indexOf("PRIVATE KEY") >= 0) {
      cfg.clientKeyPem = key;
      saveStringPref("cli_key", cfg.clientKeyPem);
    }

    String okHtml = "<!DOCTYPE html><html lang='zh-CN'><head><meta charset='utf-8'>"
                    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
                    "<style>body{font-family:-apple-system,sans-serif;text-align:center;padding:48px 20px;background:#f1f5f9;color:#0f172a}"
                    ".box{max-width:360px;margin:0 auto;background:#fff;border-radius:16px;padding:24px;box-shadow:0 4px 16px rgba(0,0,0,.08)}</style>"
                    "</head><body><div class='box'><h2>✅ 配置已保存</h2>"
                    "<p>设备正在重启并连接 Wi-Fi：<b>" + htmlEscape(cfg.wifiSsid) + "</b></p>"
                    "<p style='font-size:13px;color:#64748b'>请切回正常 Wi-Fi 并打开 PWA 查看设备上线。</p></div></body></html>";
    client.print("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: " +
                 String(okHtml.length()) + "\r\n\r\n" + okHtml);
    client.flush();
    delay(200);
    client.stop();
    gPortalActive = false;
    gPortalDns.stop();
    gPortalHttp.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    Serial.printf("[Portal] Saved config via web portal (SSID=%s). Rebooting...\n", cfg.wifiSsid.c_str());
    delay(600);
    ESP.restart();
    return;
  }

  if (path == "/" || path.startsWith("/index")) {
    String page = buildPortalHtml();
    client.print("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " +
                 String(page.length()) + "\r\n\r\n" + page);
  } else {
    // Standard Captive Portal redirect so iPhone/Android auto-pop the config sheet
    client.print("HTTP/1.1 302 Found\r\nLocation: http://192.168.4.1/\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
  }
  client.flush();
  client.stop();
}

void pollBootButton() {
  if (digitalRead(BOOT_BTN_PIN) == LOW) {
    if (gBootHoldStartMs == 0) {
      gBootHoldStartMs = millis();
    } else if (millis() - gBootHoldStartMs >= 5000 && !gPortalActive) {
      gBootHoldStartMs = 0;
      Serial.println("[BTN] BOOT held 5s -> entering SoftAP provisioning portal!");
      startProvisioningPortal();
    }
  } else {
    gBootHoldStartMs = 0;
  }
}

// ================= Arduino Entry =================

void setup() {
  setCpuFrequencyMhz(80);  // 80MHz lowers heat & power while keeping Wi-Fi + hardware RMT rock-solid
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);  // OFF
  pinMode(BOOT_BTN_PIN, INPUT_PULLUP);

  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== Space Station ESP32-C3 IR Remote ===");

  // Never persist SoftAP state in ESP-IDF Wi-Fi NVS across reboots
  WiFi.persistent(false);
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);

  loadConfig();
  printConfig();
  Serial.println("Type 'help' in Serial Monitor (or hold BOOT 5s for SoftAP web config).");

  rmtInit();
#if ENABLE_IR_RX
  pinMode(IR_RX_PIN, INPUT_PULLUP);
  Serial.printf("[IR] Receiver ready on GPIO %d (on-demand in learn mode)\n", IR_RX_PIN);
#endif

  if (cfg.wifiSsid.length() == 0 || cfg.wifiSsid == "YOUR_WIFI_SSID") {
    Serial.println("[WiFi] No Wi-Fi configured -> auto-starting SoftAP provisioning portal.");
    startProvisioningPortal();
  } else {
    ensureWifi();
  }
}

void loop() {
  pollSerialCli();
  pollBootButton();

  if (gPortalActive) {
    pollPortalDns();
    pollPortalHttp();
    // Slow double-blink LED hint while in provisioning portal
    static uint32_t lastBlink = 0;
    if (millis() - lastBlink > 1500) {
      lastBlink = millis();
      blinkLed(1, 60, 0);
    }
    delay(2);
    return;
  }

  ensureWifi();

  if (WiFi.status() == WL_CONNECTED) {
    if (!wsConnected) {
      if (millis() >= nextReconnectMs) {
        if (!wsConnect()) {
          nextReconnectMs = millis() + reconnectBackoffMs;
          reconnectBackoffMs = min<uint32_t>(reconnectBackoffMs * 2, 30000);
        }
      }
    } else {
      wsPollIncoming();

      const uint32_t now = millis();
      const uint32_t hbIntervalMs = cfg.heartbeatIntervalSec * 1000UL;
      const uint32_t hbTimeoutMs  = cfg.heartbeatTimeoutSec * 1000UL;

      if (now - lastPingSentMs >= hbIntervalMs) {
        lastPingSentMs = now;
        JsonDocument ping;
        ping["type"] = "ping";
        ping["rssi"] = WiFi.RSSI();
        String out;
        serializeJson(ping, out);
        if (!wsSendText(out)) {
          wsDisconnect("Ping send failed");
        }
      }
      if (now - lastPongRecvMs >= hbTimeoutMs) {
        wsDisconnect("Heartbeat pong timeout");
      }
    }
  } else if (wsConnected) {
    wsDisconnect("WiFi lost");
  }

#if ENABLE_IR_RX
  if (learnMode) {
    pollIrReceiver();
  }
#endif

  delay(5);
}
