/**
 * ALIVE WCL - ASCII bridge (ESP32-C6)
 * ------------------------------------
 * Stage 2 of the bring-up sequence. The STM32 sends plain ASCII lines:
 *   "R:<roll>,P:<pitch>\n"   e.g. "R:12.3,P:-4.5\n"
 *
 * This sketch:
 *   1. Receives those lines from the STM32 over UART1 (GPIO5/4)
 *   2. Connects to WiFi
 *   3. Publishes each line as JSON to MQTT topic  alive/biometrics
 *      e.g.  {"roll":12.3,"pitch":-4.5}
 *   4. Prints a heartbeat + per-frame log so you can watch it in Serial Monitor
 *
 * No protobuf, no COBS. Once this is verified end-to-end, the final step is
 * to switch the STM32 to wcl.c (protobuf+COBS) and the ESP32 to
 * wcl_esp32_bridge.ino which decodes that format.
 *
 * Board:   ESP32C6 Dev Module
 * Tools:   USB CDC On Boot -> ENABLED
 * Library: PubSubClient by Nick O'Leary (install via Library Manager)
 *
 * Wiring:
 *   STM32 PA9  (TX) --> ESP32 GPIO5 (RX1)
 *   STM32 PA10 (RX) <-- ESP32 GPIO4 (TX1)
 *   GND <-> GND
 */

#include <WiFi.h>
#include <PubSubClient.h>

// ---- Fill these in ---------------------------------------------------------
static const char* WIFI_SSID  = "Elora_House";
static const char* WIFI_PASS  = "RogersElora";
static const char* MQTT_HOST  = "10.130.6.244";   // host PC LAN IP
static const int   MQTT_PORT  = 1883;
// ---------------------------------------------------------------------------

#define STM32_UART   Serial1
#define STM32_BAUD   115200
#define UART_RX_PIN  5
#define UART_TX_PIN  4

#define TOPIC_BIOMETRICS  "alive/biometrics"

WiFiClient   net;
PubSubClient mqtt(net);

// Line reassembly buffer - accumulates bytes until \n
static char  rx_line[64];
static int   rx_pos = 0;
static uint32_t frames_published = 0;

// ---- WiFi ------------------------------------------------------------------
static void connectWifi() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.print("WiFi connecting");
    while (WiFi.status() != WL_CONNECTED) {
        delay(300);
        Serial.print(".");
    }
    Serial.printf("\nWiFi OK  IP: %s\n", WiFi.localIP().toString().c_str());
}

// ---- MQTT ------------------------------------------------------------------
static void connectMqtt() {
    mqtt.setServer(MQTT_HOST, MQTT_PORT);
    Serial.print("MQTT connecting");
    while (!mqtt.connected()) {
        if (mqtt.connect("alive-bau")) {
            Serial.println(" OK");
        } else {
            Serial.printf(" rc=%d retry\n", mqtt.state());
            delay(1000);
        }
    }
}

// ---- Parse and publish one ASCII line from the STM32 -----------------------
// Expected format: "R:<float>,P:<float>"
static void handleLine(const char* line) {
    float roll = 0, pitch = 0;
    if (sscanf(line, "R:%f,P:%f", &roll, &pitch) != 2) {
        Serial.printf("[skip] bad frame: %s\n", line);
        return;
    }

    // Build a tiny JSON payload
    char json[64];
    int jlen = snprintf(json, sizeof(json),
                        "{\"roll\":%.1f,\"pitch\":%.1f}", roll, pitch);

    if (!mqtt.connected()) connectMqtt();

    // QoS 0 - biometric stream is self-refreshing, no ack needed
    bool ok = mqtt.publish(TOPIC_BIOMETRICS, (uint8_t*)json, jlen, false);

    frames_published++;
    Serial.printf("[%lu] %s  ->  %s  (%s)\n",
                  frames_published, line, json, ok ? "OK" : "FAIL");
}

// ---- Pull bytes off UART, split on newline ---------------------------------
static void pumpUart() {
    while (STM32_UART.available()) {
        char c = (char)STM32_UART.read();
        if (c == '\n' || c == '\r') {
            if (rx_pos > 0) {
                rx_line[rx_pos] = '\0';
                handleLine(rx_line);
                rx_pos = 0;
            }
        } else if (rx_pos < (int)sizeof(rx_line) - 1) {
            rx_line[rx_pos++] = c;
        } else {
            // overflow - drop and resync
            rx_pos = 0;
        }
    }
}

// ---- Arduino entry points --------------------------------------------------
void setup() {
    Serial.begin(115200);
    uint32_t t0 = millis();
    while (!Serial && (millis() - t0 < 2000)) { delay(10); }

    Serial.println("\nALIVE WCL ASCII bridge - ESP32-C6");

    STM32_UART.begin(STM32_BAUD, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);
    Serial.printf("UART1 up: RX=GPIO%d TX=GPIO%d @ %d baud\n",
                  UART_RX_PIN, UART_TX_PIN, STM32_BAUD);

    connectWifi();
    connectMqtt();

    Serial.printf("Publishing to mqtt://%s:%d/%s\n",
                  MQTT_HOST, MQTT_PORT, TOPIC_BIOMETRICS);
}

void loop() {
    if (!mqtt.connected()) connectMqtt();
    mqtt.loop();
    pumpUart();
}
