#pragma once

#include <Arduino.h>
#include <NimBLEDevice.h>

struct JkBmsData {
  float packVoltage = 0.0f;
  float packCurrent = 0.0f;
  float packPower = 0.0f;
  uint8_t soc = 0;
  float remainCap = 0.0f;
  float nomCap = 0.0f;
  float totalCycleAh = 0.0f;
  uint32_t cycleCount = 0;
  float tempMosfet = 0.0f;
  float temp1 = 0.0f;
  float temp2 = 0.0f;
  uint8_t cellCount = 0;
  float cellV[24] = {0};
  float avgCellV = 0.0f;
  float minCellV = 0.0f;
  float maxCellV = 0.0f;
  uint8_t minCellIdx = 0; // 0-based
  uint8_t maxCellIdx = 0; // 0-based
  uint16_t deltaV_mV = 0;
  bool chargeMOS = false;
  bool dischargeMOS = false;
  bool balancerOn = false;
  float balCurrent = 0.0f;
  uint8_t balAction = 0;
  bool alarmOV = false;
  bool alarmUV = false;
  bool alarmOC = false;
  bool alarmST = false;
  bool alarmOT = false;
  bool alarmUT = false;
  uint32_t uptimeSec = 0;

  // Frame 0x01 settings
  float cellOVP = 0.0f;
  float cellUVP = 0.0f;
  float balStartV = 0.0f;
  uint16_t balDelta_mV = 0;
  float chargeOCP = 0.0f;
  float dischargeOCP = 0.0f;

  // Frame 0x03 device info
  char vendorID[17] = {0};
  char hwVer[9] = {0};
  char swVer[9] = {0};
  char serialNo[17] = {0};
  uint32_t powerOnCount = 0;
};

class JkBmsBle {
public:
  using DataCallback = void (*)(const JkBmsData &data);

  void begin(const char *macAddress, const char *bleDeviceName = "ESP32-JkBms",
             bool preferBtCoex = true);
  void loop();

  bool isConnected() const;
  int getRssi() const;
  bool hasNewData() const;
  void clearNewData();
  unsigned long lastDataMs() const;
  bool getSnapshot(JkBmsData &out) const;
  void onData(DataCallback cb);

  void setKeepaliveMs(unsigned long ms) { _keepaliveMs = ms; }
  void setWatchdogMs(unsigned long ms) { _watchdogMs = ms; }
  void setReconnectDelayMs(unsigned long ms) { _reconnectDelayMs = ms; }

private:
  class ClientCallbacks : public NimBLEClientCallbacks {
  public:
    explicit ClientCallbacks(JkBmsBle *owner) : _owner(owner) {}
    void onConnect(NimBLEClient *c) override;
    void onDisconnect(NimBLEClient *c, int reason) override;

  private:
    JkBmsBle *_owner;
  };

  static JkBmsBle *_instance;
  static void notifyThunk(NimBLERemoteCharacteristic *pChar, uint8_t *data,
                          size_t length, bool isNotify);

  bool connect();
  bool sendActivation();
  bool sendKeepalive();
  void handleNotify(uint8_t *data, size_t length);
  void processFrame(uint8_t *buf, uint16_t len);
  void parseFrame01(uint8_t *buf, uint16_t len);
  void parseFrame02(uint8_t *buf, uint16_t len);
  void parseFrame03(uint8_t *buf, uint16_t len);

  char _mac[24] = {0};
  NimBLEClient *_client = nullptr;
  NimBLERemoteCharacteristic *_notifyChar = nullptr;
  ClientCallbacks _callbacks{this};
  DataCallback _dataCb = nullptr;

  volatile bool _connected = false;
  volatile bool _disconnectedFlag = false;
  volatile bool _newData = false;
  volatile unsigned long _lastDataMs = 0;

  unsigned long _lastConnectAttemptMs = 0;
  unsigned long _lastKeepaliveMs = 0;
  unsigned long _keepaliveMs = 5000;
  unsigned long _watchdogMs = 30000;
  unsigned long _reconnectDelayMs = 3000;

  uint8_t _rxBuf[600] = {0};
  uint16_t _rxLen = 0;

  JkBmsData _data;
  mutable portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
};
