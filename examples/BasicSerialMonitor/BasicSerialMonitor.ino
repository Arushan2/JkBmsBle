#include <JkBmsBle.h>

#ifndef BMS_MAC
#define BMS_MAC "AA:BB:CC:DD:EE:FF"
#endif

JkBmsBle bms;
unsigned long lastPrintMs = 0;

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("Starting JkBmsBle BasicSerialMonitor...");
  bms.begin(BMS_MAC, "ESP32-JkBms");
}

void loop() {
  bms.loop();

  if (millis() - lastPrintMs >= 3000) {
    lastPrintMs = millis();
    JkBmsData d;
    if (bms.isConnected() && bms.getSnapshot(d)) {
      Serial.printf(
          "V=%.3fV I=%+.2fA P=%+.1fW SoC=%u%% Cells=%u Delta=%umV MOS=%.1fC RSSI=%ddBm\n",
          d.packVoltage, d.packCurrent, d.packPower, d.soc, d.cellCount,
          d.deltaV_mV, d.tempMosfet, bms.getRssi());
    } else {
      Serial.println("Waiting for JK BMS BLE connection...");
    }
  }
  delay(10);
}
