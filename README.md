# JkBmsBle

An **ESP32 NimBLE** library for **Jikong (JK) BMS** over Bluetooth Low Energy (`JK02_32S` / `JK-PB` inverter series, v19+ firmware).

Built for real-world Wi-Fi + BLE coexistence with thread-safe snapshots, frame checksum validation, and full 32-bit telemetry parsing.

---

## Features
- **Non-blocking state machine:** `begin()` / `loop()` handles BLE connect, `0x97` → `0x96` activation, 5s `0x96` keepalive, and automatic 30s watchdog reconnect.
- **Sliding-window frame parser:** Resyncs cleanly on `0x55 0xAA 0xEB 0x90` headers and verifies the JK frame checksum before updating data.
- **Thread-safe snapshots:** `getSnapshot(JkBmsData&)` copies telemetry inside a `portMUX_TYPE` critical section so Wi-Fi/MQTT tasks never read torn data.
- **Wi-Fi + BLE coexistence:** Enables `esp_coex_preference_set(ESP_COEX_PREFER_BT)` by default.
- **Full 32-bit parsing:** Supports `> 32.7 A` pack current (`s32le`), `> 65.5 Ah` remaining/nominal/cycle capacity (`u32le`), up to 24 cells, MOSFET/cell temperatures, balancing current/action, all 6 alarms, Frame `0x01` protection settings, and Frame `0x03` device info.

---

## Supported Hardware
- **MCUs:** ESP32, ESP32-S3, ESP32-C3 (Arduino-ESP32 + `NimBLE-Arduino >= 2.0.0`)
- **BMS Protocol:** Jikong `JK02_32S` / `JK-PB` BLE BMS (v19+ firmware)

| BMS Model | Status |
|---|---|
| `JK-PB2A16S15P` | Tested and working |
| `JK-PB1A16S15P` | Should work (not tested yet) |
| `JK-PB2A16S20P` | Should work (not tested yet) |
| `JK-PB1A16S20P` | Should work (not tested yet) |

---

## Installation

### 1. Arduino IDE Library Manager
1. Open **Arduino IDE → Sketch → Include Library → Manage Libraries...**
2. Search for **`JkBmsBle`** and click **Install** (install `NimBLE-Arduino` if prompted).

### 2. Arduino CLI
```bash
arduino-cli lib install JkBmsBle
# Or directly from GitHub:
arduino-cli lib install --git-url https://github.com/arushan2/JkBmsBle.git
```

### 3. PlatformIO (`platformio.ini`)
```ini
lib_deps =
  h2zero/NimBLE-Arduino@^2.0.0
  JkBmsBle
```

### 4. Manual `.zip` Install
Download `JkBmsBle-1.0.0.zip` from Releases and install via **Arduino IDE → Sketch → Include Library → Add .ZIP Library...**.

---

## Quick Start

```cpp
#include <JkBmsBle.h>

JkBmsBle bms;

void setup() {
  Serial.begin(115200);
  bms.begin("AA:BB:CC:DD:EE:FF"); // Your JK BMS BLE MAC address
}

void loop() {
  bms.loop();

  JkBmsData d;
  if (bms.hasNewData() && bms.getSnapshot(d)) {
    bms.clearNewData();
    Serial.printf("V=%.3fV I=%+.2fA P=%+.1fW SoC=%u%% Cells=%u Delta=%umV\n",
                  d.packVoltage, d.packCurrent, d.packPower,
                  d.soc, d.cellCount, d.deltaV_mV);
  }
  delay(10);
}
```

---

## Examples
- **`examples/BasicSerialMonitor`:** Prints pack voltage, current, power, SoC, cell count, delta mV, MOSFET temp, and BLE RSSI over Serial.
- **`examples/MqttCloudLogger`:** Connects to Wi-Fi + TLS MQTT (`PubSubClient` + `ArduinoJson`) and publishes full JSON telemetry.

Both examples support compile-time `#ifndef` overrides so you never have to hardcode credentials:
```bash
arduino-cli compile --upload -p /dev/cu.usbserial-110 \
  --fqbn esp32:esp32:esp32s3:PartitionScheme=min_spiffs \
  --build-property 'compiler.cpp.extra_flags=-DBMS_MAC="AA:BB:CC:DD:EE:FF"' \
  examples/BasicSerialMonitor
```

---

## API Reference

### `JkBmsBle`
| Method | Description |
|---|---|
| `begin(mac, name, preferBtCoex)` | Initializes NimBLE and starts connecting to `mac`. |
| `loop()` | Non-blocking state machine; call every `loop()`. |
| `isConnected()` | Returns `true` when BLE link is active. |
| `getRssi()` | Returns current BLE RSSI in dBm (`0` if disconnected). |
| `hasNewData()` / `clearNewData()` | Tracks fresh Frame `0x02` updates. |
| `getSnapshot(JkBmsData &out)` | Thread-safe copy of latest parsed telemetry. |
| `onData(callback)` | Optional callback invoked when a new `0x02` frame arrives. |
| `setKeepaliveMs(ms)` | Silence threshold before sending `0x96` (default `5000`). |
| `setWatchdogMs(ms)` | Silence threshold before reconnecting (default `30000`). |

### `JkBmsData` Fields
- **Pack:** `packVoltage`, `packCurrent`, `packPower`, `soc`, `remainCap`, `nomCap`, `totalCycleAh`, `cycleCount`, `uptimeSec`
- **Cells:** `cellCount`, `cellV[24]`, `avgCellV`, `minCellV`, `maxCellV`, `minCellIdx`, `maxCellIdx`, `deltaV_mV`
- **Thermal & Control:** `tempMosfet`, `temp1`, `temp2`, `chargeMOS`, `dischargeMOS`, `balancerOn`, `balCurrent`, `balAction`
- **Alarms:** `alarmOV`, `alarmUV`, `alarmOC`, `alarmST`, `alarmOT`, `alarmUT`
- **Settings (`0x01`) & Info (`0x03`):** `cellOVP`, `cellUVP`, `balStartV`, `balDelta_mV`, `chargeOCP`, `dischargeOCP`, `vendorID`, `hwVer`, `swVer`, `serialNo`, `powerOnCount`

---

## Troubleshooting
- **Flash size error with Wi-Fi + TLS + BLE:** Select `PartitionScheme=min_spiffs` (or custom 3 MB app partition).
- **Frequent `reason=520` disconnects:** Keep BLE RSSI better than `-80 dBm` and close the JK BMS mobile app (the BMS only supports one stable BLE client at a time).

---

## License
MIT License — see [LICENSE](LICENSE).
