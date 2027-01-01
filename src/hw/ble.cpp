#include "hw/ble.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <nvs.h>

#include <stdarg.h>

#include "app/appinfo.h"
#include "hw/blebonds.h"
#include "hw/nvsroom.h"
#include "hw/blerpa.h"

// Partes internas do NimBLE, para reconhecer o telemóvel quando o controlador não consegue.
extern "C" {
#include "nimble/nimble/host/src/ble_hs_priv.h"
int ble_sm_alg_encrypt(const uint8_t* key, const uint8_t* plaintext, uint8_t* enc_data);
}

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
constexpr int RX_DEPTH = 8, FROM_DEPTH = 6, TX_DEPTH = 16;
constexpr uint32_t NOTIFY_GAP_MS = 25;
constexpr uint32_t RENOTIFY_MS = 1000;      // FromNum outra vez se a app não veio buscar
constexpr uint32_t ADV_CHECK_MS = 1000;     // o anúncio tem de estar sempre no ar
constexpr uint32_t PIN_SHOW_MS = 1200;      // um telemóvel emparelhado cifra antes disto
constexpr uint32_t PIN_AGAIN_MS = 2500;     // o PIN fica à vista enquanto se emparelha
constexpr uint32_t SEC_APP_MS = 500;        // MeshCore: a app já fala e ninguém cifrou
constexpr uint32_t SEC_IDLE_MS = 5000;      // idem, sem a app dizer nada
constexpr uint32_t PAIR_TIMEOUT_MS = 90000;  // ligado sem cifrar: libertar para outra tentativa

// Uma app que morre sem fechar a ligação deixava o T-Deck ocupado e invisível.
constexpr uint32_t PROBE_MS = 60000;   // sem ler nem escrever: pergunta-se à app
constexpr uint32_t IDLE_MS = 105000;   // e se não vier buscar a pergunta, liberta-se
constexpr uint32_t BYE_MS = 1000;      // a app despediu-se: tempo para ser ela a desligar

Settings g_settings;
Profile g_profile = MESHTASTIC;
bool g_started = false, g_enabled = false;
volatile bool g_connected = false, g_secure = false;
volatile bool g_evDisc = false, g_evPair = false, g_evConn = false;
volatile uint16_t g_conn = 0xFFFF;
volatile bool g_more = false;
volatile uint32_t g_connMs = 0;
volatile uint32_t g_advCheckMs = 0;
QueueHandle_t g_rx = nullptr, g_from = nullptr;
Frame* g_tx = nullptr;  // fila circular do NUS (só o loop mexe)
int g_txHead = 0, g_txCount = 0;
uint32_t g_lastNotify = 0, g_fromNum = 0;
bool g_fromNumDirty = false;
volatile uint32_t g_appMs = 0;   // última leitura ou escrita da app
volatile uint32_t g_byeMs = 0;   // 0 = a app não se despediu
bool g_probed = false, g_evProbe = false, g_evNotSaved = false;
bool g_borrowed = false;               // há chaves que podem ser da outra app
volatile int g_fails = 0;         // emparelhamentos falhados seguidos
volatile uint32_t g_holdMs = 0, g_holdFrom = 0;  // sem anunciar durante este tempo
volatile uint32_t g_writeMs = 0;  // primeira escrita da app nesta ligação
volatile bool g_wrongPin = false;
bool g_secAsked = false;
uint32_t g_pinMs = 0;
volatile bool g_badKey = false, g_firstWrite = false;
ble_addr_t g_badPeer;
bool g_evBadKey = false;
volatile uint32_t g_checkMs = 0;  // quando confirmar que as chaves ficaram na NVS

// Registo: porta série e, pelo loop, o cartão (os callbacks não lhe podem tocar).
struct LogLine {
  char t[100];
};
QueueHandle_t g_log = nullptr;
void blog(const char* fmt, ...) {
  LogLine l;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(l.t, sizeof(l.t), fmt, ap);
  va_end(ap);
  Serial.printf("BLE: %s\n", l.t);
  if (g_log) xQueueSend(g_log, &l, 0);
}

int storedBonds() {
  int n = 0;
  ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &n);
  return n;
}

// O telemóvel volta com outro endereço. Quem o reconhece é o controlador, com a
// chave de identidade que o NimBLE lhe passa ao emparelhar; mas se a gravação na
// NVS falhar o NimBLE desiste antes de a passar, e a partir daí a cifra falhava
// sempre até se eliminar o aparelho no telemóvel. Aqui faz-se a mesma conta com
// as chaves guardadas e diz-se ao NimBLE quem é. Antes de o telemóvel cifrar.
void identifyPeer(uint16_t handle) {
  ble_gap_conn_desc d;
  if (ble_gap_conn_find(handle, &d) != 0) return;
  const char* who = "endereco fixo";
  if (d.peer_id_addr.type != d.peer_ota_addr.type || memcmp(d.peer_id_addr.val, d.peer_ota_addr.val, 6)) {
    who = "reconhecido pelo controlador";
  } else if (blerpa::isRpa(d.peer_ota_addr.type, d.peer_ota_addr.val)) {
    who = "desconhecido";
    for (int i = 0; i < CONFIG_BT_NIMBLE_MAX_BONDS; i++) {
      ble_store_key_sec key;
      ble_store_value_sec v;
      memset(&key, 0, sizeof(key));  // endereço a zeros = qualquer um
      key.idx = uint8_t(i);
      if (ble_store_read_peer_sec(&key, &v) != 0) break;
      if (!v.irk_present || !blerpa::matches(d.peer_ota_addr.val, v.irk, ble_sm_alg_encrypt)) continue;
      ble_hs_lock();
      ble_hs_conn* c = ble_hs_conn_find(handle);
      if (c) {
        c->bhc_peer_rpa_addr = d.peer_ota_addr;
        c->bhc_peer_addr = v.peer_addr;
        c->bhc_peer_addr.type = v.peer_addr.type == BLE_ADDR_PUBLIC ? BLE_ADDR_PUBLIC_ID : BLE_ADDR_RANDOM_ID;
      }
      ble_hs_unlock();
      who = "reconhecido pelo T-Deck";
      break;
    }
  }
  blog("ligado ..%02x%02x tipo %u, %s, %d emparelhados", d.peer_ota_addr.val[1], d.peer_ota_addr.val[0],
       d.peer_ota_addr.type, who, storedBonds());
}

// Corre antes dos callbacks do servidor.
int onGap(ble_gap_event* e, void*) {
  switch (e->type) {
    case BLE_GAP_EVENT_CONNECT:
      if (e->connect.status == 0) identifyPeer(e->connect.conn_handle);
      else blog("ligacao falhou, erro %d", e->connect.status);
      break;
    case BLE_GAP_EVENT_DISCONNECT:
      blog("desligado, motivo 0x%x", unsigned(e->disconnect.reason));
      // MIC errado antes de cifrar: o telemóvel e o T-Deck têm chaves diferentes.
      if (!g_secure && e->disconnect.reason == BLE_HS_HCI_ERR(BLE_ERR_CONN_TERM_MIC)) {
        g_badPeer = e->disconnect.conn.peer_id_addr;
        g_badKey = true;
      }
      break;
    case BLE_GAP_EVENT_ENC_CHANGE: {
      const int st = e->enc_change.status;
      blog("cifra, estado 0x%x", unsigned(st));
      if (st == BLE_HS_SM_US_ERR(BLE_SM_ERR_CONFIRM_MISMATCH)) g_wrongPin = true;
      // Um telemóvel que recusa (0x508) volta a ligar logo a seguir e fica nisto
      // sem parar. Cada falha faz esperar mais antes de o T-Deck se anunciar.
      if (st && st != BLE_HS_ENOTCONN) g_fails = g_fails + 1;
      break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: blog("o telemovel emparelha de novo"); break;
    default: break;
  }
  return 0;
}

NimBLEServer* g_server = nullptr;
NimBLECharacteristic* g_fromRadio = nullptr;
NimBLECharacteristic* g_fromNumChr = nullptr;
NimBLECharacteristic* g_nusTx = nullptr;

void startAdvertising() {
  if (g_enabled && !g_connected) NimBLEDevice::getAdvertising()->start();
}

void resetQueues() {
  xQueueReset(g_rx);
  if (g_from) xQueueReset(g_from);
  g_more = false;
}

class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* s, ble_gap_conn_desc* d) override {
    resetQueues();
    g_conn = d->conn_handle;
    g_connMs = millis();
    g_secure = false;
    g_connected = true;
    g_secAsked = false;
    g_writeMs = 0;
    g_pinMs = 0;
    g_appMs = millis();
    g_byeMs = 0;
    g_firstWrite = true;
    if (!g_enabled) {
      s->disconnect(d->conn_handle);
      return;
    }
    // Não se pede a cifra ao ligar: um telemóvel emparelhado cifra sozinho, e num
    // que ligou em segundo plano o iPhone recusa o pedido sem perguntar o PIN. Na
    // Meshtastic o telemóvel começa ao ler o que é protegido; no MeshCore pede-se
    // quando a app subscreve (o NimBLE) ou começa a falar (ver poll).
  }
  void onMTUChange(uint16_t mtu, ble_gap_conn_desc*) override { blog("MTU %u", mtu); }
  void onDisconnect(NimBLEServer* s, ble_gap_conn_desc* d) override {
    g_connected = g_secure = false;
    g_conn = 0xFFFF;
    resetQueues();
    g_evDisc = true;
    const int n = g_fails;
    g_holdMs = n < 3 ? 0 : n < 5 ? 5000 : n < 8 ? 15000 : 30000;
    g_holdFrom = millis();
    g_advCheckMs = 0;  // o anúncio volta no poll(), já fora deste callback
  }
  uint32_t onPassKeyRequest() override { return g_settings.pin; }
  bool onConfirmPIN(uint32_t) override { return true; }
  void onAuthenticationComplete(ble_gap_conn_desc* d) override {
    if (!d->sec_state.encrypted || !d->sec_state.authenticated) {
      // NUNCA apagar aqui a chave do telemóvel. Isto também é chamado quando a
      // ligação cai a meio da cifra (fechar a app, sair do alcance): apagá-la
      // deixava o telemóvel com uma chave que já não servia, e só eliminando o
      // aparelho na lista dele é que voltava a ligar. Se o telemóvel emparelhar
      // de novo, o NimBLE troca a chave antiga pela nova sozinho.
      blog("sem cifra (cifrado %d, autenticado %d)", d->sec_state.encrypted, d->sec_state.authenticated);
      if (g_profile == NUS || d->sec_state.encrypted) NimBLEDevice::getServer()->disconnect(d->conn_handle);
      return;
    }
    g_secure = true;
    g_fails = 0;
    g_evConn = true;
    g_appMs = millis();
    g_checkMs = millis() | 1;
    blog("emparelhado e cifrado");
  }
};

class WriteCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override {
    auto v = c->getValue();
    static Frame f;  // a tarefa do NimBLE é só uma, e tem pouca pilha
    f.len = uint16_t(v.length() < FRAME ? v.length() : FRAME);
    memcpy(f.buf, v.data(), f.len);
    if (!f.len) return;
    g_appMs = millis();
    g_byeMs = 0;  // voltou a falar na mesma ligação
    if (g_firstWrite) {
      g_firstWrite = false;
      g_writeMs = millis() | 1;
      blog("a app comecou a falar (0x%02x, %u bytes)", f.buf[0], unsigned(f.len));
    }
    g_more = true;  // a resposta ainda vai ser preparada pelo loop
    if (xQueueSend(g_rx, &f, 0) != pdTRUE) blog("fila de entrada cheia");
  }
};

class NotifyCb : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic*, ble_gap_conn_desc*, uint16_t v) override {
    blog("app %s as notificacoes", v ? "subscreveu" : "cancelou");
  }
};

class FromRadioCb : public NimBLECharacteristicCallbacks {
  void onRead(NimBLECharacteristic* c) override {
    static Frame f;  // a tarefa do NimBLE é só uma
    g_appMs = millis();
    // Uma leitura vazia a meio da configuração faz algumas apps desistir.
    bool got = xQueueReceive(g_from, &f, 0) == pdTRUE;
    for (int i = 0; !got && g_more && g_connected && i < 60; i++) got = xQueueReceive(g_from, &f, pdMS_TO_TICKS(5)) == pdTRUE;
    if (got) c->setValue(f.buf, f.len);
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
  g_log = xQueueCreate(24, sizeof(LogLine));
  g_rx = xQueueCreate(RX_DEPTH, sizeof(Frame));
  if (prof == MESHTASTIC) g_from = xQueueCreate(FROM_DEPTH, sizeof(Frame));
  else g_tx = (Frame*)heap_caps_malloc(sizeof(Frame) * TX_DEPTH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!g_rx || (prof == MESHTASTIC && !g_from) || (prof == NUS && !g_tx)) return false;

  if (!blebonds::select(prof == MESHTASTIC ? 1 : 2)) blog("erro ao trocar os emparelhamentos");
  g_borrowed = blebonds::borrowed(prof == MESHTASTIC ? 1 : 2);
  uint32_t nvFree, nvTotal;  // cheia, as chaves só duravam até reiniciar
  nvsroom::usable(nvFree, nvTotal);
  blog("arranque, NVS %u de %u livres, RAM interna %u livres, maior bloco %u", unsigned(nvFree), unsigned(nvTotal),
       unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
       unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
  char ln[90] = "";
  nvsroom::each([&](const char* ns, uint32_t n) {  // quem ocupa o quê, umas linhas
    if (strlen(ln) > 64) { blog("NVS:%s", ln); ln[0] = 0; }
    const size_t l = strlen(ln);
    snprintf(ln + l, sizeof(ln) - l, " %s=%u", ns, unsigned(n));
  });
  if (ln[0]) blog("NVS:%s", ln);
  NimBLEDevice::init(deviceName);
  NimBLEDevice::setCustomGapHandler(onGap);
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
  g_fails = 0;  // desligar e ligar recomeça
  g_holdMs = 0;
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

void setMore(bool more) { g_more = more; }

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
  if (!g_connected && g_enabled && now - g_holdFrom >= g_holdMs && (!g_advCheckMs || now - g_advCheckMs >= ADV_CHECK_MS)) {
    g_advCheckMs = now | 1;
    if (!NimBLEDevice::getAdvertising()->isAdvertising()) startAdvertising();
  }
  if (g_connected && !g_secure && g_conn != 0xFFFF) {
    const int32_t up = int32_t(now - g_connMs);
    if (g_profile == NUS && !g_secAsked && ((g_writeMs && int32_t(now - g_writeMs) > int32_t(SEC_APP_MS)) || up > int32_t(SEC_IDLE_MS))) {
      g_secAsked = true;
      NimBLEDevice::startSecurity(g_conn);  // se já estiver a meio, não faz nada
    }
    if (up > int32_t(PIN_SHOW_MS) && (!g_pinMs || now - g_pinMs > PIN_AGAIN_MS)) {
      g_pinMs = now | 1;
      if (g_fails < 3) g_evPair = true;
    }
  }
  if (g_fails == 3) {
    g_fails = 4;
    g_evBadKey = true;  // três seguidas: só eliminando no telemóvel
    blog("tres falhas seguidas, a espacar o anuncio");
  }
  if (g_badKey) {
    g_badKey = false;
    g_evBadKey = true;
    // Só se apaga uma chave que também está na outra app (foi copiada, não é
    // desta). As restantes nunca: ver onAuthenticationComplete.
    if (g_borrowed) NimBLEDevice::deleteBond(NimBLEAddress(g_badPeer));
    blog("chave diferente da do telemovel%s", g_borrowed ? ", esquecida" : "");
  }
  if (g_connected && !g_secure && int32_t(now - g_connMs) > int32_t(PAIR_TIMEOUT_MS)) {
    g_connMs = now;
    blog("ligado sem cifra, a libertar");
    g_server->disconnect(g_conn);
  }
  if (g_connected && g_byeMs && now - g_byeMs >= BYE_MS) {
    g_byeMs = 0;
    blog("a app despediu-se, a libertar");
    g_server->disconnect(g_conn);
  }
  if (!g_secure) {
    g_txCount = 0;
    return;
  }
  if (g_checkMs && now - g_checkMs >= 2000) {
    g_checkMs = 0;
    const int ram = storedBonds(), nvs = blebonds::saved();
    blog("chaves: %d em uso, %d gravadas", ram, nvs);
    if (nvs < ram) g_evNotSaved = true;
  }
  if (g_profile == MESHTASTIC) {
    const int32_t idle = int32_t(now - g_appMs);  // a outra tarefa pode ter acabado de o mudar
    if (idle < int32_t(PROBE_MS)) g_probed = false;
    else if (!g_probed) g_probed = g_evProbe = true;
    if (idle > int32_t(IDLE_MS)) {
      g_appMs = now;
      blog("a app nao responde, a libertar");
      g_server->disconnect(g_conn);
    }
    // Avisa a app (FromNum) quando há coisas novas para ler.
    // Um aviso pode perder-se: repete-se enquanto houver coisas por ler.
    if (now - g_lastNotify >= RENOTIFY_MS && uxQueueMessagesWaiting(g_from)) g_fromNumDirty = true;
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

void bye() { g_byeMs = millis() | 1; }

bool takeLog(char* out, size_t cap) {
  LogLine l;
  if (!g_log || xQueueReceive(g_log, &l, 0) != pdTRUE) return false;
  snprintf(out, cap, "%s", l.t);
  return true;
}
bool takeProbe() {
  bool e = g_evProbe;
  g_evProbe = false;
  return e;
}
void note(const char* text) { blog("%s", text); }
bool takeWrongPin() {
  bool e = g_wrongPin;
  g_wrongPin = false;
  return e;
}
bool takeBadKey() {
  bool e = g_evBadKey;
  g_evBadKey = false;
  return e;
}
bool takeNotSaved() {
  bool e = g_evNotSaved;
  g_evNotSaved = false;
  return e;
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
