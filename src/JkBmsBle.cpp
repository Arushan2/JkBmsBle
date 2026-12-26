#include "JkBmsBle.h"
#include "esp_coexist.h"
#include <math.h>
#include <string.h>

static constexpr const char *JK_SERVICE_UUID = "0000ffe0-0000-1000-8000-00805f9b34fb";
static constexpr const char *JK_NOTIFY_UUID  = "0000ffe1-0000-1000-8000-00805f9b34fb";

static const uint8_t JK_CMD_DEVICE_INFO[] = {
    0xAA, 0x55, 0x90, 0xEB, 0x97, 0x00, 0xDF, 0x52, 0x88, 0x67,
    0x9D, 0x0A, 0x09, 0x6B, 0x9A, 0xF6, 0x70, 0x9A, 0x17, 0xFD};

static const uint8_t JK_CMD_CELL_INFO[] = {
    0xAA, 0x55, 0x90, 0xEB, 0x96, 0x00, 0xF4, 0x5F, 0xE2, 0x03,
    0x6D, 0xFB, 0xE0, 0x38, 0xAA, 0xBC, 0x44, 0x12, 0x34, 0xB8};

static inline uint16_t u16le(const uint8_t *b, int i) {
  return (uint16_t)b[i] | ((uint16_t)b[i + 1] << 8);
}
static inline uint32_t u32le(const uint8_t *b, int i) {
  return (uint32_t)b[i] | ((uint32_t)b[i + 1] << 8) |
         ((uint32_t)b[i + 2] << 16) | ((uint32_t)b[i + 3] << 24);
}
static inline int16_t s16le(const uint8_t *b, int i) { return (int16_t)u16le(b, i); }
static inline int32_t s32le(const uint8_t *b, int i) { return (int32_t)u32le(b, i); }

JkBmsBle *JkBmsBle::_instance = nullptr;

void JkBmsBle::ClientCallbacks::onConnect(NimBLEClient *c) {
  (void)c;
  _owner->_connected = true;
}

void JkBmsBle::ClientCallbacks::onDisconnect(NimBLEClient *c, int reason) {
  (void)c;
  (void)reason;
  _owner->_connected = false;
  _owner->_disconnectedFlag = true;
  _owner->_notifyChar = nullptr;
}

void JkBmsBle::notifyThunk(NimBLERemoteCharacteristic *pChar, uint8_t *data,
                           size_t length, bool isNotify) {
  (void)pChar;
  (void)isNotify;
  if (_instance)
    _instance->handleNotify(data, length);
}

void JkBmsBle::begin(const char *macAddress, const char *bleDeviceName,
                     bool preferBtCoex) {
  _instance = this;
  strncpy(_mac, macAddress ? macAddress : "", sizeof(_mac) - 1);
  _mac[sizeof(_mac) - 1] = '\0';

  NimBLEDevice::init(bleDeviceName ? bleDeviceName : "ESP32-JkBms");
  if (preferBtCoex)
    esp_coex_preference_set(ESP_COEX_PREFER_BT);

  _connected = false;
  _disconnectedFlag = false;
  _lastConnectAttemptMs = 0;
}

bool JkBmsBle::isConnected() const {
  return _connected && !_disconnectedFlag && _client != nullptr &&
         _client->isConnected();
}

int JkBmsBle::getRssi() const {
  return isConnected() ? _client->getRssi() : 0;
}

bool JkBmsBle::hasNewData() const { return _newData; }
void JkBmsBle::clearNewData() { _newData = false; }
unsigned long JkBmsBle::lastDataMs() const { return _lastDataMs; }

bool JkBmsBle::getSnapshot(JkBmsData &out) const {
  portENTER_CRITICAL(&_mux);
  out = _data;
  portEXIT_CRITICAL(&_mux);
  return out.cellCount > 0 || out.packVoltage > 0.0f;
}

void JkBmsBle::onData(DataCallback cb) { _dataCb = cb; }

bool JkBmsBle::sendActivation() {
  if (!_notifyChar || !_client || !_client->isConnected())
    return false;
  if (!_notifyChar->writeValue((uint8_t *)JK_CMD_DEVICE_INFO,
                               sizeof(JK_CMD_DEVICE_INFO), false))
    return false;
  delay(150);
  return _notifyChar->writeValue((uint8_t *)JK_CMD_CELL_INFO,
                                 sizeof(JK_CMD_CELL_INFO), false);
}

bool JkBmsBle::sendKeepalive() {
  if (!_notifyChar || !_client || !_client->isConnected())
    return false;
  return _notifyChar->writeValue((uint8_t *)JK_CMD_CELL_INFO,
                                 sizeof(JK_CMD_CELL_INFO), false);
}

bool JkBmsBle::connect() {
  if (_client != nullptr) {
    if (_client->isConnected()) {
      _client->disconnect();
      delay(200);
    }
    NimBLEDevice::deleteClient(_client);
    _client = nullptr;
    delay(200);
  }

  _notifyChar = nullptr;
  _rxLen = 0;
  _connected = false;
  _disconnectedFlag = false;

  _client = NimBLEDevice::createClient();
  if (!_client)
    return false;

  _client->setClientCallbacks(&_callbacks, false);
  _client->setConnectionParams(12, 24, 0, 600);

  if (!_client->connect(NimBLEAddress(_mac, 0))) {
    NimBLEDevice::deleteClient(_client);
    _client = nullptr;
    return false;
  }

  NimBLERemoteService *svc = _client->getService(JK_SERVICE_UUID);
  if (!svc) {
    _client->disconnect();
    NimBLEDevice::deleteClient(_client);
    _client = nullptr;
    return false;
  }

  _notifyChar = svc->getCharacteristic(JK_NOTIFY_UUID);
  if (!_notifyChar || !_notifyChar->canNotify()) {
    _client->disconnect();
    NimBLEDevice::deleteClient(_client);
    _client = nullptr;
    return false;
  }

  if (!_notifyChar->subscribe(true, notifyThunk)) {
    _client->disconnect();
    NimBLEDevice::deleteClient(_client);
    _client = nullptr;
    return false;
  }

  delay(300);
  sendActivation();
  _lastKeepaliveMs = millis();
  _lastDataMs = millis();
  return true;
}

void JkBmsBle::loop() {
  unsigned long now = millis();

  if (_disconnectedFlag) {
    _disconnectedFlag = false;
    _connected = false;
  }

  if (!isConnected()) {
    if (_lastConnectAttemptMs == 0 ||
        now - _lastConnectAttemptMs >= _reconnectDelayMs) {
      _lastConnectAttemptMs = now;
      connect();
    }
    return;
  }

  if (_newData && _dataCb) {
    _newData = false;
    JkBmsData snap;
    getSnapshot(snap);
    _dataCb(snap);
  }

  if (now - _lastDataMs >= _keepaliveMs &&
      now - _lastKeepaliveMs >= _keepaliveMs) {
    _lastKeepaliveMs = now;
    if (!sendKeepalive()) {
      _client->disconnect();
      _disconnectedFlag = true;
      return;
    }
  }

  if (_watchdogMs > 0 && _lastDataMs > 0 && now - _lastDataMs > _watchdogMs) {
    if (_client && _client->isConnected())
      _client->disconnect();
    _disconnectedFlag = true;
  }
}

void JkBmsBle::handleNotify(uint8_t *data, size_t length) {
  if (length == 4 && data[0] == 0x41 && data[1] == 0x54)
    return;

  if (_rxLen + length > sizeof(_rxBuf)) {
    _rxLen = 0;
    if (length > sizeof(_rxBuf))
      return;
  }
  memcpy(_rxBuf + _rxLen, data, length);
  _rxLen += length;

  while (_rxLen >= 4) {
    int pos = -1;
    for (uint16_t i = 0; i + 3 < _rxLen; i++) {
      if (_rxBuf[i] == 0x55 && _rxBuf[i + 1] == 0xAA && _rxBuf[i + 2] == 0xEB &&
          _rxBuf[i + 3] == 0x90) {
        pos = i;
        break;
      }
    }
    if (pos < 0) {
      if (_rxLen > 3) {
        memmove(_rxBuf, _rxBuf + _rxLen - 3, 3);
        _rxLen = 3;
      }
      break;
    }
    if (pos > 0) {
      memmove(_rxBuf, _rxBuf + pos, _rxLen - pos);
      _rxLen -= pos;
    }
    if (_rxLen < 5)
      break;

    uint8_t type = _rxBuf[4];
    if (type == 0x01 || type == 0x02 || type == 0x03) {
      if (_rxLen < 300)
        break;
      processFrame(_rxBuf, 300);
      memmove(_rxBuf, _rxBuf + 300, _rxLen - 300);
      _rxLen -= 300;
    } else {
      memmove(_rxBuf, _rxBuf + 4, _rxLen - 4);
      _rxLen -= 4;
    }
  }
}

void JkBmsBle::processFrame(uint8_t *buf, uint16_t len) {
  if (len < 300)
    return;
  if (buf[0] != 0x55 || buf[1] != 0xAA || buf[2] != 0xEB || buf[3] != 0x90)
    return;

  uint8_t sum = 0;
  for (uint16_t i = 0; i < 299; i++)
    sum += buf[i];
  if (sum != buf[299])
    return;

  uint8_t type = buf[4];
  if (type == 0x01)
    parseFrame01(buf, len);
  else if (type == 0x02) {
    parseFrame02(buf, len);
    _lastDataMs = millis();
    _newData = true;
  } else if (type == 0x03)
    parseFrame03(buf, len);
}

void JkBmsBle::parseFrame01(uint8_t *buf, uint16_t len) {
  if (len < 40)
    return;
  portENTER_CRITICAL(&_mux);
  _data.cellUVP = u16le(buf, 6) / 1000.0f;
  _data.balStartV = u16le(buf, 14) / 1000.0f;
  _data.cellOVP = u16le(buf, 18) / 1000.0f;
  _data.balDelta_mV = u16le(buf, 26);
  _data.chargeOCP = u16le(buf, 30) / 100.0f;
  _data.dischargeOCP = u16le(buf, 34) / 100.0f;
  portEXIT_CRITICAL(&_mux);
}

void JkBmsBle::parseFrame02(uint8_t *buf, uint16_t len) {
  if (len < 210)
    return;
  portENTER_CRITICAL(&_mux);
  _data.cellCount = 0;
  _data.minCellV = 9.9f;
  _data.maxCellV = 0.0f;
  memset(_data.cellV, 0, sizeof(_data.cellV));

  for (int c = 0; c < 24; c++) {
    int off = 6 + c * 2;
    uint16_t raw = u16le(buf, off);
    if (raw < 2000 || raw > 5000)
      continue;
    float v = raw / 1000.0f;
    _data.cellV[c] = v;
    if (v < _data.minCellV) {
      _data.minCellV = v;
      _data.minCellIdx = c;
    }
    if (v > _data.maxCellV) {
      _data.maxCellV = v;
      _data.maxCellIdx = c;
    }
    _data.cellCount++;
  }

  _data.avgCellV = u16le(buf, 74) / 1000.0f;
  _data.deltaV_mV = u16le(buf, 76);
  _data.tempMosfet = s16le(buf, 144) / 10.0f;
  _data.packVoltage = u32le(buf, 150) / 1000.0f;
  _data.packCurrent = s32le(buf, 158) / 1000.0f;
  _data.packPower = _data.packVoltage * _data.packCurrent;
  _data.temp1 = s16le(buf, 162) / 10.0f;
  _data.temp2 = s16le(buf, 164) / 10.0f;
  _data.balCurrent = s16le(buf, 170) / 1000.0f;
  _data.balAction = buf[172];
  _data.soc = buf[173];
  _data.remainCap = u32le(buf, 174) / 1000.0f;
  _data.nomCap = u32le(buf, 178) / 1000.0f;
  _data.cycleCount = u32le(buf, 182);
  _data.totalCycleAh = u32le(buf, 186) / 1000.0f;
  _data.uptimeSec = u32le(buf, 194);
  _data.chargeMOS = buf[198] & 0x01;
  _data.dischargeMOS = buf[199] & 0x01;
  _data.balancerOn = (_data.balAction != 0) || (fabsf(_data.balCurrent) > 0.01f);

  uint8_t a = buf[200];
  _data.alarmOV = a & 1;
  _data.alarmUV = a & 2;
  _data.alarmOC = a & 4;
  _data.alarmST = a & 8;
  _data.alarmOT = a & 16;
  _data.alarmUT = a & 32;
  portEXIT_CRITICAL(&_mux);
}

void JkBmsBle::parseFrame03(uint8_t *buf, uint16_t len) {
  if (len < 64)
    return;
  portENTER_CRITICAL(&_mux);
  memset(_data.vendorID, 0, sizeof(_data.vendorID));
  memset(_data.hwVer, 0, sizeof(_data.hwVer));
  memset(_data.swVer, 0, sizeof(_data.swVer));
  memset(_data.serialNo, 0, sizeof(_data.serialNo));
  memcpy(_data.vendorID, buf + 6, 16);
  memcpy(_data.hwVer, buf + 22, 8);
  memcpy(_data.swVer, buf + 30, 8);
  _data.powerOnCount = u32le(buf, 42);
  memcpy(_data.serialNo, buf + 46, 16);
  portEXIT_CRITICAL(&_mux);
}
