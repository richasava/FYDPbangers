/**
 * ALIVE WCL - ESP32-C6 bridge  (protobuf + COBS)
 * ------------------------------------------------
 * STM32 --UART1 921600 COBS+protobuf--> ESP32-C6 --WiFi/MQTT--> Mosquitto --> UE5
 *
 * Board:  ESP32C6 Dev Module
 * Tools:  USB CDC On Boot -> ENABLED  (or Serial prints nothing)
 *
 * Required files next to this .ino (copy from firmware/Core/):
 *   alive.pb.h  alive.pb.c
 *   pb.h  pb_common.h  pb_common.c
 *   pb_encode.h  pb_encode.c
 *   pb_decode.h  pb_decode.c
 *   cobs.h  cobs.c
 *
 * Library (Arduino Library Manager): PubSubClient by Nick O'Leary
 *
 * Wiring:
 *   STM32 PA9  (TX) --> ESP32 GPIO5 (RX1)
 *   STM32 PA10 (RX) <-- ESP32 GPIO4 (TX1)
 *   GND <-> GND  (common ground - mandatory)
 *   Power each board from its own USB cable.
 */

#include <WiFi.h>
#include <PubSubClient.h>

extern "C" {
  #include "alive.pb.h"
  #include "pb_decode.h"
  #include "pb_encode.h"
  #include "cobs.h"
}

// ---- User config -----------------------------------------------------------
static const char* WIFI_SSID   = "sheep";
static const char* WIFI_PASS   = "sheep123";
static const char* MQTT_HOST   = "192.168.137.1";  // host PC running Mosquitto
static const uint16_t MQTT_PORT = 1883;

static const char* TOPIC_BIOMETRICS = "alive/biometrics";
static const char* TOPIC_HAPTICS    = "alive/haptics";

// ---- UART to STM32 ---------------------------------------------------------
// NOTE: ESP32-C6 has only 2 UARTs and NO Serial2. Use Serial1.
// GPIO16/17 are the UART0 console pins on the C6, so we use GPIO4/5 instead.
#define STM32_UART   Serial1
#define STM32_BAUD   115200   // MUST match wcl.c WCL_UART_BAUD
                              // (921600 is the PCB target; breadboard needs 115200)
#define UART_RX_PIN  5
#define UART_TX_PIN  4

WiFiClient   net;
PubSubClient mqtt(net);

// COBS reassembly buffer for the incoming byte stream.
static uint8_t  rx_frame[cobs_encode_bufsize(alive_BiometricFrame_size) + 4];
static size_t   rx_len = 0;

// ---------------------------------------------------------------------------
static void connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("WiFi connecting");
  while (WiFi.status() != WL_CONNECTED) { delay(250); Serial.print("."); }
  Serial.printf("\nWiFi OK  ESP32 IP: %s\n", WiFi.localIP().toString().c_str());
  Serial.println("(use your LAPTOP's WiFi IP for MQTT_HOST, not this one)");
}

// Forward a haptic command from the broker down to the STM32.
static void onMqtt(char* topic, byte* payload, unsigned int len) {
  if (strcmp(topic, TOPIC_HAPTICS) != 0) return;

  alive_HapticCommand cmd = alive_HapticCommand_init_zero;
  pb_istream_t is = pb_istream_from_buffer(payload, len);
  if (!pb_decode(&is, alive_HapticCommand_fields, &cmd)) return;

  // Re-encode + COBS + deliver over UART to the STM32.
  uint8_t pb[alive_HapticCommand_size];
  pb_ostream_t os = pb_ostream_from_buffer(pb, sizeof(pb));
  if (!pb_encode(&os, alive_HapticCommand_fields, &cmd)) return;

  uint8_t framed[cobs_encode_bufsize(sizeof(pb)) + 1];
  size_t n = cobs_encode(pb, os.bytes_written, framed);
  framed[n++] = 0x00;
  STM32_UART.write(framed, n);
}

static void connectMqtt() {
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMqtt);
  while (!mqtt.connected()) {
    if (mqtt.connect("alive-bau-bridge")) {
      mqtt.subscribe(TOPIC_HAPTICS, 1);   // QoS 1 for haptics
      Serial.println("MQTT connected");
    } else {
      Serial.printf("MQTT rc=%d, retry\n", mqtt.state());
      delay(1000);
    }
  }
}

// Decode one reassembled COBS block, decode protobuf, publish raw bytes to MQTT.
static void handleFrame(const uint8_t* cobs, size_t len) {
  // Hex-dump the raw COBS block so we can compare against the STM32 dump.
  Serial.printf("[rx] cobs_len=%d bytes:", (int)len);
  for (size_t i = 0; i < len && i < 48; i++) Serial.printf(" %02X", cobs[i]);
  Serial.println();

  uint8_t decoded[alive_BiometricFrame_size];
  bool is_empty_proto = (len == 1 && cobs[0] == 0x01);
  size_t dlen = is_empty_proto ? 0 : cobs_decode_max(cobs, len, decoded, sizeof(decoded));
  if (!is_empty_proto && dlen == 0) { Serial.println("[rx] COBS decode FAILED"); return; }

  alive_BiometricFrame f = alive_BiometricFrame_init_zero;
  if (dlen > 0) {
    pb_istream_t is = pb_istream_from_buffer(decoded, dlen);
    if (!pb_decode(&is, alive_BiometricFrame_fields, &f)) {
      Serial.println("[rx] protobuf decode FAILED");
      return;
    }
  }

  Serial.printf("[frame] seq=%lu roll=%.1f pitch=%.1f yaw=%.1f imu=%d hr=%.1f(%d) gsr=%.3f(%d)\n",
                (unsigned long)f.seq, f.imu_roll, f.imu_pitch, f.imu_yaw, f.imu_valid,
                f.hr_bpm, f.hr_valid, f.gsr_conductance, f.gsr_valid);

  if (!mqtt.connected()) connectMqtt();

  // Production stream: raw protobuf on alive/biometrics (QoS 0)
  bool ok = mqtt.publish(TOPIC_BIOMETRICS, decoded, dlen, false);

  // Debug mirror: human-readable JSON on alive/biometrics/json
  // (doc 3.2.3 - JSON retained as a debug-mode encoding). Lets you watch the
  // stream with a plain mosquitto_sub during the demo.
  // Full biometric schema - all channels present now so the subscriber (UE5)
  // is written once against the final field set. Channels not yet live report
  // 0 with their *_valid flag = 0; they flip to real values as sensors come
  // online (HR when the MAX30102 is soldered, GSR when its front end is added).
  char json[224];
  int jlen = snprintf(json, sizeof(json),
      "{\"seq\":%lu,"
      "\"roll\":%.1f,\"pitch\":%.1f,\"yaw\":%.1f,\"imu_valid\":%d,"
      "\"hr\":%.1f,\"hr_valid\":%d,"
      "\"gsr\":%.3f,\"gsr_valid\":%d}",
      (unsigned long)f.seq,
      f.imu_roll, f.imu_pitch, f.imu_yaw, f.imu_valid,
      f.hr_bpm, f.hr_valid,
      f.gsr_conductance, f.gsr_valid);
  if (jlen > 0 && jlen < (int)sizeof(json)) {
    mqtt.publish("alive/biometrics/json", (uint8_t*)json, jlen, false);
  }

  Serial.printf("[mqtt] publish %s\n", ok ? "OK" : "FAIL");
}

// Pull bytes from the STM32, split COBS frames on the 0x00 delimiter.
static uint32_t total_bytes = 0;
static uint32_t zero_count  = 0;
static void pumpUart() {
  while (STM32_UART.available()) {
    uint8_t b = STM32_UART.read();
    total_bytes++;
    if (b == 0x00) {
      zero_count++;
      if (rx_len > 0) handleFrame(rx_frame, rx_len);
      rx_len = 0;
    } else if (rx_len < sizeof(rx_frame)) {
      rx_frame[rx_len++] = b;
    } else {
      rx_len = 0; // overflow, resync on next delimiter
    }
  }
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && (millis() - t0 < 2000)) { delay(10); }

  Serial.println();
  Serial.println("ESP32-C6 ready, listening for STM32 frames");

  // Bring the UART up first so the STM32 link works even before WiFi/MQTT.
  STM32_UART.begin(STM32_BAUD, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);

  connectWifi();   // blocks until associated - set WIFI_SSID/WIFI_PASS
  connectMqtt();   // blocks until broker reachable - set MQTT_HOST
}

void loop() {
  if (!mqtt.connected()) connectMqtt();
  mqtt.loop();
  pumpUart();

  // Heartbeat every 3s - shows total bytes received from STM32
  static uint32_t last_hb = 0;
  if (millis() - last_hb > 3000) {
    last_hb = millis();
    Serial.printf("[heartbeat] uart_bytes=%lu zero_bytes=%lu buf_len=%d mqtt=%s\n",
                  total_bytes, zero_count, (int)rx_len,
                  mqtt.connected() ? "OK" : "DISCONNECTED");
  }
}
