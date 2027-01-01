// FieldDeck MeshCore — nó MeshCore standalone para o LILYGO T-Deck Plus.
//
// O mesmo hardware, a mesma interface e o mesmo cartão SD do FieldDeck
// Meshtastic, mas com o protocolo MeshCore (biblioteca oficial em
// lib/MeshCore): identidade Ed25519, contactos por advert, mensagens diretas
// com caminho aprendido e ACK, canais, repetidores e room servers.
// Definições em NVS "fd-meshcore"; contactos e registos em /fielddeck/meshcore.
#include "app/etsi.h"
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <sys/time.h>
#include <time.h>

#include <helpers/StaticPoolPacketManager.h>

#include "app/appinfo.h"
#include "app/nvspack.h"
#include "app/psram.h"
#include "app/platform.h"
#include "app/tz.h"
#include "board.h"
#include "hw/ble.h"
#include "hw/tilenet.h"
#include "hw/clock.h"
#include "hw/sdpersist.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/power.h"
#include "hw/sound.h"
#include "hw/airguard.h"
#include "hw/radio.h"
#include "hw/rxpump.h"
#include "app/spectrum.h"
#include "hw/storage.h"
#include "hw/touch.h"
#include "mc/mc_companion.h"
#include "mc/mc_config.h"
#include "mc/mc_node.h"
#include "mc/ui_mc.h"

// Textos do arranque e avisos no idioma das definições.
#define TR(pt, en) (mc::config().lang ? (en) : (pt))

// A recepção + criptografia + interface encadeiam várias estruturas na pilha.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static LoRaRadio g_radio;
static uint32_t g_loopMax = 0, g_loopMaxPrev = 0;  // ms, minuto atual e anterior
static mc::Node* g_node;

// ── relógio ─────────────────────────────────────────────────────────────────
// Hora do GPS (gps.cpp acerta o relógio do sistema). Antes disso: a hora da
// compilação, ou a mais recente que ouvimos num advert (o relógio dos outros).
static uint32_t buildEpoch() {
  static const char* months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char m[4] = {__DATE__[0], __DATE__[1], __DATE__[2], 0};
  struct tm t = {};
  t.tm_mon = int((strstr(months, m) - months) / 3);
  t.tm_mday = atoi(__DATE__ + 4);
  t.tm_year = atoi(__DATE__ + 7) - 1900;
  t.tm_hour = atoi(__TIME__);
  t.tm_min = atoi(__TIME__ + 3);
  return uint32_t(mktime(&t));
}

static void setSystemTime(uint32_t e) {
  struct timeval tv = {time_t(e), 0};
  settimeofday(&tv, nullptr);
}

static bool clockValid() { return time(nullptr) > 1700000000; }

uint32_t platform::millis32() { return millis(); }
uint32_t platform::epoch() { return clockValid() ? uint32_t(time(nullptr)) : 0; }
uint32_t platform::random32() { return esp_random(); }
int16_t platform::tzOffsetMin() {
  const mc::Config& c = mc::config();
  return tz::offsetMin(c.tzMin, c.euDst, epoch());
}

struct McClock : mesh::MillisecondClock {
  unsigned long getMillis() override { return millis(); }
};
struct McRtc : mesh::RTCClock {
  uint32_t getCurrentTime() override {
    if (!clockValid()) setSystemTime(buildEpoch());
    return uint32_t(time(nullptr));
  }
  void setCurrentTime(uint32_t t) override {  // só a app do telemóvel (CMD_SET_DEVICE_TIME)
    setSystemTime(t);
    clk::markTrusted();
  }
};
struct McRng : mesh::RNG {
  void random(uint8_t* dest, size_t sz) override { esp_fill_random(dest, sz); }
};

// ── rádio para o Dispatcher do MeshCore ─────────────────────────────────────
// transmit() bloqueia até o pacote sair, por isso o envio "acaba" logo.
struct McRadio : mesh::Radio {
  float snr = 0;
  int16_t rssi = 0;
  int recvRaw(uint8_t* bytes, int sz) override {
    size_t len = size_t(sz);
    if (!g_radio.receive(bytes, len, snr, rssi, 2)) return 0;
    return int(len);
  }
  uint32_t getEstAirtimeFor(int len) override { return g_radio.airtimeMs(size_t(len)); }
  float packetScore(float s, int len) override {
    static const float threshold[] = {-7.5f, -10, -12.5f, -15, -17.5f, -20};  // SF7 … SF12
    const int sf = mc::config().sf;
    if (sf < 7 || sf > 12 || s < threshold[sf - 7]) return 0;
    float v = (s - threshold[sf - 7]) / 10.0f * (1 - len / 256.0f);
    return v < 0 ? 0 : v > 1 ? 1 : v;
  }
  bool startSendRaw(const uint8_t* bytes, int len) override { return g_radio.transmit(bytes, size_t(len)); }
  bool isSendComplete() override { return true; }
  void onSendFinished() override {}
  bool isInRecvMode() const override { return true; }
  // Sem duty cycle para o maior pacote, o MeshCore espera como se o canal estivesse ocupado.
  bool isReceiving() override { return g_radio.channelBusy() || !g_radio.txAllowed(255); }
  float getLastRSSI() const override { return rssi; }
  float getLastSNR() const override { return snr; }
};

static McRadio g_mcRadio;
static McClock g_clock;
static McRtc g_rtc;
static McRng g_rng;
static StaticPoolPacketManager* g_mgr;
static SimpleMeshTables* g_tables;

static LoRaParams loraParams() {
  const mc::Config& c = mc::config();
  LoRaParams p;
  p.freqMHz = c.freqMHz;
  p.bwKHz = c.bwKHz;
  p.sf = c.sf;
  p.cr = c.cr;
  p.syncWord = 0x12;  // RADIOLIB_SX126X_SYNC_WORD_PRIVATE, como o MeshCore
  p.preamble = 16;
  int8_t pw = c.txPower > 22 ? 22 : c.txPower;
  const int8_t legal = etsi::powerLimitDbm(c.freqMHz, c.bwKHz);  // ETSI na Europa
  p.powerDbm = pw > legal ? legal : pw;
  p.boostedGain = c.boostedGain;
  return p;
}

// ── cartão SD ───────────────────────────────────────────────────────────────
static constexpr const char* CONTACTS_FILE = MD_SD_DIR "/contacts.bin";
static uint8_t* g_contactsBuf;
static constexpr size_t CONTACTS_CAP = 6 + size_t(MAX_CONTACTS) * 160;

static void saveContacts() {
  if (!storage::ok() || !g_contactsBuf) return;
  size_t n = g_node->exportContacts(g_contactsBuf, CONTACTS_CAP);
  if (n && storage::writeFile(CONTACTS_FILE, g_contactsBuf, n)) g_node->clearContactsDirty();
}

static int loadContacts() {
  if (!storage::ok() || !g_contactsBuf) return -1;
  size_t n = storage::readFile(CONTACTS_FILE, g_contactsBuf, CONTACTS_CAP);
  return n ? g_node->importContacts(g_contactsBuf, n) : 0;
}

static void csvText(const char* in, char* out, size_t cap) {
  size_t o = 0;
  out[o++] = '"';
  for (; *in && o + 3 < cap; in++) {
    if (*in == '"') out[o++] = '"';
    out[o++] = *in == '\n' ? ' ' : *in;
  }
  out[o++] = '"';
  out[o] = 0;
}

// Mensagens novas (recebidas e enviadas) para messages.csv.
static void logMessages() {
  static uint32_t lastId = 0;
  if (!mc::config().sdLog || !storage::ok()) return;
  for (size_t i = 0; i < g_node->messageCount(); i++) {
    const mc::Message& m = g_node->messageAt(i);
    if (m.id <= lastId) continue;
    lastId = m.id;
    char conv[48], who[48], text[MAX_TEXT_LEN * 2 + 4], line[MAX_TEXT_LEN * 2 + 160];
    if (m.conv.kind == mc::CONV_CHANNEL) snprintf(conv, sizeof(conv), "#%s", g_node->channelName(int(m.conv.key)));
    else snprintf(conv, sizeof(conv), "%s%s", m.conv.kind == mc::CONV_ROOM ? "room:" : "", g_node->contactName(m.conv.key));
    csvText(m.mine ? g_node->name() : (m.authorName[0] ? m.authorName : "?"), who, sizeof(who));
    csvText(m.text, text, sizeof(text));
    char convQ[64];
    csvText(conv, convQ, sizeof(convQ));
    snprintf(line, sizeof(line), "%lu,%s,%s,%s,%.1f,%d,%s", (unsigned long)m.epoch, m.mine ? "tx" : "rx", convQ, who, m.snr,
             m.hops, text);
    storage::appendLine(MD_SD_DIR "/messages.csv", "epoch,dir,conv,from,snr,hops,text", line);
  }
}

// ── acções da interface ─────────────────────────────────────────────────────
static void applyConfig() {
  if (!mc::save()) ui::toast(TR("Erro a guardar: mem\xC3\xB3ria de defini\xC3\xA7\xC3\xB5" "es cheia", "Save error: settings memory full"));
  g_node->applyConfig();
  gps::setEnabled(mc::config().gpsEnabled);
  if (!g_radio.reconfigure(loraParams())) ui::toast(TR("Erro ao configurar o LoRa", "LoRa setup error"));
}

// ── persistência: mensagens e o que ouvimos de cada contacto ───────────────
static constexpr const char* MSGS_FILE = MD_SD_DIR "/messages.bin";
static constexpr const char* EXTRAS_FILE = MD_SD_DIR "/heard.bin";
static persist::Pending g_pendMsgs, g_pendExtras;
static uint32_t g_msgsSavedVer = 0, g_msgsSeenVer = 0, g_msgsChangedMs = 0;
static uint32_t g_extrasSavedVer = 0, g_extrasSavedMs = 0;

static uint32_t saveEpoch(const persist::Pending& p) {
  if (uint32_t e = clk::trustedEpoch()) return e;
  return p.active() ? p.savedEpoch + (millis() - p.loadMs) / 1000 : 0;
}

static void saveMessages() {
  if (!storage::ok()) return;
  sdpersist::save(MSGS_FILE, [](persist::Sink& s) { return g_node->saveMessages(s, millis(), saveEpoch(g_pendMsgs)); });
  g_msgsSavedVer = g_msgsSeenVer = g_node->messagesVersion();
}

static void saveExtras() {
  if (!storage::ok()) return;
  sdpersist::save(EXTRAS_FILE, [](persist::Sink& s) { return g_node->saveExtras(s, millis(), saveEpoch(g_pendExtras)); });
  g_extrasSavedVer = g_node->extrasVersion();
  g_extrasSavedMs = millis();
}

static void loadState(int& msgs, int& extras) {
  const uint32_t e = clk::trustedEpoch();
  msgs = sdpersist::load(MSGS_FILE, [e](persist::Source& s) { return g_node->loadMessages(s, millis(), e, &g_pendMsgs); });
  extras = sdpersist::load(EXTRAS_FILE, [e](persist::Source& s) { return g_node->loadExtras(s, millis(), e, &g_pendExtras); });
  g_msgsSavedVer = g_msgsSeenVer = g_node->messagesVersion();
  g_extrasSavedVer = g_node->extrasVersion();
  g_extrasSavedMs = millis();
}

static void persistLoop() {
  const uint32_t now = millis();
  clk::poll();
  if (const uint32_t e = clk::trustedEpoch()) {
    if (g_pendMsgs.active()) {
      g_node->ageLoadedMessages(g_pendMsgs.loadMs, g_pendMsgs.missingMs(e, now));
      g_pendMsgs = persist::Pending();
    }
    if (g_pendExtras.active()) {
      g_node->ageLoadedExtras(g_pendExtras.loadMs, g_pendExtras.missingMs(e, now));
      g_pendExtras = persist::Pending();
    }
  }
  if (!storage::ok()) return;
  if (g_node->messagesVersion() != g_msgsSeenVer) {
    g_msgsSeenVer = g_node->messagesVersion();
    g_msgsChangedMs = now;
  }
  if (g_node->messagesVersion() != g_msgsSavedVer && now - g_msgsChangedMs > 20000) saveMessages();
  if (g_node->extrasVersion() != g_extrasSavedVer && now - g_extrasSavedMs > 300000) saveExtras();
}

static void reboot() {
  saveMessages();
  saveExtras();
  saveContacts();
  storage::flush();
  delay(100);
  ESP.restart();
}

// O Launcher (bmorcelli) fica noutra partição de app: basta mudar a de arranque.
static bool rebootToLauncher() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* target =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
  if (!target) target = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_TEST, nullptr);
  if (!target || target == running) return false;
  if (esp_ota_set_boot_partition(target) != ESP_OK) return false;
  reboot();
  return true;
}

// ── espectro: enquanto varre, a rede não ouve nem emite (fica na fila) ──────
static spec::Spectrum& spectrum() {  // 13 KB, na PSRAM
  static spec::Spectrum& s = psram::cold<spec::Spectrum>();
  return s;
}
static float measureRssi(float mhz) { return g_radio.rssiAt(mhz); }
static bool scanSet(bool on) {
  if (on && g_radio.scanBegin(spectrum().span().bwKHz)) return true;
  if (g_radio.scanning() && !g_radio.reconfigure(loraParams()))
    ui::toast(TR("Erro ao configurar o LoRa", "LoRa setup error"));
  return false;
}

static bool radioOk() { return g_radio.ok(); }
static bool dutyHeld() { return g_radio.dutyHeld(); }
static bool sdOk() { return storage::ok(); }

// ── consola série (USB, 115200) ─────────────────────────────────────────────
static void printInfo() {
  const mc::Config& c = mc::config();
  const uint8_t* k = g_node->self_id.pub_key;
  Serial.printf("%s  key %02x%02x%02x%02x…  %.3f MHz SF%u BW%.1f CR4/%u  %d dBm\n", g_node->name(), k[0], k[1], k[2], k[3],
                c.freqMHz, c.sf, c.bwKHz, c.cr, c.txPower);
  for (int i = 0; i < mc::CHANNELS; i++)
    if (c.channel[i].enabled) Serial.printf("  canal %d: %s\n", i, c.channel[i].name);
  const GpsState& g = gps::state();
  Serial.printf("contactos %d  GPS %s fix=%d sats=%u  bat %.2fV  SD %s  LoRa %s rx=%u crc=%u\n", g_node->contactCount(),
                g.present ? "ok" : "sem dados", g.fix, g.sats, power::voltage(), storage::ok() ? "ok" : "-",
                g_radio.ok() ? "ok" : "ERRO", unsigned(g_radio.rxCount()), unsigned(g_radio.crcErrors()));
}

static bool parseKey(const char* hex, uint32_t& key) {
  uint8_t b[4];
  for (int i = 0; i < 4; i++) {
    unsigned v;
    if (sscanf(hex + i * 2, "%2x", &v) != 1) return false;
    b[i] = uint8_t(v);
  }
  memcpy(&key, b, 4);
  return true;
}

static bool touchEnabled() { return touch::ok() && touch::enabled(); }

static void runCommand(char* line) {
  char* arg = strchr(line, ' ');
  if (arg) *arg++ = 0;
  else arg = line + strlen(line);
  if (!strcmp(line, "info")) {
    printInfo();
  } else if (!strcmp(line, "touch")) {  // para acertar a orientação do ecrã tátil
    int16_t rx, ry;
    if (!touch::rawDebug(rx, ry)) Serial.println("ecr\xC3\xA3 t\xC3\xA1til n\xC3\xA3o encontrado");
    else Serial.printf("\xC3\xBAltimo toque em bruto x=%d y=%d \xE2\x86\x92 ecr\xC3\xA3 x=%d y=%d\n", rx, ry, ry, 239 - rx);
  } else if (!strcmp(line, "beep")) {
    sound::play(sound::TONE_DM);
  } else if (!strcmp(line, "contacts")) {
    ContactInfo c;
    for (int i = 0; i < g_node->contactCount(); i++) {
      if (!g_node->contactAt(i, c)) continue;
      Serial.printf("%02x%02x%02x%02x type %u %-24s path %s%d\n", c.id.pub_key[0], c.id.pub_key[1], c.id.pub_key[2],
                    c.id.pub_key[3], c.type, c.name, c.out_path_len == OUT_PATH_UNKNOWN ? "flood " : "",
                    c.out_path_len == OUT_PATH_UNKNOWN ? 0 : (c.out_path_len & 63));
    }
  } else if (!strcmp(line, "send")) {  // send [canal] texto
    int ch = 0;
    if (arg[0] >= '0' && arg[0] <= '7' && arg[1] == ' ') { ch = arg[0] - '0'; arg += 2; }
    Serial.println(g_node->sendChannel(ch, arg) ? "enviada" : "erro");
  } else if (!strcmp(line, "dm")) {  // dm a1b2c3d4 texto
    char* text = strchr(arg, ' ');
    uint32_t key;
    if (!text || !parseKey(arg, key)) { Serial.println("uso: dm <8 hex da chave> texto"); return; }
    Serial.println(g_node->sendDm(key, text + 1) ? "enviada" : "contacto desconhecido");
  } else if (!strcmp(line, "advert")) {
    Serial.println(g_node->advertise(true) ? "advert enviado" : "erro");
  } else if (!strcmp(line, "save")) {
    saveMessages();
    saveExtras();
    saveContacts();
    Serial.printf("guardados %u mensagens e %d contactos (hora %s)\n", unsigned(g_node->messageCount()),
                  g_node->contactCount(), clk::trusted() ? "de confian\xC3\xA7" "a" : "desconhecida");
  } else if (!strcmp(line, "reboot")) {
    reboot();
  } else if (!strcmp(line, "launcher")) {
    if (!rebootToLauncher()) Serial.println("Launcher n\xC3\xA3o encontrado");
  } else {
    Serial.println("comandos: info | contacts | send [canal] texto | dm <hex> texto | advert | save | touch | beep | reboot | launcher");
  }
}

static void serialConsole() {
  static char line[300];
  static size_t n = 0;
  while (Serial.available()) {
    char c = char(Serial.read());
    if (c == '\n' || c == '\r') {
      if (n) {
        line[n] = 0;
        runCommand(line);
        n = 0;
      }
    } else if (n < sizeof(line) - 1) {
      line[n++] = c;
    }
  }
}

template <typename T, typename... A>
static T* psramNew(A&&... args) {
  void* p = heap_caps_malloc(sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = malloc(sizeof(T));
  return new (p) T(static_cast<A&&>(args)...);
}

// ── app MeshCore no telemóvel (Companion por Bluetooth) ────────────────────
struct BleLink : mc::FrameLink {
  bool connected() const override { return ble::state() == ble::CONNECTED; }
  bool writeBusy() const override { return ble::notifyFull(); }
  bool writeFrame(const uint8_t* buf, size_t len) override { return ble::notify(buf, len); }
  size_t readFrame(uint8_t* dest) override {
    const size_t n = ble::read(dest, mc::FRAME_MAX);
    if (n) Serial.printf("BLE: comando %u (%u bytes)\n", dest[0], unsigned(n));
    return n;
  }
};
static BleLink g_bleLink;
static mc::Companion* g_companion;

static uint16_t batteryMv() { return uint16_t(power::voltage() * 1000); }
static void storageKb(uint32_t& used, uint32_t& total) {
  used = 0;
  total = 0;
  if (!storage::ok()) return;
  total = uint32_t(storage::totalBytes() / 1024);
  used = uint32_t(storage::usedBytesCached() / 1024);
}
static uint32_t blePin() { return ble::settings().pin; }
static uint8_t bleState() { return uint8_t(ble::state()); }
static const char* appName() { return g_companion ? g_companion->appName() : ""; }

// Como o firmware oficial: a app procura nomes "MeshCore-…".
static void bleName(char* out, size_t cap) { snprintf(out, cap, "MeshCore-%s", g_node->name()); }

static void setBle(bool on) {
  ble::settings().enabled = on;
  ble::saveSettings();
  if (on) {
    char name[48];
    bleName(name, sizeof(name));
    if (!ble::begin(name, ble::NUS)) ui::toast(TR("Bluetooth: erro ao iniciar", "Bluetooth: start error"));
  } else {
    ble::setEnabled(false);
  }
}
static void newBlePin() { ble::resetPairing(); }

static void bleLoop() {
  if (ble::state() == ble::OFF) return;
  g_companion->loop();
  if (ble::takePairing()) {
    char t[48];
    snprintf(t, sizeof(t), "Bluetooth: PIN %06u", unsigned(ble::settings().pin));
    ui::toast(t);
  }
  if (ble::takeConnected()) ui::toast(TR("App ligada por Bluetooth", "App connected over Bluetooth"));
  ble::takeDisconnected();
  {
    char l[100];
    bool any = false;
    while (ble::takeLog(l, sizeof(l))) {
      if (!mc::config().sdLog) continue;
      char line[160];
      const int n = snprintf(line, sizeof(line), "%u,%u,", unsigned(time(nullptr)), unsigned(millis()));
      csvText(l, line + n, sizeof(line) - n);
      storage::appendLine(MD_SD_DIR "/bluetooth.csv", "epoch,uptime_ms,event", line);
      any = true;
    }
    if (any) storage::flush();  // fica logo no cartão
  }
  if (ble::takeWrongPin()) {
    char t[80];
    snprintf(t, sizeof(t), TR("PIN errado. O desta app \xC3\xA9 %06u", "Wrong PIN. This app's PIN is %06u"), unsigned(ble::settings().pin));
    ui::toast(t);
  }
  if (ble::takeBadKey())
    ui::toast(TR("Elimine o T-Deck no telem\xC3\xB3vel e emparelhe de novo", "Forget the T-Deck on the phone, then pair again"));
  if (ble::takeNotSaved())
    ui::toast(TR("Mem\xC3\xB3ria cheia: emparelhamento n\xC3\xA3o guardado", "Memory full: pairing not saved"));
  ble::poll();
}

// ── arranque ────────────────────────────────────────────────────────────────
void setup() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  Serial.begin(115200);
  clk::begin();  // antes de o MeshCore pedir a hora (que põe a da compilação)
  for (int cs : {PIN_TFT_CS, PIN_SD_CS, PIN_LORA_CS}) {
    pinMode(cs, OUTPUT);
    digitalWrite(cs, HIGH);
  }
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  mc::load();
  nvspack::shrink("fd-meshtastic");  // as do M-Powered, se ainda no formato antigo: a NVS é comum
  tilenet::loadPrefs();  // mapa online e Wi-Fi: comuns a todas as apps
  g_mgr = new StaticPoolPacketManager(24);
  g_tables = psramNew<SimpleMeshTables>();
  g_node = psramNew<mc::Node>(g_mcRadio, g_clock, g_rng, g_rtc, *g_mgr, *g_tables);
  g_node->txHold = [] { return !g_radio.txAllowed(255); };
  g_contactsBuf = (uint8_t*)heap_caps_malloc(CONTACTS_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

  mc::CompanionHooks ch;
  ch.applyConfig = [] {  // a app mudou definições: aplica e avisa no ecrã
    applyConfig();
    if (mc::lastSaveOk()) ui::toast(TR("Defini\xC3\xA7\xC3\xB5" "es alteradas pela app", "Settings changed by the app"));
  };
  ch.refusedApp = [](uint8_t cmd) {
    char t[40];
    snprintf(t, sizeof(t), "definicao inicial recusada, comando %u", cmd);
    ble::note(t);
    ui::toast(TR("Defini\xC3\xA7\xC3\xB5" "es iniciais da app recusadas", "Initial settings from the app refused"));
  };
  ch.reboot = reboot;
  ch.batteryMv = batteryMv;
  ch.storageKb = storageKb;
  ch.firmwareVersion = "FieldDeck " FIELDDECK_VERSION;
  ch.buildDate = __DATE__;
  g_companion = psramNew<mc::Companion>(*g_node, g_bleLink, ch);

  ui::McDeps deps{g_node,  applyConfig, reboot,    rebootToLauncher, saveContacts, radioOk, sdOk,
                  bleState, setBle,     blePin,    newBlePin,        appName,      touchEnabled, touch::setEnabled};
  deps.dutyHeld = dutyHeld;
  deps.airInfo = [](AirInfo& a) { g_radio.airInfo(a); };
  deps.radioStats = [](ui::RadioStats& s) {
    s.rx = g_radio.rxCount();
    s.crc = g_radio.crcErrors();
    s.queued = g_radio.queuedReads();
    s.late = g_radio.lateReads();
    s.maxDelayMs = g_radio.maxReadDelayMs();
    s.loopMaxMs = g_loopMaxPrev > g_loopMax ? g_loopMaxPrev : g_loopMax;
  };
  deps.spectrum = &spectrum();
  deps.scan = scanSet;
  ui::begin(deps);
  ui::splash(TR("Defini\xC3\xA7\xC3\xB5" "es carregadas (" MD_NVS_NS ")", "Settings loaded (" MD_NVS_NS ")"));

  // Identidade: guardada no NVS; a primeira vez cria-se uma nova.
  uint8_t id[PRV_KEY_SIZE + PUB_KEY_SIZE];
  size_t idLen = 0;
  const bool hadId = mc::loadIdentity(id, sizeof(id), idLen);
  g_node->begin(hadId ? id : nullptr, hadId ? idLen : 0);
  if (!hadId) {
    idLen = g_node->exportIdentity(id, sizeof(id));
    mc::saveIdentity(id, idLen);
  }
  memset(id, 0, sizeof(id));

  power::begin();
  ui::splash(input::begin() ? TR("Teclado OK", "Keyboard OK") : TR("Teclado n\xC3\xA3o responde (0x55)", "Keyboard not responding (0x55)"));
  touch::loadSettings();
  sound::loadSettings();
  {
    const bool tp = touch::begin(), snd = sound::begin();
    char l[80];
    snprintf(l, sizeof(l), TR("Ecr\xC3\xA3 t\xC3\xA1til %s \xC2\xB7 som %s", "Touchscreen %s \xC2\xB7 sound %s"), tp ? "OK" : TR("n\xC3\xA3o encontrado", "not found"), snd ? "OK" : TR("erro", "error"));
    ui::splash(l);
  }
  const bool sd = storage::begin();
  int loaded = sd ? loadContacts() : -1;
  char line[96];
  const uint8_t* k = g_node->self_id.pub_key;
  snprintf(line, sizeof(line), TR("Identidade %02x%02x%02x%02x\xE2\x80\xA6 \xC2\xB7 %d contactos", "Identity %02x%02x%02x%02x\xE2\x80\xA6 \xC2\xB7 %d contacts"), k[0], k[1], k[2], k[3],
           loaded > 0 ? loaded : 0);
  ui::splash(line);
  ui::splash(sd ? TR("Cart\xC3\xA3o SD OK (" MD_SD_DIR ")", "SD card OK (" MD_SD_DIR ")") : TR("Sem cart\xC3\xA3o SD (contactos s\xC3\xB3 na RAM)", "No SD card (contacts in RAM only)"));
  if (sd) {
    int nm = 0, nx = 0;
    loadState(nm, nx);
    // #hashtags a testar nos canais ouvidos (um por linha, além dos comuns)
    static char (&names)[2048] = psram::cold<char[2048]>();
    const size_t n = storage::readFile(MD_SD_DIR "/hashtags.txt", (uint8_t*)names, sizeof(names) - 1);
    if (n) g_node->setCandidateNames(names, n);
    snprintf(line, sizeof(line), TR("Do cart\xC3\xA3o: %d mensagens \xC2\xB7 sinal de %d contactos%s", "From SD: %d messages \xC2\xB7 signal of %d contacts%s"), nm > 0 ? nm : 0,
             nx > 0 ? nx : 0, nm < 0 || nx < 0 ? TR(" (antigo ignorado)", " (old file ignored)") : "");
    ui::splash(line);
  }
  gps::begin(mc::config().gpsEnabled);

  const mc::Config& c = mc::config();
  rxpump::hook = [] { g_radio.service(); };  // SD e mapa: o rádio não fica à espera
  if (g_radio.begin(loraParams()))
    snprintf(line, sizeof(line), "LoRa %.3f MHz \xC2\xB7 SF%u \xC2\xB7 %g kHz \xC2\xB7 4/%u", c.freqMHz, c.sf, c.bwKHz, c.cr);
  else
    snprintf(line, sizeof(line), TR("LoRa ERRO %d", "LoRa ERROR %d"), g_radio.lastError());
  ui::splash(line);
  g_companion->begin();
  ble::loadSettings();
  if (ble::settings().enabled) {
    char name[48];
    bleName(name, sizeof(name));
    ui::splash(ble::begin(name, ble::NUS) ? TR("Bluetooth: \xC3\xA0 espera da app MeshCore", "Bluetooth: waiting for the MeshCore app") : TR("Bluetooth: erro", "Bluetooth: error"));
  }
  Serial.printf("FieldDeck para MeshCore %s  %s\n", FIELDDECK_VERSION, line);
  ui::splashDone();
}

void loop() {
  static uint32_t lastGps = 0, lastSave = 0, lastClock = 0, loopWin = 0;
  static bool bootAdvert = false;
  const uint32_t now = millis();
  serialConsole();
  gps::poll();
  InputEvent ev;
  for (int i = 0; i < 4 && input::next(ev); i++) ui::handle(ev);
  touch::Report tr;
  if (touch::poll(tr)) {
    input::noteActivity();
    ui::touch(tr.n, tr.x, tr.y);
  }
  // A varrer o espectro, o Dispatcher fica parado: os envios esperam na fila
  // (emitir com o rádio noutra frequência falharia e perdia-se o pacote).
  if (g_radio.scanning()) spectrum().tick(measureRssi, 12, millis());
  else g_node->loop();
  bleLoop();

  // posição para os adverts
  if (now - lastGps > 30000) {
    lastGps = now;
    const GpsState& g = gps::state();
    if (g.fix) g_node->setLocation(true, g.lat, g.lon);  // sem fix fica a última (ou a que a app deu)
  }
  // sem GPS: adopta a hora mais recente dos adverts ouvidos
  if (now - lastClock > 60000 && !gps::state().timeSet) {
    lastClock = now;
    uint32_t newest = 0;
    ContactInfo ci;
    for (int i = 0; i < g_node->contactCount(); i++)
      if (g_node->contactAt(i, ci) && ci.last_advert_timestamp > newest) newest = ci.last_advert_timestamp;
    if (newest > uint32_t(time(nullptr)) + 60) setSystemTime(newest);
  }
  // adverts: um só para os vizinhos ao arrancar; em inundação a cada N horas
  const uint8_t hours = mc::config().advertHours;
  if (!bootAdvert && now > 15000) {
    bootAdvert = true;
    g_node->advertise(false);
  } else if (hours && now - g_node->lastAdvertMs() > hours * 3600000UL) {
    g_node->advertise(true);
  }
  // contactos para o SD, sem gastar o cartão a cada advert
  if (g_node->contactsDirty() && now - lastSave > 60000) {
    lastSave = now;
    saveContacts();
  }
  logMessages();
  persistLoop();
  power::update();
  ui::loop();
  // o ciclo mais lento: por ele se vê se o rádio pode ficar à espera
  const uint32_t took = millis() - now;
  if (took > g_loopMax) g_loopMax = took;
  if (now - loopWin > 60000) {
    loopWin = now;
    g_loopMaxPrev = g_loopMax;
    g_loopMax = 0;
  }
  delay(2);
}
