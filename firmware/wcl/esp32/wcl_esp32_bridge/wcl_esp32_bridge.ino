/**
 * ALIVE WCL - ESP32-C6 bridge (protobuf + COBS)
 *
 * STM32 PA9  (TX) --> ESP32 GPIO5 (RX1)
 * STM32 PA10 (RX) <-- ESP32 GPIO4 (TX1)
 * GND <-> GND. Power each board from its own USB cable.
 *
 * Board: ESP32C6 Dev Module, USB CDC On Boot enabled.
 * Library: PubSubClient by Nick O'Leary.
 */
#include <WiFi.h>
#include <PubSubClient.h>
#include "wcl_secrets.h"

extern "C" {
  #include "alive.pb.h"
  #include "pb_decode.h"
  #include "pb_encode.h"
  #include "cobs.h"
}

static const char* WIFI_SSID = ALIVE_WIFI_SSID;
static const char* WIFI_PASS = ALIVE_WIFI_PASS;
static const char* MQTT_HOST = ALIVE_MQTT_HOST;
static const uint16_t MQTT_PORT = ALIVE_MQTT_PORT;

static const char* TOPIC_BIOMETRICS = "alive/biometrics";
static const char* TOPIC_HAPTICS = "alive/haptics";

#define STM32_UART Serial1
#define STM32_BAUD 115200
#define UART_RX_PIN 5
#define UART_TX_PIN 4

static constexpr uint32_t WIFI_RETRY_MS = 5000;
static constexpr uint32_t MQTT_RETRY_MS = 3000;
static constexpr uint32_t UART_FRAME_TIMEOUT_MS = 100;

WiFiClient net;
PubSubClient mqtt(net);

static uint8_t rx_frame[cobs_encode_bufsize(alive_BiometricFrame_size) + 4];
static size_t rx_len = 0;
static bool rx_dropping = false;
static uint32_t last_uart_byte_ms = 0;
static uint32_t next_wifi_attempt_ms = 0;
static uint32_t next_mqtt_attempt_ms = 0;
static bool wifi_started = false;
static bool wifi_was_connected = false;
static char mqtt_client_id[32];

static uint32_t total_bytes = 0;
static uint32_t frame_count = 0;
static uint32_t frame_errors = 0;
static uint32_t frame_timeouts = 0;
static uint32_t frame_overflows = 0;
static uint32_t mqtt_drops = 0;
static uint32_t haptic_errors = 0;

static bool timeReached(uint32_t now, uint32_t deadline) {
  return (int32_t)(now - deadline) >= 0;
}

static void onMqtt(char* topic, byte* payload, unsigned int len) {
  if (strcmp(topic, TOPIC_HAPTICS) != 0) return;

  alive_HapticCommand cmd = alive_HapticCommand_init_zero;
  pb_istream_t input = pb_istream_from_buffer(payload, len);
  if (!pb_decode(&input, alive_HapticCommand_fields, &cmd)) {
    haptic_errors++;
    return;
  }

  uint8_t pb[alive_HapticCommand_size];
  pb_ostream_t output = pb_ostream_from_buffer(pb, sizeof(pb));
  if (!pb_encode(&output, alive_HapticCommand_fields, &cmd)) {
    haptic_errors++;
    return;
  }

  uint8_t framed[cobs_encode_bufsize(alive_HapticCommand_size) + 1];
  size_t frame_len = cobs_encode(pb, output.bytes_written, framed);
  framed[frame_len++] = 0x00;
  if (STM32_UART.write(framed, frame_len) != frame_len) {
    haptic_errors++;
  }
}

static void maintainWifi() {
  const uint32_t now = millis();
  if (WiFi.status() == WL_CONNECTED) {
    if (!wifi_was_connected) {
      wifi_was_connected = true;
      Serial.printf("WiFi connected: %s\n", WiFi.localIP().toString().c_str());
    }
    return;
  }

  if (wifi_was_connected) {
    wifi_was_connected = false;
    mqtt.disconnect();
    Serial.println("WiFi lost; UART capture continues");
  }
  if (!timeReached(now, next_wifi_attempt_ms)) return;

  next_wifi_attempt_ms = now + WIFI_RETRY_MS;
  if (!wifi_started) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.persistent(false);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    wifi_started = true;
  } else {
    WiFi.reconnect();
  }
  Serial.println("WiFi reconnect requested");
}

static void maintainMqtt() {
  const uint32_t now = millis();
  if (WiFi.status() != WL_CONNECTED || mqtt.connected()) return;
  if (!timeReached(now, next_mqtt_attempt_ms)) return;

  next_mqtt_attempt_ms = now + MQTT_RETRY_MS;
  if (mqtt.connect(mqtt_client_id)) {
    if (!mqtt.subscribe(TOPIC_HAPTICS, 1)) {
      mqtt.disconnect();
      Serial.println("Haptic subscribe failed, retrying MQTT");
    } else {
      Serial.println("MQTT connected");
    }
  } else {
    Serial.printf("MQTT unavailable (rc=%d); retrying\n", mqtt.state());
  }
}

static void handleFrame(const uint8_t* cobs, size_t len) {
  uint8_t decoded[alive_BiometricFrame_size];
  const bool empty_proto = (len == 1 && cobs[0] == 0x01);
  const size_t decoded_len = empty_proto
      ? 0
      : cobs_decode_max(cobs, len, decoded, sizeof(decoded));
  if (!empty_proto && decoded_len == 0) {
    frame_errors++;
    return;
  }

  alive_BiometricFrame frame = alive_BiometricFrame_init_zero;
  if (decoded_len > 0) {
    pb_istream_t input = pb_istream_from_buffer(decoded, decoded_len);
    if (!pb_decode(&input, alive_BiometricFrame_fields, &frame)) {
      frame_errors++;
      return;
    }
  }
  frame_count++;

  if (!mqtt.connected()) {
    mqtt_drops++;
    return;
  }

  bool published = mqtt.publish(TOPIC_BIOMETRICS, decoded, decoded_len, false);
  char json[224];
  const int json_len = snprintf(json, sizeof(json),
      "{\"seq\":%lu,"
      "\"roll\":%.1f,\"pitch\":%.1f,\"yaw\":%.1f,\"imu_valid\":%d,"
      "\"hr\":%.1f,\"hr_valid\":%d,"
      "\"gsr\":%.3f,\"gsr_valid\":%d}",
      (unsigned long)frame.seq,
      frame.imu_roll, frame.imu_pitch, frame.imu_yaw, frame.imu_valid,
      frame.hr_bpm, frame.hr_valid,
      frame.gsr_conductance, frame.gsr_valid);
  if (json_len > 0 && json_len < (int)sizeof(json)) {
    published = mqtt.publish(
        "alive/biometrics/json", (uint8_t*)json, json_len, false) && published;
  }
  if (!published) mqtt_drops++;
}

static void pumpUart() {
  const uint32_t now = millis();
  if ((rx_len > 0)
      && (uint32_t)(now - last_uart_byte_ms) > UART_FRAME_TIMEOUT_MS) {
    rx_len = 0;
    rx_dropping = true;
    last_uart_byte_ms = now;
    frame_timeouts++;
  }

  // A synchronous broker reconnect can leave old samples in the UART FIFO.
  // Never replay that backlog to the game as if it were fresh motion.
  static uint32_t last_poll_ms = 0;
  const bool stalled = (uint32_t)(now - last_poll_ms) >= 100u;
  last_poll_ms = now;
  int pending = STM32_UART.available();
  if (stalled && pending > 0) {
    rx_len = 0;
    rx_dropping = true;
    while (pending-- > 0) {
      const int b = STM32_UART.read();
      if (b < 0) break;
      total_bytes++;
      if (b == 0) mqtt_drops++;
      rx_dropping = b != 0;
    }
    last_uart_byte_ms = millis();
    return;
  }
  // Limit each pass to the snapshot so continuous input cannot starve MQTT.
  while (pending-- > 0) {
    const uint8_t byte_value = STM32_UART.read();
    total_bytes++;
    last_uart_byte_ms = millis();

    if (byte_value == 0x00) {
      if (!rx_dropping && rx_len > 0) handleFrame(rx_frame, rx_len);
      rx_len = 0;
      rx_dropping = false;
    } else if (rx_dropping) {
      continue;
    } else if (rx_len < sizeof(rx_frame)) {
      rx_frame[rx_len++] = byte_value;
    } else {
      rx_len = 0;
      rx_dropping = true;
      frame_overflows++;
    }
  }
}

void setup() {
  Serial.begin(115200);
  const uint32_t serial_start = millis();
  while (!Serial && (millis() - serial_start < 2000)) delay(10);

  Serial.println("\nALIVE ESP32-C6 bridge starting");
  STM32_UART.setRxBufferSize(8192);
  STM32_UART.begin(STM32_BAUD, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);

  snprintf(mqtt_client_id, sizeof(mqtt_client_id),
           "alive-bau-%04X", (uint16_t)(ESP.getEfuseMac() & 0xFFFFu));
  net.setTimeout(1000);
  net.setConnectionTimeout(750);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMqtt);
  mqtt.setKeepAlive(5);
  mqtt.setSocketTimeout(1);
  mqtt.setBufferSize(512);

  maintainWifi();
}

void loop() {
  // Drain UART before and after network work. Frames may be dropped while the
  // broker is unavailable, but stream capture and delimiter resync never stop.
  pumpUart();
  maintainWifi();
  maintainMqtt();
  if (mqtt.connected()) mqtt.loop();
  pumpUart();

  static uint32_t last_heartbeat_ms = 0;
  const uint32_t now = millis();
  if ((uint32_t)(now - last_heartbeat_ms) >= 3000u) {
    last_heartbeat_ms = now;
    Serial.printf(
        "[status] wifi=%s mqtt=%s bytes=%lu frames=%lu bad=%lu "
        "timeouts=%lu overflow=%lu dropped=%lu haptic_err=%lu\n",
        WiFi.status() == WL_CONNECTED ? "OK" : "DOWN",
        mqtt.connected() ? "OK" : "DOWN",
        (unsigned long)total_bytes, (unsigned long)frame_count,
        (unsigned long)frame_errors, (unsigned long)frame_timeouts,
        (unsigned long)frame_overflows, (unsigned long)mqtt_drops,
        (unsigned long)haptic_errors);
  }
  delay(1);
}
