// screenshots — desenha o ui.cpp verdadeiro no Linux e grava PNGs dos ecrãs.
//
// Uma rede fictícia (nomes e posições inventados) envia pacotes Meshtastic
// reais, cifrados, ao router do firmware; o ecrã é um sprite LovyanGFX em
// memória. Uso: make -C tests/host screenshots  →  tests/host/sim/out/*.png
#include "air_demo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include <deque>
#include <string>
#include <vector>

#include "app/automations.h"
#include "app/config.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "app/platform.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/power.h"
#include "hw/storage.h"
#include "hw/tilenet.h"
#include "mesh/pb.h"
#include "mesh/pki.h"
#include "mesh/router.h"
#include "ui/display.h"
#include "hw/sound.h"
#include "ui/ui.h"
#include "app/spectrum.h"
#include "fake_spectrum.h"

// Linhas do arranque nas capturas em inglês (FIELDDECK_LANG_EN=1).
#define SL(pt, en) (getenv("FIELDDECK_LANG_EN") ? (en) : (pt))

using namespace mesh;

// ── relógio e plataforma ────────────────────────────────────────────────────
uint32_t g_simMs = 1000;
static const uint32_t EPOCH0 = 1797757200;  // 20/12/2026 09:00 UTC
static uint32_t g_rng = 0x9E3779B9;
bool input::next(InputEvent&) { return false; }  // sem teclado no simulador
uint32_t platform::millis32() { return g_simMs; }
uint32_t platform::epoch() { return EPOCH0 + g_simMs / 1000; }
uint32_t platform::random32() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}
int16_t platform::tzOffsetMin() { return config::get().tzMin; }
static float frand(float a, float b) { return a + (b - a) * float(platform::random32() % 10000) / 10000.f; }

// ── hardware falso ──────────────────────────────────────────────────────────
static const double MY_LAT = 38.7139, MY_LON = -9.1394;  // centro de Lisboa (fictício)
static GpsState g_gps;
const GpsState& gps::state() { return g_gps; }
int power::percent() { return 78; }
float power::voltage() { return 3.97f; }
uint32_t input::lastActivityMs() { return g_simMs; }
void input::keyboardLight(bool) {}
void input::noteActivity() {}
// Som: conta os avisos em vez de tocar.
static sound::Settings g_snd;
static int g_tones[5] = {0, 0, 0, 0, 0};
sound::Settings& sound::settings() { return g_snd; }
void sound::saveSettings() {}
void sound::play(sound::Tone t) { g_tones[t]++; }
LGFX_TDeck* LGFX_TDeck::instance = nullptr;

// Cartão SD falso: FIELDDECK_SD aponta para uma pasta com maps/{z}/{x}/{y}.jpg.
static std::string g_sdRoot;
static bool g_sdMaps = true;
bool storage::ok() { return true; }
bool storage::exists(const char* path) {
  if (!g_sdMaps || g_sdRoot.empty()) return false;
  struct stat st;
  return stat((g_sdRoot + path).c_str(), &st) == 0;
}
size_t storage::readFile(const char* path, uint8_t* out, size_t cap) {
  if (!g_sdMaps || g_sdRoot.empty()) return 0;
  FILE* f = fopen((g_sdRoot + path).c_str(), "rb");
  if (!f) return 0;
  size_t n = fread(out, 1, cap, f);
  fclose(f);
  return n;
}

static void localInfo(LocalInfo& li) {
  li.hasPos = true;
  li.latI = int32_t(lround(g_gps.lat * 1e7));
  li.lonI = int32_t(lround(g_gps.lon * 1e7));
  li.hasAlt = true;
  li.alt = 74;
  li.sats = g_gps.sats;
  li.pdop = 110;
  li.batteryPct = power::percent();
  li.voltage = power::voltage();
}

// ── a rede fictícia ─────────────────────────────────────────────────────────
static const uint32_t ME = 0x7bda3c2e;
struct Peer {
  uint32_t num;
  const char* longName;
  const char* shortName;
  uint8_t hw, role;  // role: 0 CLIENT, 2 ROUTER, …
  double lat, lon;
  int hops;
  float snr;
  int16_t rssi;
  bool user;  // envia NodeInfo
  int battery;
};
static Peer peers[] = {
    {0x3a91c7e2, "Monsanto Repetidor", "MONS", 43, 2, 38.7287, -9.1885, 0, 9.5f, -78, true, 101},
    {0x55e0a1b4, "Base Almada", "ALMD", 9, 0, 38.6790, -9.1569, 0, 4.25f, -96, true, 92},
    {0xc41f0d77, "Rui Heltec V3", "RUI", 43, 0, 38.7480, -9.1050, 1, 1.75f, -104, true, 64},
    {0x9b2e6f10, "Ana Carro", "ANA", 50, 0, 38.7010, -9.2600, 1, -2.5f, -109, true, 88},
    {0x2d7c8e41, "Cascais Norte", "CSC", 25, 0, 38.7300, -9.4200, 0, -6.75f, -118, true, 71},
    {0x8f03b5a9, "Sintra Serra", "SNT1", 39, 2, 38.7880, -9.3900, 2, 3.0f, -101, true, 100},
    {0x61aa4d02, "Estacao Meteo Oeiras", "WX01", 43, 6, 38.6920, -9.3100, 1, 0.5f, -107, true, 101},
    {0xe5c27b38, "Setubal Gateway", "STB", 43, 0, 38.5244, -8.8882, 3, -4.0f, -112, true, 100},
    {0x14b8e9cd, "Barreiro Solar", "BRS", 39, 2, 38.6630, -9.0720, 1, 2.25f, -103, true, 98},
    {0xa1b2c3d4, "", "", 0, 0, 0, 0, 2, -1.0f, -110, false, -1},
};
static const int NPEERS = sizeof(peers) / sizeof(peers[0]);
static Peer* peer(uint32_t num) {
  for (Peer& p : peers)
    if (p.num == num) return &p;
  return nullptr;
}

static NodeDB g_db;
static MessageStore g_msgs;
static Metrics g_metrics;
static autom::Engine g_bot;
static Mesh* g_mesh;
static ChannelKey g_keys[MAX_CHANNELS];
static uint8_t g_hash[MAX_CHANNELS];

struct Pending {
  uint32_t atMs;
  std::vector<uint8_t> pkt;
  float snr;
  int16_t rssi;
};
static std::deque<Pending> g_pending;

static void computeKeys() {
  const Config& c = config::get();
  for (int i = 0; i < MAX_CHANNELS; i++) {
    expandPsk(c.channel[i].psk, c.channel[i].pskLen, g_keys[i]);
    g_hash[i] = channelHash(g_mesh->channelName(i), g_keys[i]);
  }
}

static std::vector<uint8_t> build(uint32_t from, uint32_t to, const Data& d, int hops, int ch, bool wantAck = false,
                                  uint32_t id = 0, uint8_t hopStart = 3, bool mqtt = false) {
  Header h;
  h.from = from;
  h.to = to;
  h.id = id ? id : platform::random32();
  h.hopStart = hopStart;
  h.hopLimit = uint8_t(hopStart - hops);
  h.wantAck = wantAck;
  h.viaMqtt = mqtt;
  h.channelHash = g_hash[ch];
  h.relayNode = hops ? uint8_t(peers[0].num & 0xFF) : uint8_t(from & 0xFF);
  std::vector<uint8_t> out(MAX_PACKET);
  packHeader(h, out.data());
  size_t n = encodeData(d, out.data() + HEADER_LEN, MAX_PAYLOAD);
  cryptPayload(g_keys[ch], from, h.id, out.data() + HEADER_LEN, n);
  out.resize(HEADER_LEN + n);
  return out;
}

static void deliver(const std::vector<uint8_t>& pkt, float snr, int16_t rssi) {
  g_mesh->onReceive(pkt.data(), pkt.size(), snr, rssi);
}

static void later(uint32_t inMs, std::vector<uint8_t> pkt, float snr, int16_t rssi) {
  g_pending.push_back({g_simMs + inMs, std::move(pkt), snr, rssi});
}

static float jitter(const Peer& p) { return p.snr + frand(-1.5f, 1.5f); }

static void sendFrom(Peer& p, uint32_t to, const Data& d, int ch = 0, bool wantAck = false, uint32_t id = 0,
                     bool mqtt = false) {
  deliver(build(p.num, to, d, p.hops, ch, wantAck, id, p.hops > 3 ? p.hops : 3, mqtt), jitter(p),
          int16_t(p.rssi + int(frand(-3, 3))));
}

static uint32_t sendText(Peer& p, const char* text, int ch = 0, uint32_t to = BROADCAST, uint32_t replyId = 0) {
  Data d;
  d.portnum = PORT_TEXT;
  d.payloadLen = uint16_t(strlen(text));
  memcpy(d.payload, text, d.payloadLen);
  d.replyId = replyId;
  uint32_t id = platform::random32();
  sendFrom(p, to, d, ch, to != BROADCAST, id);
  return id;
}

static void sendUser(Peer& p) {
  User u;
  nodeIdString(p.num, u.id);
  snprintf(u.longName, sizeof(u.longName), "%s", p.longName);
  snprintf(u.shortName, sizeof(u.shortName), "%s", p.shortName);
  u.hwModel = p.hw;
  u.role = p.role;
  Data d;
  d.portnum = PORT_NODEINFO;
  d.payloadLen = uint16_t(encodeUser(u, d.payload, sizeof(d.payload)));
  sendFrom(p, BROADCAST, d);
}

static void sendPos(Peer& p) {
  Position pos;
  pos.hasLatLon = true;
  pos.latI = int32_t(lround(p.lat * 1e7));
  pos.lonI = int32_t(lround(p.lon * 1e7));
  pos.hasAltitude = true;
  pos.altitude = int32_t(20 + (p.num % 300));
  pos.time = platform::epoch();
  pos.satsInView = 6 + p.num % 7;
  pos.precisionBits = 32;
  Data d;
  d.portnum = PORT_POSITION;
  d.payloadLen = uint16_t(encodePosition(pos, d.payload, sizeof(d.payload)));
  sendFrom(p, BROADCAST, d);
}

static void sendTelem(Peer& p) {
  Telemetry t;
  t.time = platform::epoch();
  t.kind = Telemetry::DEVICE;
  t.device.hasBattery = p.battery >= 0;
  t.device.batteryLevel = uint32_t(p.battery);
  t.device.hasVoltage = true;
  t.device.voltage = p.battery == 101 ? 4.95f : 3.5f + 0.007f * float(p.battery);
  t.device.hasChUtil = t.device.hasAirTx = t.device.hasUptime = true;
  t.device.channelUtilization = frand(6, 19);
  t.device.airUtilTx = frand(0.3f, 2.4f);
  t.device.uptimeSeconds = 3600 * (5 + p.num % 90) + g_simMs / 1000;
  Data d;
  d.portnum = PORT_TELEMETRY;
  d.payloadLen = uint16_t(encodeTelemetry(t, d.payload, sizeof(d.payload)));
  sendFrom(p, BROADCAST, d);
  if (p.role == 6 || p.num == peers[0].num) {  // sensores
    Telemetry e;
    e.time = platform::epoch();
    e.kind = Telemetry::ENVIRONMENT;
    e.env.hasTemp = e.env.hasHum = e.env.hasPress = true;
    e.env.temperature = frand(12.5f, 14.5f);
    e.env.humidity = frand(68, 79);
    e.env.pressure = frand(1017, 1021);
    d.payloadLen = uint16_t(encodeTelemetry(e, d.payload, sizeof(d.payload)));
    sendFrom(p, BROADCAST, d);
  }
}

static void sendNeighbors(Peer& p, std::initializer_list<std::pair<uint32_t, float>> nb) {
  Data d;
  d.portnum = PORT_NEIGHBORINFO;
  pb::Writer w(d.payload, sizeof(d.payload));
  w.u32(1, p.num);
  w.u32(2, p.num);
  w.u32(3, 900);
  for (auto& n : nb) {
    uint8_t sub[32];
    pb::Writer s(sub, sizeof(sub));
    s.u32(1, n.first);
    s.f32(2, n.second);
    w.bytes(4, sub, s.size());
  }
  d.payloadLen = uint16_t(w.size());
  sendFrom(p, BROADCAST, d);
}

// O que o T-Deck transmite: a rede responde como responderia no ar.
struct SimRadio : RadioIface {
  bool transmit(const uint8_t* buf, size_t len) override {
    Header h;
    if (!unpackHeader(buf, len, h) || h.from != ME) return true;
    int ch = -1;
    for (int i = 0; i < MAX_CHANNELS; i++)
      if (config::get().channel[i].enabled && g_hash[i] == h.channelHash) { ch = i; break; }
    if (ch < 0) return true;
    std::vector<uint8_t> plain(buf + HEADER_LEN, buf + len);
    cryptPayload(g_keys[ch], h.from, h.id, plain.data(), plain.size());
    Data d;
    if (!decodeData(plain.data(), plain.size(), d)) return true;
    if (h.to == BROADCAST) {
      // Monsanto retransmite: eco do nosso próprio pacote = "retransmitida".
      std::vector<uint8_t> echo(buf, buf + len);
      Header eh = h;
      eh.hopLimit = uint8_t(h.hopLimit - 1);
      eh.relayNode = uint8_t(peers[0].num & 0xFF);
      packHeader(eh, echo.data());
      later(1800, echo, 8.75f, -80);
      return true;
    }
    Peer* p = peer(h.to);
    if (!p || !p->user) return true;
    if (d.portnum == PORT_TRACEROUTE && d.wantResponse) {
      RouteDiscovery rd;
      rd.route[0] = peers[0].num;
      rd.route[1] = peers[8].num;
      rd.routeLen = 2;
      rd.snrTowards[0] = int8_t(9.25f * 4);
      rd.snrTowards[1] = int8_t(5.5f * 4);
      rd.snrTowards[2] = int8_t(2.75f * 4);
      rd.snrTowardsLen = 3;
      rd.routeBack[0] = peers[8].num;
      rd.routeBack[1] = peers[0].num;
      rd.routeBackLen = 2;
      rd.snrBack[0] = int8_t(3.5f * 4);
      rd.snrBack[1] = int8_t(6.0f * 4);
      rd.snrBackLen = 2;
      Data r;
      r.portnum = PORT_TRACEROUTE;
      r.requestId = h.id;
      r.payloadLen = uint16_t(encodeRouteDiscovery(rd, r.payload, sizeof(r.payload)));
      later(4200, build(p->num, ME, r, 2, ch), 9.0f, -79);
    } else if (h.wantAck) {
      Data r;
      r.portnum = PORT_ROUTING;
      r.requestId = h.id;
      r.payloadLen = uint16_t(encodeRoutingAck(0, r.payload, sizeof(r.payload)));
      later(2600 + p->hops * 900, build(p->num, ME, r, p->hops, ch), jitter(*p), p->rssi);
    }
    return true;
  }
};
static SimRadio g_radio;

static spec::Spectrum g_spec;
static bool g_scanning = false;
static float simRssi(float mhz) { return simBandRssi(mhz, g_simMs); }

static void step(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 50) {
    g_simMs += 50;
    for (int k = 0; g_scanning && k < 5; k++) g_spec.tick(simRssi, 12, g_simMs - 40 + uint32_t(k) * 10);
    while (!g_pending.empty() && g_pending.front().atMs <= g_simMs) {
      Pending p = g_pending.front();
      g_pending.pop_front();
      deliver(p.pkt, p.snr, p.rssi);
    }
    g_mesh->loop();
  }
}

// Tráfego de fundo: posições, telemetria e NodeInfo a intervalos irregulares.
static void background(uint32_t ms) {
  const uint32_t end = g_simMs + ms;
  while (g_simMs < end) {
    step(5000);
    for (Peer& p : peers) {
      uint32_t r = platform::random32() % 1000;
      if (r < 6) sendPos(p);
      else if (r < 11 && p.user) sendTelem(p);
      else if (r < 12 && p.user) sendUser(p);
      else if (r < 15 && !p.user) {  // nó sem NodeInfo: só telemetria
        sendTelem(p);
      }
    }
    // A Ana anda de carro.
    peers[3].lat += 0.000004;
    peers[3].lon += 0.000011;
  }
}

// FIELDDECK_FULL_DAY=1: junta às métricas as 24 h anteriores de uma rede fictícia com movimento de dia e
// pouco à noite, para os gráficos aparecerem cheios (capturas das brochuras).
static float gauss() {
  float s = 0;
  for (int i = 0; i < 12; i++) s += float(platform::random32() % 10000) / 10000.f;
  return s - 6;
}
static float dayLoad(uint32_t ms) {  // 0,25 de madrugada … 1 ao fim da tarde
  const float h = fmodf(9.0f + ms / 3600000.0f, 24.0f);  // EPOCH0 é às 09:00
  return 0.25f + 0.75f * powf(0.5f + 0.5f * cosf((h - 17.5f) * 3.14159f / 12), 1.3f);
}
static void fullDay() {
  static const uint16_t ports[] = {3, 3, 3, 3, 3, 67, 67, 67, 67, 4, 4, 1, 1, 71, 70, 5};
  static const uint8_t hopsOf[] = {0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 3, 3, 4};
  static const int relays[] = {0, 0, 0, 0, 1, 1, 8, 8, 5, 4};
  const uint32_t now = g_simMs, H = 3600000;
  for (int ago = 23; ago >= 0; ago--) {
    const uint32_t from = (now / H - ago) * H, len = ago ? H : now % H;
    const int n = ago < 6 ? 6 : int(95 * dayLoad(from)) + platform::random32() % 12;  // as últimas já têm a rede simulada
    for (int i = 0; i < n; i++) {
      const uint32_t t = from + uint64_t(len) * i / n;
      const int hops = hopsOf[platform::random32() % sizeof(hopsOf)];
      const float snr = std::min(11.5f, std::max(-19.5f, 2.5f - hops * 1.2f + 4.6f * gauss()));
      g_metrics.onRx(t, 500 + platform::random32() % 700, snr, int16_t(-99 + 2.3f * snr + 6 * gauss()), hops,
                     uint8_t(3 - std::min(hops, 3)), false, true, ports[platform::random32() % 16],
                     hops ? uint8_t(peers[relays[platform::random32() % 10]].num) : 0);
      if (i % 2 == 0) g_metrics.onTx(t, 900 + platform::random32() % 900, true);
      if (i % 9 == 0) g_metrics.onDuplicate(t);
    }
  }
  for (int i = 0; i < CHUTIL_SAMPLES; i++)
    g_metrics.chutil[i] = std::max(0.4f, 15.0f * dayLoad(now - uint32_t(CHUTIL_SAMPLES - 1 - i) * 600000) + 2.2f * gauss());
  g_metrics.chutilHead = 0;
  g_metrics.chutilCount = CHUTIL_SAMPLES;
  for (int i = 0; i < 18; i++) {
    g_metrics.onDmSent();
    g_metrics.onDmResult(i != 7, 1400 + platform::random32() % 3800);
  }
}

// ── ecrã → PNG ──────────────────────────────────────────────────────────────
static void putU32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 3; i >= 0; i--) v.push_back(uint8_t(x >> (8 * i)));
}
static void chunk(FILE* f, const char* type, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> c;
  putU32(c, uint32_t(data.size()));
  c.insert(c.end(), type, type + 4);
  c.insert(c.end(), data.begin(), data.end());
  uint32_t crc = uint32_t(crc32(0, c.data() + 4, uInt(c.size() - 4)));
  putU32(c, crc);
  fwrite(c.data(), 1, c.size(), f);
}

static int g_shot = 0;
static void savePng(const char* name, int scale = 2) {
  LGFX_TDeck* s = LGFX_TDeck::instance;
  const int w = s->width(), h = s->height();
  std::vector<uint8_t> rgb(size_t(w) * h * 3);
  s->readRectRGB(0, 0, w, h, rgb.data());
  const int W = w * scale, H = h * scale;
  std::vector<uint8_t> raw;
  raw.reserve(size_t(H) * (W * 3 + 1));
  for (int y = 0; y < H; y++) {
    raw.push_back(0);
    for (int x = 0; x < W; x++) {
      const uint8_t* px = &rgb[(size_t(y / scale) * w + x / scale) * 3];
      raw.insert(raw.end(), px, px + 3);
    }
  }
  uLongf zn = compressBound(uLong(raw.size()));
  std::vector<uint8_t> z(zn);
  compress2(z.data(), &zn, raw.data(), uLong(raw.size()), 9);
  z.resize(zn);
  char path[128];
  snprintf(path, sizeof(path), "out/%02d-%s.png", ++g_shot, name);
  FILE* f = fopen(path, "wb");
  if (!f) { perror(path); exit(1); }
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ihdr;
  putU32(ihdr, uint32_t(W));
  putU32(ihdr, uint32_t(H));
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
  chunk(f, "IHDR", ihdr);
  chunk(f, "IDAT", z);
  chunk(f, "IEND", {});
  fclose(f);
  printf("%s\n", path);
}

static void key(char k) {
  InputEvent e;
  e.kind = IN_KEY;
  e.key = k;
  ui::handle(e);
}
static void press(InputKind k, int times = 1) {
  for (int i = 0; i < times; i++) {
    InputEvent e;
    e.kind = k;
    ui::handle(e);
  }
}
static void type(const char* s) {
  for (; *s; s++) key(*s);
}
static void draw() {
  step(1200);
  ui::loop();
  for (int i = 0; i < 60 && ui::animating(); i++) {  // as listas acabam de deslizar
    g_simMs += 33;
    ui::loop();
  }
}
static uint8_t g_bleState = 0;

static void layoutProbe() { ui::layoutProbe(); }  // a ajuda deste ecrã: textos cortados?
static void shot(const char* name) {
  draw();
  savePng(name);
  layoutProbe();
}

// Toques simulados: passam pelo mesmo caminho que o GT911 (ui::touch → gestos).
static void tap(int x, int y) {
  draw();  // as zonas tocáveis são as do último ecrã desenhado
  int16_t xs[1] = {int16_t(x)}, ys[1] = {int16_t(y)};
  ui::touch(1, xs, ys);
  g_simMs += 40;
  ui::touch(0, xs, ys);
  g_simMs += 400;  // não juntar ao toque seguinte (duplo toque)
}
// Arrastar e parar o dedo antes de largar (sem inércia).
static void dragStop(int x0, int y0, int x1, int y1, int steps = 12) {
  draw();
  int16_t xs[1], ys[1];
  for (int i = 0; i <= steps; i++) {
    xs[0] = int16_t(x0 + (x1 - x0) * i / steps);
    ys[0] = int16_t(y0 + (y1 - y0) * i / steps);
    ui::touch(1, xs, ys);
    g_simMs += 16;
  }
  g_simMs += 200;  // parado
  ui::touch(1, xs, ys);
  ui::touch(0, nullptr, nullptr);
  g_simMs += 400;
}
static void drag(int x0, int y0, int x1, int y1, int steps = 12) {
  draw();
  for (int i = 0; i <= steps; i++) {
    int16_t xs[1] = {int16_t(x0 + (x1 - x0) * i / steps)}, ys[1] = {int16_t(y0 + (y1 - y0) * i / steps)};
    ui::touch(1, xs, ys);
    g_simMs += 16;
  }
  ui::touch(0, nullptr, nullptr);
  g_simMs += 400;
}
static int g_checkFail = 0;
static void check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "OK:" : "FALHOU:", what);
  if (!ok) g_checkFail++;
}

static bool isFavSim(uint32_t n) { return config::get().isFavorite(n); }
static void selectNode(uint32_t num) {
  static uint16_t order[MAX_NODES];
  size_t n = g_db.sorted(order, MAX_NODES, NodeDB::BY_LAST_HEARD, isFavSim, g_gps.lat, g_gps.lon, true);
  key('1');
  key(0x08);
  press(IN_UP, MAX_NODES);
  for (size_t i = 0; i < n; i++) {
    if (g_db.at(order[i]).num == num) break;
    press(IN_DOWN);
  }
}
static void openDm(uint32_t num) {
  ConvKey list[32];
  size_t n = g_msgs.conversations(list, 32, ME);
  key('2');
  press(IN_UP, 40);
  int idx = 2;  // dois canais activos
  for (size_t i = 0; i < n; i++) {
    if (!list[i].dm) continue;
    if (list[i].peer == num) break;
    idx++;
  }
  press(IN_DOWN, idx);
  press(IN_CLICK);
}

// ── main ────────────────────────────────────────────────────────────────────
int main() {
  mkdir("out", 0755);
  if (const char* sd = getenv("FIELDDECK_SD")) g_sdRoot = sd;
  const bool day = getenv("FIELDDECK_FULL_DAY") != nullptr;
  if (day) g_simMs += 24UL * 3600 * 1000;
  config::reset();
  Config& c = config::get();
  snprintf(c.longName, sizeof(c.longName), "CT7BRA T-Deck");
  snprintf(c.shortName, sizeof(c.shortName), "BRA");
  c.isLicensed = false;
  // Canal 1 privado de demonstração, com uma chave aleatória.
  c.channel[1].enabled = true;
  snprintf(c.channel[1].name, sizeof(c.channel[1].name), "Teste");
  c.channel[1].pskLen = 16;
  for (int i = 0; i < 16; i++) c.channel[1].psk[i] = uint8_t(platform::random32());
  c.channel[1].positionPrecision = 0;
  c.automations.enabled = true;
  c.automations.channelMask = 0;
  c.tzMin = 0;
  c.favorites[0] = peers[0].num;
  c.lang = getenv("FIELDDECK_LANG_EN") ? 1 : 0;  // capturas em inglês ou português
  c.favorites[1] = peers[2].num;

  g_gps.present = g_gps.fix = true;
  g_gps.lat = MY_LAT;
  g_gps.lon = MY_LON;
  g_gps.altM = 74;
  g_gps.hasAlt = true;
  g_gps.sats = 11;
  g_gps.hdop = 1.1f;
  g_gps.fixAgeMs = 800;
  g_gps.baud = 38400;
  g_gps.timeSet = true;

  static Mesh mesh(g_db, g_msgs, g_metrics, g_bot);
  g_mesh = &mesh;
  mesh.begin(ME, &g_radio, localInfo);
  computeKeys();

  ui::Deps deps{};
  deps.mesh = &mesh;
  deps.nodes = &g_db;
  deps.msgs = &g_msgs;
  deps.metrics = &g_metrics;
  deps.bot = &g_bot;
  deps.applyConfig = [] { g_mesh->applyConfig(); computeKeys(); };
  deps.reboot = [] {};
  deps.rebootToLauncher = [] { return true; };
  deps.importChannels = [](char* err, size_t cap) { snprintf(err, cap, "-"); return -1; };
  deps.radioOk = [] { return true; };
  deps.sdOk = [] { return true; };
  deps.bleState = [] { return g_bleState; };
  deps.blePin = [] { return uint32_t(482915); };  // PIN de exemplo (no T-Deck é aleatório)
  deps.touchEnabled = [] { return true; };
  deps.airInfo = demoAir;
  deps.dutyHeld = [] { return g_airFull; };
  deps.spectrum = &g_spec;
  deps.scan = [](bool on) { g_scanning = on; return on; };
  ui::begin(deps);

  // Arranque.
  ui::splash(SL("Defini\xC3\xA7\xC3\xB5" "es carregadas", "Settings loaded"));
  ui::splash(SL("PSRAM 8 MB \xC2\xB7 n\xC3\xB3 !7bda3c2e", "PSRAM 8 MB \xC2\xB7 node !7bda3c2e"));
  ui::splash(SL("Teclado OK \xC2\xB7 trackball OK", "Keyboard OK \xC2\xB7 trackball OK"));
  ui::splash(SL("Cart\xC3\xA3o SD OK (/fielddeck/meshtastic)", "SD card OK (/fielddeck/meshtastic)"));
  ui::splash(SL("GPS: u-blox a 38400 baud", "GPS: u-blox at 38400 baud"));
  ui::splash("LoRa SX1262: 869.525 MHz EU_868 LongFast");
  ui::splash(SL("Pronto.", "Ready."));
  {  // animação de arranque: o quadro final; BOOT_FRAMES=1 grava também os quadros todos (para um GIF)
    const uint32_t t0 = g_simMs;
    if (getenv("BOOT_FRAMES")) {
      const int keep = g_shot;
      for (int i = 0; i <= 80; i++) {
        g_simMs = t0 + uint32_t(i) * 66;
        ui::splashRedraw();
        char n[16];
        snprintf(n, sizeof(n), "boot-%03d", i);
        savePng(n, 1);
        g_shot = keep;
      }
    }
    g_simMs = t0 + 4600;
    ui::splashRedraw();
    g_simMs = t0;
  }
  savePng("arranque");

  // Algumas horas de rede para encher a lista de nós e as métricas.
  for (Peer& p : peers) {
    if (p.user) sendUser(p);
    step(700);
  }
  for (int i = 0; i < NPEERS; i++) if (peers[i].lat != 0) sendPos(peers[i]);
  background(3UL * 3600 * 1000);
  sendNeighbors(peers[0], {{peers[1].num, 6.5f}, {peers[8].num, 5.5f}, {peers[5].num, 1.25f}, {ME, 8.75f}});
  sendNeighbors(peers[8], {{peers[0].num, 5.0f}, {peers[7].num, -3.25f}, {peers[1].num, 7.0f}});
  background(2UL * 3600 * 1000);
  for (Peer& p : peers) if (p.lat != 0) sendPos(p);
  for (Peer& p : peers) if (p.user) sendTelem(p);

  // Conversa no LongFast.
  uint32_t m1 = sendText(peers[0], "Bom dia rede! Repetidor de Monsanto de volta ao ar, bateria nova \xF0\x9F\x93\xA1");
  step(40000);
  sendText(peers[3], "Algu\xC3\xA9m me ouve na A5? Estou a passar Miraflores");
  step(25000);
  {
    ConvKey k;
    g_mesh->sendText(k, "Ou\xC3\xA7o-te bem Ana, SNR -2 aqui no centro", 0);
  }
  step(20000);
  sendText(peers[2], "Teste de alcance a partir do Cristo Rei, 1 salto via MONS");
  step(30000);
  sendText(peers[7], "Sauda\xC3\xA7\xC3\xB5" "es de Set\xC3\xBA" "bal \xF0\x9F\x91\x8B gateway MQTT ligado", 0);
  step(15000);
  sendText(peers[8], "Obrigado MONS!", 0, BROADCAST, m1);
  step(60000);
  // Canal privado.
  sendText(peers[2], "Canal Teste: amanh\xC3\xA3 \xC3\xA0s 21h fazemos a rede semanal", 1);
  step(20000);
  sendText(peers[1], "Confirmado, c\xC3\xA1 estarei", 1);
  step(30000);
  // DMs: o Rui escreve-nos, respondemos e chega o ACK.
  sendText(peers[2], "Viste a minha posi\xC3\xA7\xC3\xA3o? Estou no miradouro com a antena nova", 0, ME);
  step(20000);
  {
    ConvKey k;
    k.dm = true;
    k.peer = peers[2].num;
    g_mesh->sendText(k, "Sim! Est\xC3\xA1s a 4,1 km, SNR 1.8 dB direto");
  }
  step(30000);
  // Alguém testa o bot por DM.
  sendText(peers[4], "ping", 0, ME);
  step(30000);
  sendText(peers[1], "sinal?", 0, ME);
  step(30000);
  sendText(peers[3], "Chego em 20 min", 0, ME);
  step(60000);
  // Mais umas horas de rede para as métricas.
  background(25UL * 60 * 1000);
  if (day) fullDay();

  // ── capturas ──
  // As DMs de cima acordam o ecrã com o aviso animado; uma tecla fecha-o.
  draw();
  if (ui::notifying()) key('1');
  check(ui::screenIsOn() && !ui::notifying(), "aviso fechado para as capturas");
  key('1');
  shot("nos");
  selectNode(peers[2].num);
  press(IN_CLICK);
  shot("no-detalhe");
  key(0x08);

  // Mensagens: canais primeiro (LongFast, Teste), depois as DMs por actividade.
  key('2');
  shot("mensagens");
  press(IN_CLICK);
  press(IN_UP);  // selecciona a mais recente (uma resposta ao MONS)
  shot("canal-longfast");
  key(0x08);
  key(0x08);
  press(IN_DOWN);
  press(IN_CLICK);
  type("Rede semanal confirmada");
  shot("canal-privado-a-escrever");
  for (int i = 0; i < 40; i++) key(0x08);
  openDm(peers[2].num);
  shot("dm-rui");
  key(0x08);
  openDm(peers[4].num);
  shot("dm-bot-ping");
  key(0x08);

  // Mapa, navegação e traceroute para o Rui (2 saltos via MONS e BRS na simulação).
  selectNode(peers[2].num);
  key('n');
  shot("navegacao");
  key('3');
  shot("mapa");
  g_sdMaps = false;  // sem mosaicos no cartão: radar
  step(31000);
  shot("mapa-radar");
  g_sdMaps = true;
  step(31000);  // o mapa volta a ver os mosaicos (procura de 30 em 30 s)
  selectNode(peers[2].num);
  key('t');
  step(6000);
  shot("traceroute");
  key('m');  // a rota no mapa: ida e volta, com o SNR de cada salto
  shot("mapa-traceroute");
  if (const char* osm = getenv("FIELDDECK_SD_OSM")) {  // mapa online: mosaicos OSM guardados no cartão
    const std::string keep = g_sdRoot;
    g_sdRoot = osm;
    tilenet::Prefs& tp = tilenet::prefs();
    tp.online = true;
    snprintf(tp.ssid, sizeof(tp.ssid), "Casa");
    tilenet::simState() = tilenet::ST_IDLE;
    shot("mapa-online-escuro");
    tp.style = tilenet::STYLE_LIGHT;
    shot("mapa-online-claro");
    tp = tilenet::Prefs();
    g_sdRoot = keep;
  }

  key('6');
  for (int pg = 0; pg < 8; pg++) {
    char name[32];
    snprintf(name, sizeof(name), "metricas-%d", pg + 1);
    shot(name);
    press(IN_DOWN);
  }
  key('7');
  shot("automacoes");
  {  // resposta personalizada com $variáveis (o T-Deck não tem "{" nem "=")
    AutoCustomCfg& c = config::get().automations.custom[0];
    snprintf(c.word, sizeof(c.word), "ola");
    snprintf(c.reply, sizeof(c.reply), "Ol\xC3\xA1 $short, ouvi-te a $signal ($hops)");
    c.enabled = true;
    press(IN_DOWN, 21);  // até à 1.ª resposta personalizada (os títulos saltam-se)
    shot("automacoes-personalizada");
    press(IN_DOWN);
    shot("automacoes-variaveis");
    press(IN_UP, 23);
  }
  key('8');
  shot("sniffer");
  // ── espectro: OK varre, a rede pára; sair do separador devolve o rádio ──
  key('9');
  shot("espectro-inicio");
  check(!g_scanning, "entrar no Espectro n\xC3\xA3o p\xC3\xA1ra a rede");
  key('\r');
  check(g_scanning, "OK p\xC3\xB5" "e a varrer");
  for (int i = 0; i < 12; i++) draw();
  shot("espectro");
  check(g_spec.sweeps > 50 && fabsf(g_spec.noiseFloor() + 122.5f) < 2, "varrimentos e ru\xC3\xAD" "do de fundo");
  press(IN_DOWN);  // já está na banda toda: fica
  check(fabsf(g_spec.span().startMHz - 863.0f) < 0.01f, "\xE2\x86\x93 fica na banda toda");
  press(IN_UP, 2);  // pormenor (vários passos dão o mesmo)
  key('c');
  for (int i = 0; i < 12; i++) draw();
  shot("espectro-pormenor");
  check(fabsf(g_spec.span().startMHz - 868.525f) < 0.01f, "faixa de pormenor centrada na rede");
  key('f');
  for (int i = 0; i < 12; i++) draw();
  shot("espectro-fixo");
  check(g_spec.fixed && fabsf(g_spec.fixedMHz - 869.525f) < 0.03f, "modo fixo no canal da rede");
  key('f');
  key('8');
  draw();
  check(!g_scanning, "sair do separador devolve o r\xC3\xA1" "dio \xC3\xA0 rede");
  // ── som: as mensagens da simulação tocaram (canal e diretas) ──
  check(g_tones[sound::TONE_DM] > 0, "som das diretas tocou");
  // Tirar o som ao LongFast com M na lista de conversas.
  key('2');
  press(IN_UP, 40);
  key('m');
  check(!g_snd.channelOn(0) && g_snd.channelOn(1), "M tira o som s\xC3\xB3 ao LongFast");
  int before = g_tones[sound::TONE_CHANNEL];
  sendText(peers[1], "Bom dia a todos", 0, mesh::BROADCAST);
  step(2000);
  draw();
  check(g_tones[sound::TONE_CHANNEL] == before, "LongFast sem som n\xC3\xA3o toca");
  sendText(peers[2], "Teste no canal privado", 1, mesh::BROADCAST);
  step(2000);
  draw();
  check(g_tones[sound::TONE_CHANNEL] == before + 1, "canal Teste (com som) toca");
  before = g_tones[sound::TONE_DM];
  sendText(peers[3], "Estou a chegar", 0, ME);
  step(2000);
  draw();
  check(g_tones[sound::TONE_DM] == before + 1, "direta toca");
  shot("mensagens-sem-som");

  // ── toque ──
  tap(40, 10);  // título: grelha dos separadores
  shot("toque-separadores");
  tap(160, 70);  // 2.º quadrado da 1.ª linha: Mensagens
  draw();
  tap(160, 85);  // 2.ª conversa (canal Teste): abre logo
  shot("toque-canal-teste");
  tap(10, 10);  // ‹ volta à lista
  drag(250, 130, 60, 135);  // deslize para a esquerda: separador seguinte (Mapa)
  drag(160, 130, 100, 100);  // arrastar o mapa
  shot("toque-mapa-arrastado");
  tap(300, 170);  // "centrar"
  key('0');  // no mapa, 0 é o zoom automático: não muda de separador
  check(ui::screenIsOn(), "0 no mapa");
  key('1');
  key('0');
  shot("configuracao");
  press(IN_DOWN, 14);
  shot("configuracao-canais");
  press(IN_DOWN, 42);
  shot("configuracao-vizinhos-mqtt");
  press(IN_DOWN, 4);
  shot("configuracao-som");
  g_bleState = 3;  // app Meshtastic ligada por Bluetooth
  press(IN_DOWN, 19);
  shot("configuracao-app");
  {  // o mapa online (comum às apps): rede Wi-Fi e estilo
    tilenet::Prefs& tp = tilenet::prefs();
    tp.online = true;
    snprintf(tp.ssid, sizeof(tp.ssid), "Casa");
    snprintf(tp.pass, sizeof(tp.pass), "palavra-passe");
    tilenet::simState() = tilenet::ST_IDLE;
    press(IN_DOWN, 10);
    shot("configuracao-mapa");
    tp = tilenet::Prefs();
    press(IN_UP, 10);
  }

  // ── modo de ajuste: ←→ só mudam o valor depois de OK ──
  press(IN_UP, 100);
  press(IN_DOWN, 65);  // Volume (depois das 4 linhas por canal)
  const uint8_t vol0 = g_snd.volume;
  press(IN_RIGHT);  // sem OK: muda de separador, o volume fica
  check(g_snd.volume == vol0, "sem OK o trackball n\xC3\xA3o muda o volume");
  key('0');
  press(IN_CLICK);
  press(IN_LEFT);
  shot("configuracao-ajuste");
  check(g_snd.volume == vol0 - 1, "com OK o trackball muda o volume");
  press(IN_CLICK);
  press(IN_RIGHT);
  check(g_snd.volume == vol0 - 1, "OK outra vez fecha o ajuste");
  key('0');

  // ── PKI: chave do T-Deck e de um contacto ──
  {
    uint8_t r[32], priv[32], pub[32];
    for (int i = 0; i < 32; i++) r[i] = uint8_t(platform::random32());
    pki::generate(priv, pub, r);
    g_mesh->setPrivateKey(priv);
    Node* rui = g_db.get(peers[2].num);
    for (int i = 0; i < 32; i++) rui->publicKey[i] = uint8_t(platform::random32());
    rui->hasPublicKey = true;
  }
  press(IN_UP, 100);
  press(IN_DOWN, 83);  // Segurança (até "Gerar chaves novas")
  shot("configuracao-seguranca");
  press(IN_DOWN, 18);  // memória de definições e restos do MeshDeck
  shot("configuracao-memoria");
  press(IN_DOWN, 200);  // fim da lista: aviso de independência
  shot("configuracao-aviso");
  press(IN_UP, 200);
  press(IN_DOWN, 83);
  openDm(peers[2].num);
  shot("dm-pki");
  key(0x08);
  key('1');
  selectNode(peers[2].num);
  press(IN_CLICK);
  shot("no-detalhe-pki");
  key(0x08);
  // ── trava: carregar ~1 s bloqueia; só o clique do trackball abre ──
  press(IN_LOCK);
  key('x');
  press(IN_DOWN);
  check(!ui::screenIsOn(), "travado: teclas e trackball n\xC3\xA3o acendem o ecr\xC3\xA3");
  press(IN_CLICK);
  check(ui::screenIsOn(), "clique do trackball destrava");
  // ── aviso animado de mensagem direta (acorda travado; as de canal não) ──
  press(IN_LOCK);
  {
    Message m;
    m.id = 0x5151;
    m.from = 0xc41f0d77;
    m.channel = 0;
    m.isDm = false;
    m.to = 0xffffffff;
    m.ms = g_simMs;
    m.status = MSG_RECEIVED;
    snprintf(m.text, sizeof(m.text), "canal: nao acorda");
    g_msgs.add(m);
    ui::loop();
    g_simMs += 200;
    ui::loop();
    check(!ui::notifying(), "mensagem de canal n\xC3\xA3o acorda nem anima");
    m.id = 0x5152;
    m.isDm = true;
    m.to = ME;
    m.ms = g_simMs;
    snprintf(m.text, sizeof(m.text), "Estou a chegar ao repetidor \xF0\x9F\x93\xA1\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD \xE2\x9D\xA4\xEF\xB8\x8F \xF0\x9F\x87\xB5\xF0\x9F\x87\xB9 1\xEF\xB8\x8F\xE2\x83\xA3 \xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7 ok");
    g_msgs.add(m);
    ui::loop();
    g_simMs += 700;
    ui::loop();
    savePng("aviso-dm-a-formar");
    g_simMs += 2000;
    ui::loop();
    savePng("aviso-dm");
    check(ui::notifying() && !ui::screenIsOn(), "direta nova: aviso animado, ainda travado");
    press(IN_CLICK);
    check(ui::screenIsOn() && !ui::notifying(), "clique abre a conversa e destrava");
    shot("dm-emoji");
    key(0x08);
    shot("mensagens-emoji");
  }
  // ── procurar um nó ──
  key('b');
  type("ru");
  shot("nos-procurar");
  key('\r');
  key(0x08);  // tira o filtro
  // ── bússola com o norte em cima, em movimento ──
  g_gps.speedKmh = 42;
  g_gps.courseDeg = 75;
  selectNode(peers[2].num);
  key('n');
  shot("navegacao-rumo");
  config::get().compass = 1;
  shot("navegacao-norte");
  config::get().compass = 0;
  g_gps.speedKmh = 0;
  // ── tema claro ──
  config::get().theme = 1;
  key('1');
  shot("tema-claro-nos");
  key('2');
  press(IN_CLICK);
  shot("tema-claro-conversa");
  key(0x08);
  key('6');
  shot("tema-claro-metricas");
  key('3');
  shot("tema-claro-mapa");
  key('1');
  key('0');
  shot("tema-claro-configuracao");
  config::get().theme = 0;
  // Ajuda de teclas: ? no primeiro separador abre-a, qualquer tecla fecha.
  key('1');
  key('?');
  shot("ajuda-teclas");
  key('?');

  // ── rolar com o dedo: nada fica escolhido; o trackball escolhe o primeiro à vista ──
  dragStop(160, 200, 160, 128);
  shot("nos-toque-rolar");
  press(IN_DOWN);
  shot("nos-toque-trackball");
  drag(160, 190, 160, 110, 4);  // deslize rápido: a lista continua com inércia
  shot("nos-toque-inercia");

  // ── conversa: rola ao píxel com o dedo ──
  {
    auto put = [&](uint32_t i, const char* t) {
      Message m;
      m.id = 0x51000000u + i;
      m.from = peers[i % 3].num;
      m.to = 0xFFFFFFFF;
      m.ms = g_simMs;
      m.epoch = platform::epoch();
      m.snr = 4.5f;
      m.hops = 1;
      snprintf(m.text, sizeof(m.text), "%s %u", t, unsigned(i));
      g_msgs.add(m);
    };
    for (uint32_t i = 0; i < 40; i++) put(i, i % 4 ? SL("Mensagem de teste", "Test message") : SL("Uma mensagem mais comprida, para ocupar duas linhas no bal\xC3\xA3o da conversa", "A longer message, to take two lines in the chat bubble"));
    key('2');
    key(0x08);
    press(IN_UP, 40);
    press(IN_CLICK);  // canal 0
    draw();
    ui::ChatProbe cs = ui::chatProbe();
    check(cs.pos == 0 && cs.sel == -1, "conversa: abre no fim");
    dragStop(160, 80, 160, 117);
    draw();
    cs = ui::chatProbe();
    check(fabsf(cs.pos - 37) < 0.5f && cs.free && cs.sel == -1, "conversa: segue o dedo ao pixel, sem escolher");
    shot("conversa-toque-rolar");
    key('a');
    draw();
    cs = ui::chatProbe();
    check(fabsf(cs.pos - 37) < 0.5f && cs.typing, "conversa: escrever nao tira do sitio");
    key(0x08);
    const int before = cs.at;
    put(100, SL("Chegou agora", "Just arrived"));
    draw();
    cs = ui::chatProbe();
    check(cs.pos > 60 && cs.at == before + 1, "conversa: mensagem nova nao mexe no que se le");
    const float p0 = cs.pos;
    drag(160, 80, 160, 140, 4);
    const float p1 = ui::chatProbe().pos;
    draw();
    cs = ui::chatProbe();
    check(p1 >= p0 + 59 && cs.pos > p1 + 40, "conversa: inercia ao largar");
    const float p2 = cs.pos;
    press(IN_UP);
    draw();
    cs = ui::chatProbe();
    check(!cs.free && cs.sel > 0 && fabsf(cs.pos - p2) < 45, "conversa: o trackball escolhe a que se ve");
    shot("conversa-toque-trackball");
    for (int i = 0; i < 40; i++) drag(160, 70, 160, 170, 3);
    draw();
    cs = ui::chatProbe();
    const float top = cs.pos;
    drag(160, 70, 160, 170, 3);
    draw();
    cs = ui::chatProbe();
    check(cs.pos == top && cs.measured > 40, "conversa: para na mais antiga");
    shot("conversa-toque-inicio");
    key('o');
    key('k');
    key('\r');
    draw();
    cs = ui::chatProbe();
    check(cs.pos == 0 && !cs.free, "conversa: ao enviar volta ao fim");
  }
  // ── duty cycle esgotado ──
  g_airFull = true;
  key('\x08');
  key('1');
  key('6');
  for (int i = 0; i < 8 && ui::metricsShown() != 2; i++) press(IN_DOWN);
  shot("metricas-sem-tempo-no-ar");
  g_airFull = false;
  return g_checkFail ? 1 : 0;
}
