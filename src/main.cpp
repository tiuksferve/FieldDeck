// MeshDeck T-Deck — nó Meshtastic standalone para o LILYGO T-Deck Plus.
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
#include "app/platform.h"
#include "app/sdlog.h"
#include "app/tz.h"
#include "board.h"
#include "hw/ble.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/power.h"
#include "hw/sound.h"
#include "hw/radio.h"
#include "hw/storage.h"
#include "hw/touch.h"
#include "mesh/phoneapi.h"
#include "mesh/router.h"
#include "ui/ui.h"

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
  return p;
}

static void applyConfig() {
  config::save();
  g_mesh->applyConfig();
  gps::setEnabled(config::get().gpsEnabled);
  if (!g_radio.reconfigure(loraParams()))
    ui::toast("Erro ao configurar o LoRa");
}

static void reboot() {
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

// Definições → "Importar URL do SD": /meshdeck/meshtastic/channels.txt com o URL de
// canais do Meshtastic (o mesmo que a app ou o MeshDeckWeb mostram).
static int importChannelsFromSd(char* err, size_t cap) {
  static char buf[1200];
  if (!storage::readText(MD_SD_DIR "/channels.txt", buf, sizeof(buf))) {
    snprintf(err, cap, "Sem " MD_SD_DIR "/channels.txt");
    return -1;
  }
  return importChannelsFrom(buf, err, cap);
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
  } else if (!strcmp(line, "reboot")) {
    reboot();
  } else if (!strcmp(line, "launcher")) {
    if (!rebootToLauncher()) Serial.println("Launcher n\xC3\xA3o encontrado");
  } else {
    Serial.println("comandos: info | nodes | send [canal] texto | dm !id texto | trace !id | url <URL de canais> |"
                   " nodeinfo | touch | beep | reboot | launcher");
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
}
static uint32_t blePin() { return ble::settings().pin; }
static uint8_t bleState() { return uint8_t(ble::state()); }

static void bleName(char* out, size_t cap) {
  snprintf(out, cap, "MeshDeck_%04x", unsigned(g_mesh->localNum() & 0xFFFF));
}

static void setBle(bool on) {
  ble::settings().enabled = on;
  ble::saveSettings();
  if (on) {
    char name[24];
    bleName(name, sizeof(name));
    if (!ble::begin(name, ble::MESHTASTIC)) ui::toast("Bluetooth: erro ao iniciar");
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
  for (int i = 0; i < 4 && (n = ble::read(buf, sizeof(buf))) > 0; i++) g_phone->handleToRadio(buf, n);
  while (ble::fromRadioSpace() && (n = g_phone->getFromRadio(buf, sizeof(buf))) > 0) ble::pushFromRadio(buf, n);
  if (ble::takeDisconnected()) g_phone->onDisconnect();
  if (ble::takePairing()) {
    char t[48];
    snprintf(t, sizeof(t), "Bluetooth: PIN %06u", unsigned(ble::settings().pin));
    ui::toast(t);
  }
  if (ble::takeConnected()) ui::toast("App ligada por Bluetooth");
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

  // Todos os CS do barramento partilhado em alto antes de qualquer SPI.
  for (int cs : {PIN_TFT_CS, PIN_SD_CS, PIN_LORA_CS}) {
    pinMode(cs, OUTPUT);
    digitalWrite(cs, HIGH);
  }
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  config::load();
  g_nodes = psramNew<NodeDB>();
  g_msgs = psramNew<MessageStore>();
  g_metrics = psramNew<Metrics>();
  g_bot = psramNew<autom::Engine>();
  g_mesh = new Mesh(*g_nodes, *g_msgs, *g_metrics, *g_bot);
  PhoneHooks phoneHooks;
  phoneHooks.applyConfig = applyConfig;
  phoneHooks.reboot = reboot;
  phoneHooks.setTime = setSystemTime;
  phoneHooks.blePin = blePin;
  phoneHooks.firmwareVersion = "2.7.0.meshdeck-" MESHDECK_VERSION;
  g_phone = new (heap_caps_malloc(sizeof(PhoneApi), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT))
      PhoneApi(*g_mesh, *g_nodes, phoneHooks);

  ui::Deps deps{g_mesh, g_nodes, g_msgs, g_metrics, g_bot, applyConfig, reboot, rebootToLauncher, importChannelsFromSd,
                radioOk, sdOk, bleState, setBle, blePin, newBlePin, touchEnabled, touch::setEnabled};
  ui::begin(deps);
  ui::splash("Defini\xC3\xA7\xC3\xB5" "es carregadas");
  delay(400);

  // ID do nó como no Meshtastic: os últimos 4 bytes do MAC.
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  const uint32_t nodeNum = (uint32_t(mac[2]) << 24) | (uint32_t(mac[3]) << 16) | (uint32_t(mac[4]) << 8) | mac[5];
  char line[64];
  snprintf(line, sizeof(line), "N\xC3\xB3 !%08x", unsigned(nodeNum));
  ui::splash(line);

  power::begin();
  ui::splash(input::begin() ? "Teclado OK" : "Teclado n\xC3\xA3o responde (0x55)");
  touch::loadSettings();
  sound::loadSettings();
  {
    const bool tp = touch::begin(), snd = sound::begin();
    char l[80];
    snprintf(l, sizeof(l), "Ecr\xC3\xA3 t\xC3\xA1til %s \xC2\xB7 som %s", tp ? "OK" : "n\xC3\xA3o encontrado", snd ? "OK" : "erro");
    ui::splash(l);
  }
  ui::splash(storage::begin() ? "Cart\xC3\xA3o SD OK" : "Sem cart\xC3\xA3o SD");
  gps::begin(config::get().gpsEnabled);

  g_mesh->begin(nodeNum, &g_meshRadio, localInfo);
  g_mesh->setPacketLogger(sdlog::packet);
  if (g_radio.begin(loraParams())) {
    snprintf(line, sizeof(line), "LoRa %.3f MHz %s %s", g_mesh->frequency(), g_mesh->region().name, g_mesh->preset().name);
  } else {
    snprintf(line, sizeof(line), "LoRa ERRO %d", g_radio.lastError());
  }
  ui::splash(line);
  g_phone->begin();
  ble::loadSettings();
  if (ble::settings().enabled) {
    char name[24];
    bleName(name, sizeof(name));
    ui::splash(ble::begin(name, ble::MESHTASTIC) ? "Bluetooth: \xC3\xA0 espera da app" : "Bluetooth: erro");
  }
  Serial.printf("MeshDeck %s node !%08x %s\n", MESHDECK_VERSION, unsigned(nodeNum), line);
  delay(800);
}

void loop() {
  serialConsole();
  g_radio.poll(onRadioPacket, mesh::HEADER_LEN);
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
  power::update();
  ui::loop();
  delay(2);
}
