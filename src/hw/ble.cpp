#include "hw/ble.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "app/appinfo.h"

namespace ble {
namespace {

// Meshtastic (src/mesh/NimbleBluetooth.cpp do firmware)
const char* MT_SERVICE = "6ba1b218-15a8-461f-9fa8-5dcae273eafd";
const char* MT_TORADIO = "f75c76d2-129e-4dad-a1dd-7866124401e7";
const char* MT_FROMRADIO = "2c55e69e-4993-11ed-b878-0242ac120002";
const char* MT_FROMNUM = "ed9da18c-a800-4f66-a670-aa7547e34453";
// Nordic UART (helpers/esp32/SerialBLEInterface.cpp do MeshCore)
const char* NUS_SERVICE = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
const char* NUS_RX = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
const char* NUS_TX = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";

constexpr size_t FRAME = 512;
struct Frame {
  uint16_t len;
  uint8_t buf[FRAME];
};
constexpr int RX_DEPTH = 4, FROM_DEPTH = 6, TX_DEPTH = 16;
constexpr uint32_t NOTIFY_GAP_MS = 25;

Settings g_settings;
Profile g_profile = MESHTASTIC;
bool g_started = false, g_enabled = false;
volatile bool g_connected = false, g_secure = false;
volatile bool g_evDisc = false, g_evPair = false, g_evConn = false;
volatile uint16_t g_conn = 0xFFFF;
QueueHandle_t g_rx = nullptr, g_from = nullptr;
Frame* g_tx = nullptr;  // fila circular do NUS (só o loop mexe)
int g_txHead = 0, g_txCount = 0;
uint32_t g_lastNotify = 0, g_fromNum = 0;
bool g_fromNumDirty = false;

NimBLEServer* g_server = nullptr;
NimBLECharacteristic* g_fromRadio = nullptr;
NimBLECharacteristic* g_fromNumChr = nullptr;
NimBLECharacteristic* g_nusTx = nullptr;

void startAdvertising() {
  if (g_enabled && !g_connected) NimBLEDevice::getAdvertising()->start();
}

class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* s, ble_gap_conn_desc* d) override {
    g_conn = d->conn_handle;
    g_connected = true;
    g_secure = false;
    g_evPair = true;
    Serial.printf("BLE: ligado %s\n", NimBLEAddress(d->peer_ota_addr).toString().c_str());
    if (!g_enabled) {
      s->disconnect(d->conn_handle);
      return;
    }
    // Pedimos já a cifra: o telemóvel emparelha (PIN) ou usa a chave guardada
    // antes de a app começar a mandar comandos.
    NimBLEDevice::startSecurity(d->conn_handle);
  }
  void onMTUChange(uint16_t mtu, ble_gap_conn_desc*) override { Serial.printf("BLE: MTU %u\n", mtu); }
  void onDisconnect(NimBLEServer* s, ble_gap_conn_desc* d) override {
    g_connected = g_secure = false;
    g_conn = 0xFFFF;
    xQueueReset(g_rx);
    if (g_from) xQueueReset(g_from);
    g_evDisc = true;
    Serial.println("BLE: desligado");
    startAdvertising();
  }
  uint32_t onPassKeyRequest() override { return g_settings.pin; }
  bool onConfirmPIN(uint32_t) override { return true; }
  void onAuthenticationComplete(ble_gap_conn_desc* d) override {
    if (!d->sec_state.encrypted || !d->sec_state.authenticated) {
      // Chave antiga ou emparelhamento sem PIN: esquecer este telemóvel para
      // que a próxima tentativa volte a pedir o PIN em vez de falhar outra vez.
      Serial.printf("BLE: emparelhamento falhou (cifrado %d, autenticado %d)\n", d->sec_state.encrypted,
                    d->sec_state.authenticated);
      NimBLEDevice::deleteBond(NimBLEAddress(d->peer_id_addr));
      NimBLEDevice::getServer()->disconnect(d->conn_handle);
      return;
    }
    g_secure = true;
    g_evConn = true;
    Serial.println("BLE: emparelhado e cifrado");
  }
};

class WriteCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override {
    auto v = c->getValue();
    Frame f;
    f.len = uint16_t(v.length() < FRAME ? v.length() : FRAME);
    memcpy(f.buf, v.data(), f.len);
    if (f.len) xQueueSend(g_rx, &f, 0);
  }
};

class NotifyCb : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic*, ble_gap_conn_desc*, uint16_t v) override {
    Serial.printf("BLE: app %s as notificações\n", v ? "subscreveu" : "cancelou");
  }
};

class FromRadioCb : public NimBLECharacteristicCallbacks {
  void onRead(NimBLECharacteristic* c) override {
    static Frame f;  // a tarefa do NimBLE é só uma
    if (xQueueReceive(g_from, &f, 0) == pdTRUE) c->setValue(f.buf, f.len);
    else c->setValue((const uint8_t*)"", 0);  // vazio = já não há mais
  }
};

ServerCb g_serverCb;
WriteCb g_writeCb;
FromRadioCb g_fromCb;
NotifyCb g_notifyCb;

}  // namespace

Settings& settings() { return g_settings; }

uint32_t newPin() { return 100000 + esp_random() % 900000; }

void loadSettings() {
  Preferences p;
  if (p.begin(MD_NVS_NS, true)) {
    g_settings.enabled = p.getBool("ble_on", false);
    g_settings.pin = p.getUInt("ble_pin", 0);
    p.end();
  }
  if (g_settings.pin < 100000 || g_settings.pin > 999999) {
    g_settings.pin = newPin();
    saveSettings();
  }
}

void saveSettings() {
  Preferences p;
  if (!p.begin(MD_NVS_NS, false)) return;
  p.putBool("ble_on", g_settings.enabled);
  p.putUInt("ble_pin", g_settings.pin);
  p.end();
}

void resetPairing() {
  g_settings.pin = newPin();
  saveSettings();
  if (!g_started) return;
  NimBLEDevice::setSecurityPasskey(g_settings.pin);
  if (g_connected && g_conn != 0xFFFF) g_server->disconnect(g_conn);
  NimBLEDevice::deleteAllBonds();
}

bool begin(const char* deviceName, Profile prof) {
  g_profile = prof;
  g_enabled = true;
  if (g_started) {
    startAdvertising();
    return true;
  }
  g_rx = xQueueCreate(RX_DEPTH, sizeof(Frame));
  if (prof == MESHTASTIC) g_from = xQueueCreate(FROM_DEPTH, sizeof(Frame));
  else g_tx = (Frame*)heap_caps_malloc(sizeof(Frame) * TX_DEPTH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!g_rx || (prof == MESHTASTIC && !g_from) || (prof == NUS && !g_tx)) return false;

  NimBLEDevice::init(deviceName);
  if (prof == NUS) {
    // Endereço próprio para o MeshCore (estático aleatório, sempre o mesmo neste
    // T-Deck). Com o mesmo endereço do M-Powered, o telemóvel reaproveitava a
    // lista de serviços que guardou da app Meshtastic, não encontrava o serviço
    // do MeshCore e a app ficava sem conseguir ligar.
    uint8_t mac[6], a[6];
    esp_efuse_mac_get_default(mac);
    for (int i = 0; i < 5; i++) a[i] = mac[5 - i];
    a[5] = uint8_t((mac[0] ^ 0x2A) | 0xC0);  // 2 bits de topo a 1 = estático aleatório
    if (ble_hs_id_set_rnd(a) == 0) NimBLEDevice::setOwnAddrType(BLE_OWN_ADDR_RANDOM);
  }
  NimBLEDevice::setMTU(517);
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);
  NimBLEDevice::setSecurityAuth(true, true, true);  // bonding, MITM, secure connections
  NimBLEDevice::setSecurityPasskey(g_settings.pin);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);

  g_server = NimBLEDevice::createServer();
  g_server->setCallbacks(&g_serverCb);
  g_server->advertiseOnDisconnect(false);  // decidimos nós (pode estar desligado)
  const uint32_t enc = NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::READ_AUTHEN;
  const uint32_t wenc = NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN;
  NimBLEService* svc;
  if (prof == MESHTASTIC) {
    svc = g_server->createService(MT_SERVICE);
    NimBLECharacteristic* to = svc->createCharacteristic(MT_TORADIO, NIMBLE_PROPERTY::WRITE | wenc);
    to->setCallbacks(&g_writeCb);
    g_fromRadio = svc->createCharacteristic(MT_FROMRADIO, NIMBLE_PROPERTY::READ | enc);
    g_fromRadio->setCallbacks(&g_fromCb);
    g_fromNumChr = svc->createCharacteristic(MT_FROMNUM, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY | enc);
    uint32_t z = 0;
    g_fromNumChr->setValue((uint8_t*)&z, 4);
  } else {
    svc = g_server->createService(NUS_SERVICE);
    // Escrita com e sem resposta, e sem exigir cifra no ATT: uma escrita sem
    // resposta que chegue antes da cifra seria deitada fora sem erro e a app (iPhone)
    // ficava em "timeout". Os frames ficam na fila e o Companion só os trata depois
    // de emparelhado e cifrado (state() == CONNECTED); as respostas só saem cifradas.
    NimBLECharacteristic* rx =
        svc->createCharacteristic(NUS_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    rx->setCallbacks(&g_writeCb);
    g_nusTx = svc->createCharacteristic(NUS_TX, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY | enc);
    g_nusTx->setCallbacks(&g_notifyCb);
  }
  svc->start();
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(prof == MESHTASTIC ? MT_SERVICE : NUS_SERVICE);
  adv->setScanResponse(true);  // o nome vai na resposta (o UUID de 128 bits ocupa quase tudo)
  g_started = true;
  startAdvertising();
  return true;
}

void setEnabled(bool on) {
  g_enabled = on;
  if (!g_started) return;
  if (on) {
    startAdvertising();
  } else {
    NimBLEDevice::getAdvertising()->stop();
    if (g_connected && g_conn != 0xFFFF) g_server->disconnect(g_conn);
  }
}

State state() {
  if (!g_started || !g_enabled) return OFF;
  if (g_connected) return g_secure ? CONNECTED : PAIRING;
  return ADVERTISING;
}

size_t read(uint8_t* out, size_t cap) {
  if (!g_rx) return 0;
  static Frame f;
  if (xQueueReceive(g_rx, &f, 0) != pdTRUE) return 0;
  size_t n = f.len < cap ? f.len : cap;
  memcpy(out, f.buf, n);
  return n;
}

bool fromRadioSpace() { return g_from && g_secure && uxQueueSpacesAvailable(g_from) > 0; }

void pushFromRadio(const uint8_t* buf, size_t len) {
  if (!g_from || len > FRAME) return;
  static Frame f;
  f.len = uint16_t(len);
  memcpy(f.buf, buf, len);
  if (xQueueSend(g_from, &f, 0) == pdTRUE) g_fromNumDirty = true;
}

bool notifyFull() { return !g_tx || g_txCount >= TX_DEPTH - 2; }

bool notify(const uint8_t* buf, size_t len) {
  if (!g_tx || !g_secure || len > FRAME || g_txCount >= TX_DEPTH) return false;
  Frame& f = g_tx[(g_txHead + g_txCount) % TX_DEPTH];
  f.len = uint16_t(len);
  memcpy(f.buf, buf, len);
  g_txCount++;
  return true;
}

void poll() {
  if (!g_started) return;
  const uint32_t now = millis();
  if (!g_secure) {
    g_txCount = 0;
    return;
  }
  if (g_profile == MESHTASTIC) {
    // Avisa a app (FromNum) quando há coisas novas para ler.
    if (g_fromNumDirty && now - g_lastNotify >= NOTIFY_GAP_MS) {
      g_fromNumDirty = false;
      g_lastNotify = now;
      g_fromNum++;
      g_fromNumChr->setValue((uint8_t*)&g_fromNum, 4);
      g_fromNumChr->notify();
    }
  } else if (g_txCount && now - g_lastNotify >= NOTIFY_GAP_MS) {
    const Frame& f = g_tx[g_txHead];
    g_nusTx->setValue(f.buf, f.len);
    g_nusTx->notify();
    g_txHead = (g_txHead + 1) % TX_DEPTH;
    g_txCount--;
    g_lastNotify = now;
  }
}

bool takeDisconnected() {
  bool e = g_evDisc;
  g_evDisc = false;
  return e;
}
bool takePairing() {
  bool e = g_evPair;
  g_evPair = false;
  return e;
}
bool takeConnected() {
  bool e = g_evConn;
  g_evConn = false;
  return e;
}

}  // namespace ble
