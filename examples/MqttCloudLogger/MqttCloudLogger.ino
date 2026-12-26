#include <ArduinoJson.h>
#include <JkBmsBle.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>

// ── Override via -D compiler flags or replace placeholders below ──
#ifndef WIFI_SSID
#define WIFI_SSID "YOUR_WIFI_SSID"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS "YOUR_WIFI_PASSWORD"
#endif
#ifndef MQTT_HOST
#define MQTT_HOST "your-broker.emqxsl.com"
#endif
#ifndef MQTT_PORT
#define MQTT_PORT 8883
#endif
#ifndef MQTT_USER
#define MQTT_USER "YOUR_MQTT_USER"
#endif
#ifndef MQTT_PASS
#define MQTT_PASS "YOUR_MQTT_PASSWORD"
#endif
#ifndef MQTT_TOPIC
#define MQTT_TOPIC "solar/bms-01/telemetry"
#endif
#ifndef DEVICE_ID
#define DEVICE_ID "bms-01"
#endif
#ifndef BMS_MAC
#define BMS_MAC "AA:BB:CC:DD:EE:FF"
#endif
#ifndef ROOT_CA_PEM
#ifdef ROOT_CA_BODY
#define ROOT_CA_PEM                                                            \
  "-----BEGIN CERTIFICATE-----\n" ROOT_CA_BODY "\n-----END CERTIFICATE-----\n"
#else
#define ROOT_CA_PEM                                                            \
  "-----BEGIN CERTIFICATE-----\n"                                              \
  "REPLACE_WITH_YOUR_BROKER_CA_CERTIFICATE\n"                                  \
  "-----END CERTIFICATE-----\n"
#endif
#endif

JkBmsBle bms;
WiFiClientSecure wifiClient;
PubSubClient mqtt(wifiClient);
unsigned long lastPublishMs = 0;
unsigned long lastMqttAttemptMs = 0;
uint32_t seqNo = 1;

void ensureMqtt() {
  if (WiFi.status() != WL_CONNECTED || mqtt.connected())
    return;
  if (time(nullptr) < 1704067200)
    return;
  if (millis() - lastMqttAttemptMs < 5000)
    return;
  lastMqttAttemptMs = millis();

  Serial.printf("[MQTT] Connecting to %s...\n", MQTT_HOST);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setBufferSize(2048);
  if (mqtt.connect("ESP32-JkBms-Test", MQTT_USER, MQTT_PASS)) {
    Serial.println("[MQTT] Connected!");
  } else {
    Serial.printf("[MQTT] Failed rc=%d\n", mqtt.state());
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== JkBmsBle MqttCloudLogger ===");
  bms.begin(BMS_MAC, "ESP32-JkBms");

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  wifiClient.setCACert(ROOT_CA_PEM);
}

void loop() {
  bms.loop();
  ensureMqtt();
  mqtt.loop();

  if (bms.hasNewData() && millis() - lastPublishMs >= 5000) {
    lastPublishMs = millis();
    bms.clearNewData();

    JkBmsData d;
    if (bms.getSnapshot(d)) {
      Serial.printf("[BMS] V=%.3fV I=%+.2fA P=%+.1fW SoC=%u%% Cells=%u Delta=%umV RSSI=%ddBm\n",
                    d.packVoltage, d.packCurrent, d.packPower, d.soc, d.cellCount,
                    d.deltaV_mV, bms.getRssi());

      if (mqtt.connected()) {
        StaticJsonDocument<1536> doc;
        doc["device_id"] = DEVICE_ID;
        doc["sequence_no"] = seqNo++;
        doc["observed_at_ms"] = (uint64_t)time(nullptr) * 1000ULL + (millis() % 1000UL);
        doc["voltage"] = d.packVoltage;
        doc["current"] = d.packCurrent;
        doc["power"] = d.packPower;
        doc["soc"] = d.soc;
        doc["remain_ah"] = d.remainCap;
        doc["nominal_ah"] = d.nomCap;
        doc["cycles"] = d.cycleCount;
        doc["cycle_ah"] = d.totalCycleAh;
        doc["temp_mosfet"] = d.tempMosfet;
        doc["temp1"] = d.temp1;
        doc["temp2"] = d.temp2;
        doc["charge_mos"] = d.chargeMOS;
        doc["disch_mos"] = d.dischargeMOS;
        doc["balancer"] = d.balancerOn;
        doc["avg_cell_v"] = d.avgCellV;
        doc["min_cell_v"] = d.minCellV;
        doc["max_cell_v"] = d.maxCellV;
        doc["delta_mv"] = d.deltaV_mV;
        doc["alarm_ov"] = d.alarmOV;
        doc["alarm_uv"] = d.alarmUV;
        doc["alarm_oc"] = d.alarmOC;
        doc["alarm_ot"] = d.alarmOT;
        doc["uptime_sec"] = d.uptimeSec;

        JsonObject cells = doc.createNestedObject("cells");
        for (int i = 0; i < 24; i++) {
          if (d.cellV[i] <= 0.0f)
            continue;
          char k[5];
          sprintf(k, "c%02d", i + 1);
          cells[k] = d.cellV[i];
        }
        String payload;
        serializeJson(doc, payload);
        bool ok = mqtt.publish(MQTT_TOPIC, payload.c_str(), payload.length());
        Serial.printf("[MQTT] publish -> %s\n", ok ? "OK" : "FAIL");
      }
    }
  }
  delay(10);
}
