// FieldDeck Cobertura — mapeador de cobertura LoRa para o LILYGO T-Deck Plus.
//
// As duas pilhas do FieldDeck no mesmo firmware: o router Meshtastic e o nó
// MeshCore (biblioteca oficial). O rádio só ouve uma rede de cada vez; o motor
// (mapper/engine) escolhe qual, junta o que se ouve com a posição do GPS e faz
// sondas de ida e volta (traceroute / trace) a um nó escolhido.
//
// Rádio, canais e identidade MeshCore vêm das apps Meshtastic e MeshCore (só
// leitura). Amostras em /fielddeck/mapper/samples.csv; exporta KML.
#include "app/etsi.h"
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <sys/time.h>
#include <time.h>

#include <helpers/StaticPoolPacketManager.h>

#include "app/appinfo.h"
#include "app/automations.h"
#include "app/config.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "app/psram.h"
#include "app/platform.h"
#include "app/tz.h"
#include "board.h"
#include "hw/gps.h"
#include "hw/tilenet.h"
#include "hw/input.h"
#include "hw/power.h"
#include "hw/airguard.h"
#include "hw/radio.h"
#include "hw/rxpump.h"
#include "hw/sound.h"
#include "hw/storage.h"
#include "hw/touch.h"
#include "mapper/cov.h"
#include "mapper/engine.h"
#include "mapper/map_config.h"
#include "mapper/net_mc.h"
#include "mapper/net_mt.h"
#include "app/spectrum.h"
#include "mapper/ui_map.h"
#include "mc/mc_config.h"
#include "mc/mc_node.h"
#include "mesh/router.h"

// Textos do arranque e avisos no idioma das definições.
#define TR(pt, en) (mapcfg::get().lang ? (en) : (pt))

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static LoRaRadio g_radio;
// Rede para que o rádio está configurado agora: cada pilha só transmite na sua.
static uint8_t g_radioNet = cov::NET_MT;

// ── relógio ─────────────────────────────────────────────────────────────────
static void setSystemTime(uint32_t e) {
  struct timeval tv = {time_t(e), 0};
  settimeofday(&tv, nullptr);
}
static bool clockValid() { return time(nullptr) > 1700000000; }
static uint32_t buildEpoch() {
  static const char* months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char m[4] = {__DATE__[0], __DATE__[1], __DATE__[2], 0};
  struct tm t = {};
  t.tm_mon = int((strstr(months, m) - months) / 3);
  t.tm_mday = atoi(__DATE__ + 4);
  t.tm_year = atoi(__DATE__ + 7) - 1900;
  return uint32_t(mktime(&t));
}

uint32_t platform::millis32() { return millis(); }
uint32_t platform::epoch() { return clockValid() ? uint32_t(time(nullptr)) : 0; }
uint32_t platform::random32() { return esp_random(); }
int16_t platform::tzOffsetMin() {
  const mapcfg::Config& c = mapcfg::get();
  return tz::offsetMin(c.tzMin, c.euDst, epoch());
}

// ── Meshtastic ──────────────────────────────────────────────────────────────
static NodeDB* g_nodes;
static MessageStore* g_msgs;
static Metrics* g_metrics;
static autom::Engine* g_bot;
static Mesh* g_mesh;

struct MtRadio : RadioIface {
  bool transmit(const uint8_t* buf, size_t len) override {
    return g_radioNet == cov::NET_MT && g_radio.transmit(buf, len);
  }
  bool channelBusy() override { return g_radio.channelBusy(); }
  bool txAllowed(size_t len) override { return g_radio.txAllowed(len); }
};
static MtRadio g_mtRadio;

static void localInfo(LocalInfo& li) {
  const GpsState& g = gps::state();
  if (g.fix) {
    li.hasPos = true;
    li.latI = int32_t(lround(g.lat * 1e7));
    li.lonI = int32_t(lround(g.lon * 1e7));
    li.hasAlt = g.hasAlt;
    li.alt = int32_t(lroundf(g.altM));
    li.sats = g.sats;
  }
  li.batteryPct = power::percent();
  li.voltage = power::voltage();
}

static LoRaParams mtParams() {
  const Config& c = config::get();
  LoRaParams p;
  const mesh::Preset& pr = g_mesh->preset();
  p.freqMHz = g_mesh->frequency();
  p.bwKHz = pr.bwKHz;
  p.sf = pr.sf;
  p.cr = pr.cr;
  p.syncWord = mesh::SYNC_WORD;
  p.preamble = mesh::PREAMBLE_LEN;
  p.dutyPct = g_mesh->region().dutyCycle;  // o rádio obriga a cumprir (hw/airguard)
  int8_t pw = c.txPower;
  const mesh::Region* r = mesh::regionByCode(c.region);
  if (r && pw > r->powerLimit) pw = r->powerLimit;
  p.powerDbm = pw > 22 ? 22 : pw;
  p.boostedGain = c.rxBoostedGain;
  return p;
}

static void onMtPacket(const uint8_t* buf, size_t len, float snr, int16_t rssi) { g_mesh->onReceive(buf, len, snr, rssi); }
static void pollMt() { g_radio.poll(onMtPacket, mesh::HEADER_LEN); }

// ── MeshCore ────────────────────────────────────────────────────────────────
static mc::Node* g_node;

struct McClock : mesh::MillisecondClock {
  unsigned long getMillis() override { return millis(); }
};
struct McRtc : mesh::RTCClock {
  uint32_t getCurrentTime() override {
    if (!clockValid()) setSystemTime(buildEpoch());
    return uint32_t(time(nullptr));
  }
  void setCurrentTime(uint32_t t) override { setSystemTime(t); }
};
struct McRng : mesh::RNG {
  void random(uint8_t* dest, size_t sz) override { esp_fill_random(dest, sz); }
};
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
    static const float threshold[] = {-7.5f, -10, -12.5f, -15, -17.5f, -20};
    const int sf = mc::config().sf;
    if (sf < 7 || sf > 12 || s < threshold[sf - 7]) return 0;
    float v = (s - threshold[sf - 7]) / 10.0f * (1 - len / 256.0f);
    return v < 0 ? 0 : v > 1 ? 1 : v;
  }
  bool startSendRaw(const uint8_t* bytes, int len) override {
    return g_radioNet == cov::NET_MC && g_radio.transmit(bytes, size_t(len));
  }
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

static LoRaParams mcParams() {
  const mc::Config& c = mc::config();
  LoRaParams p;
  p.freqMHz = c.freqMHz;
  p.bwKHz = c.bwKHz;
  p.sf = c.sf;
  p.cr = c.cr;
  p.syncWord = 0x12;
  p.preamble = 16;
  int8_t pw = c.txPower > 22 ? 22 : c.txPower;
  const int8_t legal = etsi::powerLimitDbm(c.freqMHz, c.bwKHz);  // ETSI na Europa
  p.powerDbm = pw > legal ? legal : pw;
  p.boostedGain = c.boostedGain;
  return p;
}

// ── rádio: uma rede de cada vez ─────────────────────────────────────────────
static void activateMt() {
  g_radio.reconfigure(mtParams());
  g_radioNet = cov::NET_MT;
}
static void activateMc() {
  g_radio.reconfigure(mcParams());
  g_radioNet = cov::NET_MC;
}

// ── amostras ────────────────────────────────────────────────────────────────
static constexpr size_t STORE_CAP = 6000;
static constexpr const char* SAMPLES_FILE = MD_SD_DIR "/samples.csv";
static constexpr const char* KML_FILE = MD_SD_DIR "/cobertura.kml";
static cov::Store* g_store;
static cov::MtPort* g_mtPort;
static cov::McPort* g_mcPort;
static cov::Engine* g_eng;

static void onSample(const cov::Sample& s) {
  if (mapcfg::get().saveSd && storage::ok()) {
    char line[200];
    cov::toCsv(s, line, sizeof(line));
    storage::appendLine(SAMPLES_FILE, cov::CSV_HEADER, line);
  }
  if (s.kind == cov::K_PROBE_OK) sound::play(sound::TONE_OK);
  else if (s.kind == cov::K_PROBE_FAIL) sound::play(sound::TONE_FAIL);
}

static bool loadLine(const char* line, void*) {
  cov::Sample s;
  if (cov::fromCsv(line, s)) g_store->add(s);
  return true;
}

struct KmlCtx {
  uint32_t n = 0;
  bool ok = true;
};
static bool kmlLine(const char* line, void* p) {
  KmlCtx& k = *static_cast<KmlCtx*>(p);
  cov::Sample s;
  if (!cov::fromCsv(line, s)) return true;
  char buf[512];
  const size_t len = cov::kmlPlacemark(s, buf, sizeof(buf), mapcfg::get().lang);
  k.ok = k.ok && storage::writeChunk(buf, len);
  k.n++;
  return k.ok;
}

static bool exportKml(char* msg, size_t cap) {
  if (!storage::ok()) { snprintf(msg, cap, TR("Sem cart\xC3\xA3o SD", "No SD card")); return false; }
  storage::flush();
  if (!storage::writeBegin(KML_FILE)) { snprintf(msg, cap, TR("Erro a escrever no SD", "SD write error")); return false; }
  char buf[1400];
  storage::writeChunk(buf, cov::kmlHeader(buf, sizeof(buf), TR("FieldDeck Cobertura", "FieldDeck Coverage")));
  KmlCtx k;
  if (storage::exists(SAMPLES_FILE)) {
    storage::forEachLine(SAMPLES_FILE, kmlLine, &k);
  } else {  // sem CSV (gravação desligada): o que está em memória
    for (size_t i = g_store->count(); i-- > 0 && k.ok;) {
      const size_t len = cov::kmlPlacemark(g_store->at(i), buf, sizeof(buf), mapcfg::get().lang);
      k.ok = storage::writeChunk(buf, len);
      k.n++;
    }
  }
  storage::writeChunk(buf, cov::kmlFooter(buf, sizeof(buf)));
  const bool ok = storage::writeEnd() && k.ok;
  if (ok) snprintf(msg, cap, TR("KML: %u pontos (cobertura.kml)", "KML: %u points (cobertura.kml)"), unsigned(k.n));
  else snprintf(msg, cap, TR("Erro a escrever o KML", "KML write error"));
  return ok;
}

// ── espectro ────────────────────────────────────────────────────────────────
static spec::Spectrum& spectrum() {  // 13 KB, na PSRAM
  static spec::Spectrum& s = psram::cold<spec::Spectrum>();
  return s;
}
static bool g_scanning = false;
static float measureRssi(float mhz) { return g_radio.rssiAt(mhz); }

static bool scanSet(bool on) {
  if (on) {
    g_eng->pause(true, millis());
    g_radioNet = 0xFF;  // ninguém transmite
    g_scanning = g_radio.scanBegin(spectrum().span().bwKHz);
    if (!g_scanning) g_eng->pause(false, millis());
  } else if (g_scanning) {
    g_scanning = false;
    g_eng->pause(false, millis());  // a rede volta ao rádio
  }
  return g_scanning;
}

static float netFreq(uint8_t net) { return net == cov::NET_MT ? g_mesh->frequency() : mc::config().freqMHz; }

static void clearSamples() {
  g_store->clear();
  storage::remove(SAMPLES_FILE);
}

static void saveCfg() {
  mapcfg::get().eng = g_eng->settings;
  mapcfg::save();
}

static void radioInfo(uint8_t net, char* out, size_t cap) {
  if (net == cov::NET_MT) {
    snprintf(out, cap, "%.3f MHz \xC2\xB7 %s", g_mesh->frequency(), g_mesh->preset().name);
  } else {
    const mc::Config& c = mc::config();
    snprintf(out, cap, "%.3f MHz \xC2\xB7 SF%u \xC2\xB7 %g kHz", c.freqMHz, c.sf, c.bwKHz);
  }
}

// ── sistema ─────────────────────────────────────────────────────────────────
static void reboot() {
  storage::flush();
  delay(100);
  ESP.restart();
}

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

static bool radioOk() { return g_radio.ok(); }
static bool dutyHeld() { return g_radio.dutyHeld(); }
static bool sdOk() { return storage::ok(); }
static bool touchEnabled() { return touch::ok() && touch::enabled(); }

// ── consola série (USB, 115200) ─────────────────────────────────────────────
static void printInfo() {
  const GpsState& g = gps::state();
  const cov::Settings& s = g_eng->settings;
  char mt[48], mcInfo[48];
  radioInfo(cov::NET_MT, mt, sizeof(mt));
  radioInfo(cov::NET_MC, mcInfo, sizeof(mcInfo));
  Serial.printf("rede activa %s (modo %u, alternar %us)\n", cov::netName(g_eng->active()), s.mode, s.altSec);
  Serial.printf("  M-Powered  %s  alvo %08x\n  MeshCore   %s  alvo %08x\n", mt, unsigned(s.target[0]), mcInfo,
                unsigned(s.target[1]));
  for (uint8_t n = 0; n < cov::NET_COUNT; n++) {
    const cov::Store::Stats& st = g_store->stats(n);
    Serial.printf("  %s: %u ouvidos, %u sondas ok, %u sem resposta, melhor %.1f dB\n", cov::netShort(n),
                  unsigned(st.heard), unsigned(st.ok), unsigned(st.fail), st.bestSnr);
  }
  Serial.printf("amostras %u  GPS %s fix=%d sats=%u  SD %s  LoRa %s\n", unsigned(g_store->count()),
                g.present ? "ok" : "sem dados", g.fix, g.sats, storage::ok() ? "ok" : "-", g_radio.ok() ? "ok" : "ERRO");
}

static void runCommand(char* line) {
  char* arg = strchr(line, ' ');
  if (arg) *arg++ = 0;
  else arg = line + strlen(line);
  if (!strcmp(line, "info")) {
    printInfo();
  } else if (!strcmp(line, "mode")) {  // mode mt | mc | alt
    const uint8_t m = !strcmp(arg, "mt") ? cov::MODE_MT : !strcmp(arg, "mc") ? cov::MODE_MC : cov::MODE_ALT;
    g_eng->setMode(m, millis());
    saveCfg();
    printInfo();
  } else if (!strcmp(line, "probe")) {
    g_eng->probeNow();
    Serial.println("sonda pedida");
  } else if (!strcmp(line, "export")) {
    char msg[64];
    exportKml(msg, sizeof(msg));
    Serial.println(msg);
  } else if (!strcmp(line, "touch")) {
    int16_t rx, ry;
    if (!touch::rawDebug(rx, ry)) Serial.println("ecr\xC3\xA3 t\xC3\xA1til n\xC3\xA3o encontrado");
    else Serial.printf("\xC3\xBAltimo toque em bruto x=%d y=%d\n", rx, ry);
  } else if (!strcmp(line, "beep")) {
    sound::play(sound::TONE_OK);
  } else if (!strcmp(line, "reboot")) {
    reboot();
  } else if (!strcmp(line, "launcher")) {
    if (!rebootToLauncher()) Serial.println("Launcher n\xC3\xA3o encontrado");
  } else {
    Serial.println("comandos: info | mode mt|mc|alt | probe | export | touch | beep | reboot | launcher");
  }
}

static void serialConsole() {
  static char line[128];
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

// ── arranque ────────────────────────────────────────────────────────────────
void setup() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  Serial.begin(115200);
  for (int cs : {PIN_TFT_CS, PIN_SD_CS, PIN_LORA_CS}) {
    pinMode(cs, OUTPUT);
    digitalWrite(cs, HIGH);
  }
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  // Definições: as da Cobertura e, só para ler, as das apps Meshtastic e MeshCore.
  const bool hadMap = mapcfg::load();
  const bool hadMt = config::load();
  const bool hadMc = mc::load();
  tilenet::loadPrefs();  // mapa online e Wi-Fi: comuns a todas as apps
  if (!hadMap) {  // primeira vez: idioma, fuso e brilho como na app Meshtastic
    const Config& c = config::get();
    mapcfg::Config& m = mapcfg::get();
    m.lang = c.lang;
    m.tzMin = c.tzMin;
    m.euDst = c.euDst;
    m.brightness = c.brightness;
  }

  // Memória: amostras e as duas pilhas na PSRAM.
  void* sb = heap_caps_malloc(sizeof(cov::Sample) * STORE_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  g_store = new cov::Store(static_cast<cov::Sample*>(sb), STORE_CAP);
  g_nodes = psramNew<NodeDB>();
  g_msgs = psramNew<MessageStore>();
  g_metrics = psramNew<Metrics>();
  g_bot = psramNew<autom::Engine>();
  g_mesh = new Mesh(*g_nodes, *g_msgs, *g_metrics, *g_bot);
  g_mgr = new StaticPoolPacketManager(24);
  g_tables = psramNew<SimpleMeshTables>();
  g_node = psramNew<mc::Node>(g_mcRadio, g_clock, g_rng, g_rtc, *g_mgr, *g_tables);
  g_node->txHold = [] { return !g_radio.txAllowed(255); };
  g_mtPort = new cov::MtPort(*g_mesh, *g_nodes, activateMt, pollMt);
  g_mcPort = new cov::McPort(*g_node, activateMc);
  g_eng = new cov::Engine(*g_store, g_mtPort, g_mcPort);
  g_eng->settings = mapcfg::get().eng;
  g_eng->onSample = onSample;

  ui::MapDeps deps{g_eng,  g_store, saveCfg, exportKml,    clearSamples,       reboot,
                   rebootToLauncher, radioOk, sdOk, touchEnabled, touch::setEnabled, radioInfo,
                   &spectrum(), scanSet, netFreq};
  deps.dutyHeld = dutyHeld;
  deps.airInfo = [](AirInfo& a) { g_radio.airInfo(a); };
  ui::begin(deps);
  ui::splash(hadMt ? TR("Defini\xC3\xA7\xC3\xB5" "es M-Powered carregadas", "M-Powered settings loaded") : TR("M-Powered: sem defini\xC3\xA7\xC3\xB5" "es (valores por defeito)", "M-Powered: no settings (defaults)"));
  ui::splash(hadMc ? TR("Defini\xC3\xA7\xC3\xB5" "es MeshCore (fd-meshcore)", "MeshCore settings (fd-meshcore)") : TR("MeshCore: sem defini\xC3\xA7\xC3\xB5" "es (valores por defeito)", "MeshCore: no settings (defaults)"));

  // Identidades: o número Meshtastic é o do MAC; a chave MeshCore é a da app MeshCore.
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  const uint32_t nodeNum = (uint32_t(mac[2]) << 24) | (uint32_t(mac[3]) << 16) | (uint32_t(mac[4]) << 8) | mac[5];
  uint8_t id[PRV_KEY_SIZE + PUB_KEY_SIZE];
  size_t idLen = 0;
  const bool hadId = mc::loadIdentity(id, sizeof(id), idLen);
  g_node->begin(hadId ? id : nullptr, hadId ? idLen : 0);
  if (!hadId) {  // a app MeshCore passa a usar a mesma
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
  char line[96];
  if (sd) {
    // Contactos da app MeshCore (repetidores para as sondas); aqui só se lêem.
    static constexpr size_t CAP = 6 + size_t(MAX_CONTACTS) * 160;
    uint8_t* buf = (uint8_t*)heap_caps_malloc(CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const size_t n = buf ? storage::readFile(MD_MC_SD_DIR "/contacts.bin", buf, CAP) : 0;
    const int nc = n ? g_node->importContacts(buf, n) : 0;
    free(buf);
    storage::forEachLine(SAMPLES_FILE, loadLine, nullptr);
    snprintf(line, sizeof(line), TR("SD OK \xC2\xB7 %d contactos MeshCore \xC2\xB7 %u amostras", "SD OK \xC2\xB7 %d MeshCore contacts \xC2\xB7 %u samples"), nc, unsigned(g_store->count()));
  } else {
    snprintf(line, sizeof(line), TR("Sem cart\xC3\xA3o SD (amostras s\xC3\xB3 na mem\xC3\xB3ria)", "No SD card (samples in memory only)"));
  }
  ui::splash(line);
  gps::begin(true);  // sem GPS não há mapa

  g_mesh->begin(nodeNum, &g_mtRadio, localInfo);
  const bool mcFirst = g_eng->settings.mode == cov::MODE_MC;
  g_radioNet = mcFirst ? cov::NET_MC : cov::NET_MT;
  rxpump::hook = [] { g_radio.service(); };  // SD e mapa: o rádio não fica à espera
  if (g_radio.begin(mcFirst ? mcParams() : mtParams())) {
    char a[48], b[48];
    radioInfo(cov::NET_MT, a, sizeof(a));
    radioInfo(cov::NET_MC, b, sizeof(b));
    snprintf(line, sizeof(line), "MP %s", a);
    ui::splash(line);
    snprintf(line, sizeof(line), "MC %s", b);
  } else {
    snprintf(line, sizeof(line), TR("LoRa ERRO %d", "LoRa ERROR %d"), g_radio.lastError());
  }
  ui::splash(line);
  g_eng->begin(millis());
  Serial.printf("FieldDeck Cobertura %s  !%08x\n", FIELDDECK_VERSION, unsigned(nodeNum));
  ui::splashDone();
}

void loop() {
  serialConsole();
  gps::poll();
  InputEvent ev;
  for (int i = 0; i < 4 && input::next(ev); i++) ui::handle(ev);
  touch::Report tr;
  if (touch::poll(tr)) {
    input::noteActivity();
    ui::touch(tr.n, tr.x, tr.y);
  }
  const GpsState& g = gps::state();
  g_eng->setPosition(g.fix, g.lat, g.lon, platform::epoch());
  g_eng->loop(millis());
  if (g_scanning) spectrum().tick(measureRssi, 12, millis());  // ~12 frequências por volta
  power::update();
  ui::loop();
  delay(2);
}
