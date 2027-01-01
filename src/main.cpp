// FieldDeck T-Deck — nó Meshtastic standalone para o LILYGO T-Deck Plus.
//
// Inspirado no MeshDeckWeb (nós, mensagens, mapa, navegação, traceroute,
// métricas, automações), mas a correr no próprio T-Deck com o rádio SX1262 e
// o GPS dele: não precisa de telemóvel, PC nem do firmware Meshtastic.
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <sys/time.h>
#include <time.h>

#include "app/appinfo.h"
#include "app/automations.h"
#include "app/config.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "app/nvspack.h"
#include "app/psram.h"
#include "app/platform.h"
#include "app/sdlog.h"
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
#include "hw/storage.h"
#include "hw/touch.h"
#include "mesh/phoneapi.h"
#include "mesh/pki.h"
#include "mesh/router.h"
#include "ui/ui.h"
#include "app/spectrum.h"

// Textos do arranque e avisos no idioma das definições.
#define TR(pt, en) (config::get().lang ? (en) : (pt))

// A recepção + bot + interface encadeiam várias estruturas na pilha.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);


// As estruturas grandes ficam na PSRAM (8 MB no T-Deck).
static NodeDB* g_nodes;
static MessageStore* g_msgs;
static Metrics* g_metrics;
static autom::Engine* g_bot;
static Mesh* g_mesh;
static PhoneApi* g_phone;
static LoRaRadio g_radio;

// O router fala com o rádio através de RadioIface.
struct MeshtasticRadio : RadioIface {
  bool transmit(const uint8_t* buf, size_t len) override { return g_radio.transmit(buf, len); }
  bool txAllowed(size_t len) override { return g_radio.txAllowed(len); }
  bool channelBusy() override { return g_radio.channelBusy(); }
};
static MeshtasticRadio g_meshRadio;

// ── platform.h ──────────────────────────────────────────────────────────────
uint32_t platform::millis32() { return millis(); }
uint32_t platform::epoch() {
  time_t t = time(nullptr);
  return t > 1700000000 ? uint32_t(t) : 0;  // antes do GPS o relógio está em 1970
}
uint32_t platform::random32() { return esp_random(); }

int16_t platform::tzOffsetMin() {
  const Config& c = config::get();
  return tz::offsetMin(c.tzMin, c.euDst, epoch());
}

// ── ligações entre módulos ──────────────────────────────────────────────────
static void localInfo(LocalInfo& li) {
  const GpsState& g = gps::state();
  if (g.fix) {
    li.hasPos = true;
    li.latI = int32_t(lround(g.lat * 1e7));
    li.lonI = int32_t(lround(g.lon * 1e7));
    li.hasAlt = g.hasAlt;
    li.alt = int32_t(lroundf(g.altM));
    li.sats = g.sats;
    li.pdop = uint32_t(g.hdop * 100);
    li.speedKmh = g.speedKmh;
    li.courseDeg = g.courseDeg;
  }
  li.batteryPct = power::percent();
  li.voltage = power::voltage();
}

static void onRadioPacket(const uint8_t* buf, size_t len, float snr, int16_t rssi) {
  size_t before = g_msgs->count();
  uint32_t ver = g_msgs->version();
  g_mesh->onReceive(buf, len, snr, rssi);
  // Mensagens novas vão também para o CSV do cartão.
  if (g_msgs->version() != ver && g_msgs->count() >= before && g_msgs->count()) {
    const Message& m = g_msgs->at(g_msgs->count() - 1);
    if (m.status == MSG_RECEIVED) {
      const Node* n = g_nodes->get(m.from);
      sdlog::message(m, n ? n->label() : "?");
    }
  }
}

static int8_t clampPower() {
  const Config& c = config::get();
  int8_t p = c.txPower;
  const mesh::Region* r = mesh::regionByCode(c.region);
  if (r && p > r->powerLimit) p = r->powerLimit;
  return p > 22 ? 22 : p;
}

static LoRaParams loraParams() {
  LoRaParams p;
  const mesh::Preset& pr = g_mesh->preset();
  p.freqMHz = g_mesh->frequency();
  p.bwKHz = pr.bwKHz;
  p.sf = pr.sf;
  p.cr = pr.cr;
  p.syncWord = mesh::SYNC_WORD;
  p.preamble = mesh::PREAMBLE_LEN;
  p.powerDbm = clampPower();
  p.boostedGain = config::get().rxBoostedGain;
  p.dutyPct = g_mesh->region().dutyCycle;  // o rádio obriga a cumprir (hw/airguard)
  return p;
}

static void applyConfig() {
  if (!config::save()) ui::toast(TR("Mem\xC3\xB3ria cheia: defini\xC3\xA7\xC3\xB5" "es n\xC3\xA3o guardadas", "Memory full: settings not saved"));
  g_mesh->applyConfig();
  gps::setEnabled(config::get().gpsEnabled);
  if (!g_radio.reconfigure(loraParams()))
    ui::toast(TR("Erro ao configurar o LoRa", "LoRa setup error"));
  if (g_phone) g_phone->configChanged();  // a app do telemóvel acompanha o rádio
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

// ── persistência: nós e mensagens no cartão (sobrevivem a reinícios) ──────
static constexpr const char* NODES_FILE = MD_SD_DIR "/nodes.bin";
static constexpr const char* MSGS_FILE = MD_SD_DIR "/messages.bin";
static persist::Pending g_pendNodes, g_pendMsgs;
static uint32_t g_msgsSavedVer = 0, g_msgsSeenVer = 0, g_msgsChangedMs = 0;
static uint32_t g_nodesSavedMs = 0, g_nodesSavedRx = 0;
static size_t g_nodesSavedCount = 0;

// Hora para o cabeçalho: a de confiança; sem ela, a estimada a partir do que
// se repôs (o tempo desligado de antes fica por contar, mas não se perde o resto).
static uint32_t saveEpoch(const persist::Pending& p) {
  if (uint32_t e = clk::trustedEpoch()) return e;
  return p.active() ? p.savedEpoch + (millis() - p.loadMs) / 1000 : 0;
}

// Favoritos e nós com quem há conversa direta não saem da tabela quando ela
// enche (com o MQTT enche depressa): com eles ia a chave e a DM falhava.
static bool keepNode(uint32_t num) {
  if (config::get().isFavorite(num)) return true;
  for (size_t i = 0; i < g_msgs->count(); i++) {
    const Message& m = g_msgs->at(i);
    if (m.isDm && (m.from == num || m.to == num)) return true;
  }
  return false;
}

static void saveNodes() {
  if (!storage::ok()) return;
  sdpersist::save(NODES_FILE, [](persist::Sink& s) { return g_nodes->save(s, millis(), saveEpoch(g_pendNodes)); });
  g_nodesSavedMs = millis();
  g_nodesSavedRx = g_radio.rxCount();
  g_nodesSavedCount = g_nodes->count();
}

static void saveMessages() {
  if (!storage::ok()) return;
  sdpersist::save(MSGS_FILE, [](persist::Sink& s) { return g_msgs->save(s, millis(), saveEpoch(g_pendMsgs)); });
  g_msgsSavedVer = g_msgsSeenVer = g_msgs->version();
}

static void saveState() {
  saveMessages();
  saveNodes();
}

static void loadState(int& nodes, int& msgs) {
  const uint32_t e = clk::trustedEpoch();
  nodes = sdpersist::load(NODES_FILE, [e](persist::Source& s) { return g_nodes->load(s, millis(), e, &g_pendNodes); });
  msgs = sdpersist::load(MSGS_FILE, [e](persist::Source& s) { return g_msgs->load(s, millis(), e, &g_pendMsgs); });
  g_msgsSavedVer = g_msgsSeenVer = g_msgs->version();
  g_nodesSavedCount = g_nodes->count();
  g_nodesSavedMs = millis();
}

// Mensagens: 5 s depois da última alteração. Nós: a cada 5 min se houve
// pacotes, ou já se foram esquecidos. A hora chegou: envelhece o reposto.
static void persistLoop() {
  const uint32_t now = millis();
  clk::poll();
  if (const uint32_t e = clk::trustedEpoch()) {
    if (g_pendNodes.active()) {
      g_nodes->ageLoaded(g_pendNodes.loadMs, g_pendNodes.missingMs(e, now));
      g_pendNodes = persist::Pending();
    }
    if (g_pendMsgs.active()) {
      g_msgs->ageLoaded(g_pendMsgs.loadMs, g_pendMsgs.missingMs(e, now));
      g_pendMsgs = persist::Pending();
    }
  }
  if (!storage::ok()) return;
  if (g_msgs->version() != g_msgsSeenVer) {
    g_msgsSeenVer = g_msgs->version();
    g_msgsChangedMs = now;
  }
  if (g_msgs->version() != g_msgsSavedVer && now - g_msgsChangedMs > 5000) saveMessages();
  if (g_nodes->count() < g_nodesSavedCount ||
      (g_radio.rxCount() != g_nodesSavedRx && now - g_nodesSavedMs > 300000))
    saveNodes();
}

static void reboot() {
  saveState();
  storage::flush();
  delay(100);
  ESP.restart();
}

// O Launcher (bmorcelli) fica numa partição de app à parte; o nosso firmware
// corre noutra. Para voltar a ele basta mudar a partição de arranque.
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

static int importChannelsFrom(const char* url, char* err, size_t cap) {
  int n = config::importChannelUrl(url, err, cap);
  if (n > 0) applyConfig();
  return n;
}

// Definições → "Importar canais do SD": /fielddeck/meshtastic/channels.txt com
// URLs de canais do Meshtastic e/ou linhas "Nome;PSK" (ver config::importChannelText).
static int importChannelsFromSd(char* err, size_t cap) {
  static char (&buf)[4096] = psram::cold<char[4096]>();
  if (!storage::readText(MD_SD_DIR "/channels.txt", buf, sizeof(buf))) {
    snprintf(err, cap, TR("Sem " MD_SD_DIR "/channels.txt", "No " MD_SD_DIR "/channels.txt"));
    return -1;
  }
  int n = config::importChannelText(buf, err, cap);
  if (n > 0) applyConfig();
  return n;
}

// ── chaves PKI (DMs cifradas de ponta a ponta) ──────────────────────────────
static bool setPrivateKey(const uint8_t key[32]) {
  if (g_mesh->hasKey() && memcmp(key, g_mesh->privateKey(), 32) == 0) return true;
  if (!g_mesh->setPrivateKey(key)) return false;
  config::savePrivateKey(g_mesh->privateKey());
  g_mesh->sendNodeInfo();  // os outros ficam a conhecer a chave nova
  return true;
}

static bool newKeys() {
  uint8_t r[32], priv[32], pub[32];
  for (int i = 0; i < 8; i++) {
    esp_fill_random(r, sizeof(r));
    if (pki::generate(priv, pub, r)) {
      memset(r, 0, sizeof(r));
      if (!g_mesh->setPrivateKey(priv)) return false;
      config::savePrivateKey(g_mesh->privateKey());
      return true;
    }
  }
  return false;
}

static void initKeys() {
  uint8_t k[32];
  if (config::loadPrivateKey(k) && g_mesh->setPrivateKey(k)) return;
  newKeys();
}

static bool exportKeys(char* msg, size_t cap) {
  char pub[48], priv[48], text[320];
  mesh::base64Encode(g_mesh->publicKey(), 32, pub, sizeof(pub));
  mesh::base64Encode(g_mesh->privateKey(), 32, priv, sizeof(priv));
  int n = snprintf(text, sizeof(text),
                   "# FieldDeck: chaves PKI do n\xC3\xB3 !%08x\n"
                   "# A chave privada \xC3\xA9 a identidade do n\xC3\xB3: guarde-a em s\xC3\xADtio seguro e apague-a do cart\xC3\xA3o.\n"
                   "public: %s\nprivate: %s\n",
                   unsigned(g_mesh->localNum()), pub, priv);
  memset(priv, 0, sizeof(priv));
  bool ok = storage::writeFile(MD_SD_DIR "/keys.txt", (const uint8_t*)text, size_t(n));
  memset(text, 0, sizeof(text));
  snprintf(msg, cap, ok ? TR("Chaves em " MD_SD_DIR "/keys.txt", "Keys in " MD_SD_DIR "/keys.txt") : TR("Erro a escrever no cart\xC3\xA3o", "SD card write error"));
  return ok;
}

// keys.txt (linha "private: …") ou só a chave em Base64, como a app Meshtastic a mostra.
static bool importKey(char* msg, size_t cap) {
  char buf[400];
  if (!storage::readText(MD_SD_DIR "/keys.txt", buf, sizeof(buf))) {
    snprintf(msg, cap, TR("Sem " MD_SD_DIR "/keys.txt", "No " MD_SD_DIR "/keys.txt"));
    return false;
  }
  const char* p = strstr(buf, "private:");
  p = p ? p + 8 : buf;
  while (*p == ' ' || *p == '\t') p++;
  char b64[64];
  size_t n = 0;
  while (*p && *p != '\r' && *p != '\n' && *p != ' ' && n < sizeof(b64) - 1) b64[n++] = *p++;
  b64[n] = 0;
  uint8_t key[32];
  const bool ok = mesh::base64Decode(b64, key, sizeof(key)) == 32 && setPrivateKey(key);
  memset(key, 0, sizeof(key));
  memset(buf, 0, sizeof(buf));
  snprintf(msg, cap, ok ? TR("Chave privada importada", "Private key imported") : TR("Chave inv\xC3\xA1lida (32 bytes em Base64)", "Invalid key (32 bytes in Base64)"));
  return ok;
}

// ── consola série (USB, 115200) ─────────────────────────────────────────────
// Para configurar e testar a partir do PC: url, send, dm, trace, nodes, info.
static void printInfo() {
  Serial.printf("node !%08x  %s  %.3f MHz %s %s  hop_limit %u  role %s\n", unsigned(g_mesh->localNum()),
                g_nodes->get(g_mesh->localNum())->longName, g_mesh->frequency(), g_mesh->region().name,
                g_mesh->preset().name, config::get().hopLimit, config::get().role ? "CLIENT_MUTE" : "CLIENT");
  for (int i = 0; i < MAX_CHANNELS; i++)
    if (config::get().channel[i].enabled)
      Serial.printf("  canal %d: %s (PSK %u bytes)\n", i, g_mesh->channelName(i), config::get().channel[i].pskLen);
  const GpsState& g = gps::state();
  Serial.printf("GPS %s fix=%d sats=%u %.5f,%.5f  bat %.2fV  SD %s  LoRa %s rx=%u crc=%u\n",
                g.present ? "ok" : "sem dados", g.fix, g.sats, g.lat, g.lon, power::voltage(),
                storage::ok() ? "ok" : "-", g_radio.ok() ? "ok" : "ERRO", unsigned(g_radio.rxCount()),
                unsigned(g_radio.crcErrors()));
}

static bool touchEnabled() { return touch::ok() && touch::enabled(); }

static void runCommand(char* line) {
  char* arg = strchr(line, ' ');
  if (arg) *arg++ = 0;
  else arg = line + strlen(line);
  char err[64];
  if (!strcmp(line, "info")) {
    printInfo();
  } else if (!strcmp(line, "touch")) {  // para acertar a orientação do ecrã tátil
    int16_t rx, ry;
    if (!touch::rawDebug(rx, ry)) Serial.println("ecr\xC3\xA3 t\xC3\xA1til n\xC3\xA3o encontrado");
    else Serial.printf("\xC3\xBAltimo toque em bruto x=%d y=%d \xE2\x86\x92 ecr\xC3\xA3 x=%d y=%d\n", rx, ry, ry, 239 - rx);
  } else if (!strcmp(line, "beep")) {
    sound::play(sound::TONE_DM);
  } else if (!strcmp(line, "nodes")) {
    for (size_t i = 0; i < g_nodes->count(); i++) {
      const Node& n = g_nodes->at(i);
      Serial.printf("!%08x %-5s %-24s snr %5.1f rssi %4d hops %2d heard %lus ago%s\n", unsigned(n.num), n.shortName,
                    n.longName, n.snr, n.rssi, n.hops, (unsigned long)((millis() - n.lastHeardMs) / 1000),
                    n.hasPos ? " pos" : "");
    }
  } else if (!strcmp(line, "send")) {  // send [canal] texto
    ConvKey k;
    if (arg[0] >= '0' && arg[0] <= '7' && arg[1] == ' ') { k.channel = int8_t(arg[0] - '0'); arg += 2; }
    Serial.println(g_mesh->sendText(k, arg) ? "na fila" : "erro");
  } else if (!strcmp(line, "dm")) {  // dm !a1b2c3d4 texto
    char* text = strchr(arg, ' ');
    uint32_t to;
    if (!text) { Serial.println("uso: dm !id texto"); return; }
    *text++ = 0;
    if (!mesh::parseNodeId(arg, to)) { Serial.println("id inv\xC3\xA1lido"); return; }
    ConvKey k;
    k.dm = true;
    k.peer = to;
    Serial.println(g_mesh->sendText(k, text) ? "na fila" : "erro");
  } else if (!strcmp(line, "trace")) {
    uint32_t to;
    if (!mesh::parseNodeId(arg, to)) { Serial.println("uso: trace !id"); return; }
    Serial.println(g_mesh->startTraceroute(to) ? "enviado (resultado no ecr\xC3\xA3)" : "espera 30 s");
  } else if (!strcmp(line, "url")) {
    int n = importChannelsFrom(arg, err, sizeof(err));
    if (n > 0) { Serial.printf("%d canais importados\n", n); printInfo(); }
    else Serial.println(err);
  } else if (!strcmp(line, "nodeinfo")) {
    g_mesh->sendNodeInfo();
    Serial.println("NodeInfo na fila");
  } else if (!strcmp(line, "save")) {
    saveState();
    Serial.printf("guardados %u n\xC3\xB3s e %u mensagens (hora %s)\n", unsigned(g_nodes->count()), unsigned(g_msgs->count()),
                  clk::trusted() ? "de confian\xC3\xA7" "a" : "desconhecida");
  } else if (!strcmp(line, "reboot")) {
    reboot();
  } else if (!strcmp(line, "launcher")) {
    if (!rebootToLauncher()) Serial.println("Launcher n\xC3\xA3o encontrado");
  } else {
    Serial.println("comandos: info | nodes | send [canal] texto | dm !id texto | trace !id | url <URL de canais> |"
                   " nodeinfo | save | touch | beep | reboot | launcher");
  }
}

static void serialConsole() {
  static char line[1200];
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

// ── app Meshtastic no telemóvel (Bluetooth) ────────────────────────────────
static void setSystemTime(uint32_t epoch) {
  timeval tv{time_t(epoch), 0};
  settimeofday(&tv, nullptr);
  clk::markTrusted();  // só o telemóvel chama isto
}
static uint32_t blePin() { return ble::settings().pin; }
static uint8_t bleState() { return uint8_t(ble::state()); }

static void bleName(char* out, size_t cap) {
  snprintf(out, cap, "FieldDeck_%04x", unsigned(g_mesh->localNum() & 0xFFFF));
}

static void setBle(bool on) {
  ble::settings().enabled = on;
  ble::saveSettings();
  if (on) {
    char name[24];
    bleName(name, sizeof(name));
    if (!ble::begin(name, ble::MESHTASTIC)) ui::toast(TR("Bluetooth: erro ao iniciar", "Bluetooth: start error"));
  } else {
    ble::setEnabled(false);
    g_phone->onDisconnect();
  }
}

static void newBlePin() { ble::resetPairing(); }

static void bleLoop() {
  if (ble::state() == ble::OFF) return;
  static uint8_t buf[PhoneApi::MAX_FRAME];
  size_t n;
  // Primeiro o "desligou": se o telemóvel já voltou, o pedido dele vem a seguir
  // e não pode ser apagado com o estado da ligação anterior.
  if (ble::takeDisconnected()) g_phone->onDisconnect();
  for (int i = 0; i < 4 && (n = ble::read(buf, sizeof(buf))) > 0; i++) g_phone->handleToRadio(buf, n);
  while (ble::fromRadioSpace() && (n = g_phone->getFromRadio(buf, sizeof(buf))) > 0) ble::pushFromRadio(buf, n);
  ble::setMore(g_phone->available());
  if (ble::takePairing()) {
    char t[48];
    snprintf(t, sizeof(t), "Bluetooth: PIN %06u", unsigned(ble::settings().pin));
    ui::toast(t);
  }
  if (ble::takeConnected()) ui::toast(TR("App ligada por Bluetooth", "App connected over Bluetooth"));
  if (ble::takeProbe()) g_phone->probe();
  {
    char l[100];
    bool any = false;
    while (ble::takeLog(l, sizeof(l))) {
      if (config::get().sdLog) { sdlog::bluetooth(l); any = true; }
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

static bool radioOk() { return g_radio.ok(); }
static bool sdOk() { return storage::ok(); }

template <typename T>
static T* psramNew() {
  void* p = heap_caps_malloc(sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = malloc(sizeof(T));
  return new (p) T();
}

// ── arranque ────────────────────────────────────────────────────────────────
void setup() {
  // Alimentação dos periféricos primeiro; o teclado (ESP32-C3) demora a arrancar.
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  Serial.begin(115200);
  clk::begin();

  // Todos os CS do barramento partilhado em alto antes de qualquer SPI.
  for (int cs : {PIN_TFT_CS, PIN_SD_CS, PIN_LORA_CS}) {
    pinMode(cs, OUTPUT);
    digitalWrite(cs, HIGH);
  }
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  config::load();
  nvspack::shrink(MD_MT_NVS_NS);  // formato antigo: liberta a NVS para os emparelhamentos
  tilenet::loadPrefs();  // mapa online e Wi-Fi: comuns a todas as apps
  g_nodes = psramNew<NodeDB>();
  g_msgs = psramNew<MessageStore>();
  g_nodes->setKeep(keepNode);
  g_metrics = psramNew<Metrics>();
  g_bot = psramNew<autom::Engine>();
  g_mesh = new Mesh(*g_nodes, *g_msgs, *g_metrics, *g_bot);
  PhoneHooks phoneHooks;
  phoneHooks.bye = ble::bye;
  phoneHooks.applyConfig = applyConfig;
  phoneHooks.reboot = reboot;
  phoneHooks.setTime = setSystemTime;
  phoneHooks.blePin = blePin;
  phoneHooks.setPrivateKey = setPrivateKey;
  phoneHooks.changedByApp = [] {
    Serial.println("app: definicoes alteradas e aplicadas");
    ui::toast(TR("Defini\xC3\xA7\xC3\xB5" "es alteradas pela app", "Settings changed by the app"));
  };
  phoneHooks.refusedApp = [] {
    Serial.println("app: definicoes iniciais recusadas");
    ui::toast(TR("Defini\xC3\xA7\xC3\xB5" "es iniciais da app recusadas", "Initial settings from the app refused"));
  };
  phoneHooks.firmwareVersion = "2.7.0.fielddeck-" FIELDDECK_VERSION;
  g_phone = new (heap_caps_malloc(sizeof(PhoneApi), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT))
      PhoneApi(*g_mesh, *g_nodes, phoneHooks);

  ui::Deps deps{g_mesh, g_nodes, g_msgs, g_metrics, g_bot, applyConfig, reboot, rebootToLauncher, importChannelsFromSd,
                radioOk, sdOk, bleState, setBle, blePin, newBlePin, touchEnabled, touch::setEnabled,
                newKeys, exportKeys, importKey};
  deps.spectrum = &spectrum();
  deps.scan = scanSet;
  deps.dutyHeld = [] { return g_radio.dutyHeld(); };
  deps.airInfo = [](AirInfo& a) { g_radio.airInfo(a); };
  ui::begin(deps);
  ui::splash(TR("Defini\xC3\xA7\xC3\xB5" "es carregadas", "Settings loaded"));
  ui::splashWait(400);

  // ID do nó como no Meshtastic: os últimos 4 bytes do MAC.
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  const uint32_t nodeNum = (uint32_t(mac[2]) << 24) | (uint32_t(mac[3]) << 16) | (uint32_t(mac[4]) << 8) | mac[5];
  char line[64];
  snprintf(line, sizeof(line), TR("N\xC3\xB3 !%08x", "Node !%08x"), unsigned(nodeNum));
  ui::splash(line);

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
  ui::splash(storage::begin() ? TR("Cart\xC3\xA3o SD OK", "SD card OK") : TR("Sem cart\xC3\xA3o SD", "No SD card"));
  gps::begin(config::get().gpsEnabled);

  g_mesh->begin(nodeNum, &g_meshRadio, localInfo);
  initKeys();
  ui::splash(g_mesh->hasKey() ? TR("Chaves PKI prontas", "PKI keys ready") : TR("Chaves PKI: erro", "PKI keys: error"));
  g_mesh->setPacketLogger(sdlog::packet);
  if (storage::ok()) {
    int nn = 0, nm = 0;
    loadState(nn, nm);
    snprintf(line, sizeof(line), TR("Do cart\xC3\xA3o: %d n\xC3\xB3s \xC2\xB7 %d mensagens%s", "From SD: %d nodes \xC2\xB7 %d messages%s"), nn > 0 ? nn : 0, nm > 0 ? nm : 0,
             nn < 0 || nm < 0 ? TR(" (antigo ignorado)", " (old file ignored)") : "");
    ui::splash(line);
  }
  rxpump::hook = [] { g_radio.service(); };  // SD e mapa: o rádio não fica à espera
  if (g_radio.begin(loraParams())) {
    snprintf(line, sizeof(line), "LoRa %.3f MHz %s %s", g_mesh->frequency(), g_mesh->region().name, g_mesh->preset().name);
  } else {
    snprintf(line, sizeof(line), TR("LoRa ERRO %d", "LoRa ERROR %d"), g_radio.lastError());
  }
  ui::splash(line);
  g_phone->begin();
  ble::loadSettings();
  if (ble::settings().enabled) {
    char name[24];
    bleName(name, sizeof(name));
    ui::splash(ble::begin(name, ble::MESHTASTIC) ? TR("Bluetooth: \xC3\xA0 espera da app", "Bluetooth: waiting for the app") : TR("Bluetooth: erro", "Bluetooth: error"));
  }
  Serial.printf("FieldDeck %s node !%08x %s\n", FIELDDECK_VERSION, unsigned(nodeNum), line);
  ui::splashDone();
}

void loop() {
  serialConsole();
  if (g_radio.scanning()) spectrum().tick(measureRssi, 12, millis());  // ~12 frequências por volta
  else g_radio.poll(onRadioPacket, mesh::HEADER_LEN);
  gps::poll();
  InputEvent ev;
  for (int i = 0; i < 4 && input::next(ev); i++) ui::handle(ev);
  touch::Report tr;
  if (touch::poll(tr)) {
    input::noteActivity();
    ui::touch(tr.n, tr.x, tr.y);
  }
  g_mesh->loop();
  bleLoop();
  persistLoop();
  power::update();
  ui::loop();
  delay(2);
}
