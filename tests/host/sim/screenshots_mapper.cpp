// screenshots_mapper — desenha a interface verdadeira da Cobertura (src/mapper/ui_map.cpp)
// com as duas redes simuladas (router Meshtastic do FieldDeck e MeshCore oficial).
//
// O percurso, os nomes e as posições são inventados. Uso:
//   make -C tests/host screenshots-map  →  tests/host/sim/out-map/*.png
#include "air_demo.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include <memory>
#include <string>
#include <vector>

#include "../mc_sim.h"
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
#include "mapper/net_mc.h"
#include "mapper/net_mt.h"
#include "app/spectrum.h"
#include "mesh/router.h"
#include "ui/display.h"

#include "../../../src/mapper/ui_map.cpp"

// Linhas do arranque nas capturas em inglês (FIELDDECK_LANG_EN=1).
#define SL(pt, en) (getenv("FIELDDECK_LANG_EN") ? (en) : (pt))

uint32_t g_simMs = 1000;
uint32_t g_simEpoch0 = 1797757200;  // 20/12/2026 09:00 UTC
static uint32_t g_rng = 0x6A09E667;
bool input::next(InputEvent&) { return false; }  // sem teclado no simulador
uint32_t platform::millis32() { return g_simMs; }
uint32_t platform::epoch() { return g_simEpoch0 + g_simMs / 1000; }
uint32_t platform::random32() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}
int16_t platform::tzOffsetMin() { return 0; }

// ── hardware falso ──────────────────────────────────────────────────────────
static GpsState g_gps;
const GpsState& gps::state() { return g_gps; }
int power::percent() { return 74; }
float power::voltage() { return 3.94f; }
uint32_t input::lastActivityMs() { return g_simMs; }
void input::keyboardLight(bool) {}
void input::noteActivity() {}
static sound::Settings g_snd;
static int g_tones[5] = {0, 0, 0, 0, 0};
sound::Settings& sound::settings() { return g_snd; }
void sound::saveSettings() {}
void sound::play(sound::Tone t) { g_tones[t]++; }
LGFX_TDeck* LGFX_TDeck::instance = nullptr;
mapcfg::Config& mapcfg::get() { static Config c; return c; }
bool mapcfg::save() { return true; }

static std::string g_sdRoot;
bool storage::ok() { return true; }
bool storage::exists(const char* path) {
  if (g_sdRoot.empty()) return false;
  struct stat st;
  return stat((g_sdRoot + path).c_str(), &st) == 0;
}
size_t storage::readFile(const char* path, uint8_t* out, size_t cap) {
  if (g_sdRoot.empty()) return 0;
  FILE* f = fopen((g_sdRoot + path).c_str(), "rb");
  if (!f) return 0;
  size_t n = fread(out, 1, cap, f);
  fclose(f);
  return n;
}

static uint8_t g_active = cov::NET_MT;
// ── Meshtastic ───────────────────────────────────────────────────────────────
struct MtSim;
static std::vector<MtSim*> g_mt;
static float g_mtLink[3][3];  // SNR (0 = não se ouvem)

struct MtRadio : RadioIface {
  int self = 0;
  bool transmit(const uint8_t* buf, size_t len) override;
};
struct MtSim {
  NodeDB db;
  MessageStore msgs;
  Metrics metrics;
  autom::Engine bot;
  MtRadio radio;
  std::unique_ptr<Mesh> mesh;
  struct Rx {
    std::vector<uint8_t> d;
    float snr;
  };
  std::vector<Rx> inbox;
  MtSim(int idx, uint32_t num) {
    radio.self = idx;
    mesh.reset(new Mesh(db, msgs, metrics, bot));
    mesh->begin(num, &radio, nullptr);
  }
  void deliver() {
    std::vector<Rx> in;
    in.swap(inbox);
    for (auto& r : in) mesh->onReceive(r.d.data(), r.d.size(), r.snr, int16_t(-110 + r.snr));
  }
};
bool MtRadio::transmit(const uint8_t* buf, size_t len) {
  for (size_t j = 0; j < g_mt.size(); j++) {
    if (!g_mtLink[self][j]) continue;
    if (j == 0 && g_active != cov::NET_MT) continue;  // o T-Deck está noutra rede
    g_mt[j]->inbox.push_back({std::vector<uint8_t>(buf, buf + len), g_mtLink[self][j]});
  }
  return true;
}

// ── MeshCore ─────────────────────────────────────────────────────────────────
static sim::Air air;
static sim::Env envM(air, 0xC7B4A);
static mc::Node* M;
static sim::Repeater* MONS;

static void activateMt() { g_active = cov::NET_MT; g_mt[0]->inbox.clear(); }
static void activateMc() { g_active = cov::NET_MC; envM.radio.inbox.clear(); }
static void pollMt() { g_mt[0]->deliver(); }

static cov::Sample g_buf[2000];
static cov::Store store(g_buf, 2000);
static cov::Engine* eng;

// ── espectro inventado ──
static spec::Spectrum g_spec;
static bool g_scanning = false;
static float fakeRssi(float mhz) {
  const uint32_t t = g_simMs;
  float v = -121.5f + float(int(platform::random32() % 41) - 20) / 10.0f;
  auto on = [&](float f, float halfKHz) { return fabsf(mhz - f) * 1000 < halfKHz; };
  auto add = [&](float x) { if (x > v) v = x; };
  if (on(865.2f, 70)) add(-104.5f + float(platform::random32() % 10) / 10.0f);  // portadora (alarme?)
  if (on(869.525f, 150) && t % 2700 < 420) add(-84);                            // Meshtastic LongFast
  if (on(869.525f, 260) && t % 2700 < 420) add(-97);                            //   abas do filtro
  if (on(869.618f, 50) && (t + 900) % 3100 < 160) add(-91);                     // MeshCore
  if (on(868.1f, 80) && (t + 300) % 1300 < 90) add(-99);                        // LoRaWAN
  if (on(868.3f, 80) && (t + 700) % 1900 < 90) add(-103);
  if (on(868.5f, 80) && (t + 100) % 2300 < 70) add(-106);
  return v;
}

static void step(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 10) {
    g_simMs += 10;
    if (g_scanning) g_spec.tick(fakeRssi, 12, g_simMs);
    air.step();
    if (g_active != cov::NET_MC) envM.radio.inbox.clear();
    MONS->loop();
    for (size_t i = 1; i < g_mt.size(); i++) {
      g_mt[i]->deliver();
      g_mt[i]->mesh->loop();
    }
    if (g_active != cov::NET_MT) g_mt[0]->inbox.clear();
    eng->loop(g_simMs);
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
  std::vector<uint8_t> rgbv(size_t(w) * h * 3);
  s->readRectRGB(0, 0, w, h, rgbv.data());
  const int SW = w * scale, SH = h * scale;
  std::vector<uint8_t> raw;
  raw.reserve(size_t(SH) * (SW * 3 + 1));
  for (int y = 0; y < SH; y++) {
    raw.push_back(0);
    for (int x = 0; x < SW; x++) {
      const uint8_t* px = &rgbv[(size_t(y / scale) * w + x / scale) * 3];
      raw.insert(raw.end(), px, px + 3);
    }
  }
  uLongf zn = compressBound(uLong(raw.size()));
  std::vector<uint8_t> z(zn);
  compress2(z.data(), &zn, raw.data(), uLong(raw.size()), 9);
  z.resize(zn);
  char path[128];
  snprintf(path, sizeof(path), "out-map/%02d-%s.png", ++g_shot, name);
  FILE* f = fopen(path, "wb");
  if (!f) { perror(path); exit(1); }
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ihdr;
  putU32(ihdr, uint32_t(SW));
  putU32(ihdr, uint32_t(SH));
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
static void draw() {
  step(300);
  ui::lastDraw = 0;
  ui::dirty = true;
  ui::loop();
  for (int i = 0; i < 60 && ui::animating(); i++) {  // as listas acabam de deslizar
    g_simMs += 33;
    ui::loop();
  }
}
// A ajuda deste ecrã, só para procurar textos cortados (não muda o tempo simulado).
static void layoutProbe() {
  const bool was = ui::helpOpen;
  ui::helpOpen = true;
  ui::lastDraw = 0;
  ui::dirty = true;
  ui::loop();
  ui::helpOpen = was;
  ui::lastDraw = 0;
  ui::dirty = true;
}
static void shot(const char* name) {
  draw();
  savePng(name);
  layoutProbe();
}
static int g_checkFail = 0;
static void check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "OK:" : "FALHOU:", what);
  if (!ok) g_checkFail++;
}

// Percurso fictício: Benfica → Monsanto → Alcântara, com cobertura a piorar
// para oeste (MT) e a melhorar perto do Monsanto (MC).
static void route() {
  const int N = 90;
  for (int i = 0; i < N; i++) {
    const double f = double(i) / (N - 1);
    const double lat = 38.7520 - 0.050 * f + 0.004 * sin(f * 9);
    const double lon = -9.2000 + 0.030 * f + 0.006 * cos(f * 7);
    for (uint8_t net = 0; net < 2; net++) {
      if ((i + net) % 2) continue;  // alternar: metade do tempo em cada rede
      cov::Sample s;
      s.epoch = platform::epoch() - uint32_t((N - i) * 40);
      s.ms = g_simMs;
      s.latE7 = int32_t(lround(lat * 1e7));
      s.lonE7 = int32_t(lround(lon * 1e7));
      s.net = net;
      const double d = net == cov::NET_MT ? (1 - f) : fabs(f - 0.45) * 2;  // 0 = perto
      s.snr = float(8 - 22 * d + (int(platform::random32() % 30) - 15) / 10.0);
      s.rssi = int16_t(-95 - 25 * d);
      s.hops = uint8_t(d > 0.6 ? 2 : d > 0.3 ? 1 : 0);
      snprintf(s.name, sizeof(s.name), "%s", net == cov::NET_MT ? (i % 3 ? "b2b2" : "c3c3") : "Monsanto");
      s.kind = cov::K_HEARD;
      if (i % 8 == 0) {
        s.kind = s.snr < -13 ? cov::K_PROBE_FAIL : cov::K_PROBE_OK;
        s.hasUp = s.kind == cov::K_PROBE_OK;
        s.snrUp = s.snr - 1.5f;
      }
      store.add(s);
    }
  }
}

int main() {
  mkdir("out-map", 0755);
  if (const char* sd = getenv("FIELDDECK_SD")) g_sdRoot = sd;
  g_snd.on = true;

  config::reset();
  config::get().role = mesh::ROLE_CLIENT;
  g_mt.push_back(new MtSim(0, 0xA1A1A1A1));
  g_mt.push_back(new MtSim(1, 0xB2B2B2B2));
  g_mt.push_back(new MtSim(2, 0xC3C3C3C3));
  g_mtLink[0][1] = 7.5f;
  g_mtLink[1][0] = 6.0f;
  g_mtLink[1][2] = 4.0f;
  g_mtLink[2][1] = 4.25f;

  mc::defaults(mc::config());
  mapcfg::get().lang = getenv("FIELDDECK_LANG_EN") ? 1 : 0;  // capturas em inglês ou português
  M = new mc::Node(envM.radio, envM.clock, envM.rng, envM.rtc, envM.mgr, envM.tables);
  M->begin(nullptr, 0);
  M->setName("CT7BRA T-Deck");
  MONS = new sim::Repeater(air, 101, "Monsanto", "x", 38.7280, -9.1870);
  air.link(&envM.radio, &MONS->env.radio, 6.0f);

  cov::MtPort mt(*g_mt[0]->mesh, g_mt[0]->db, activateMt, pollMt);
  cov::McPort mc(*M, activateMc);
  cov::Engine engine(store, &mt, &mc);
  eng = &engine;
  engine.onSample = [](const cov::Sample& s) {
    if (s.kind == cov::K_PROBE_OK) sound::play(sound::TONE_OK);
    else if (s.kind == cov::K_PROBE_FAIL) sound::play(sound::TONE_FAIL);
  };
  engine.settings.mode = cov::MODE_ALT;
  engine.settings.altSec = 60;
  engine.settings.plan.everyM = 0;
  engine.settings.plan.everyS = 600;

  static const double LAT = 38.7262, LON = -9.1755;
  g_gps.present = g_gps.fix = true;
  g_gps.lat = LAT;
  g_gps.lon = LON;
  g_gps.sats = 11;
  engine.setPosition(true, LAT, LON, platform::epoch());

  ui::MapDeps deps{};
  deps.eng = &engine;
  deps.store = &store;
  deps.saveCfg = [] {};
  deps.exportKml = [](char* m, size_t cap) { snprintf(m, cap, "KML: %u pontos (cobertura.kml)", unsigned(store.count())); return true; };
  deps.clearSamples = [] { store.clear(); };
  deps.reboot = [] {};
  deps.rebootToLauncher = [] { return true; };
  deps.radioOk = [] { return true; };
  deps.sdOk = [] { return true; };
  deps.touchEnabled = [] { return true; };
  deps.airInfo = demoAir;
  deps.dutyHeld = [] { return g_airFull; };
  deps.setTouch = [](bool) {};
  deps.radioInfo = [](uint8_t net, char* out, size_t cap) {
    snprintf(out, cap, "%s", net == cov::NET_MT ? "869,525 MHz \xC2\xB7 LongFast" : "869,618 MHz \xC2\xB7 SF8 \xC2\xB7 62.5 kHz");
  };
  deps.spectrum = &g_spec;
  deps.scan = [](bool on) {
    eng->pause(on, g_simMs);
    g_scanning = on;
    return on;
  };
  deps.netFreq = [](uint8_t net) { return net == cov::NET_MT ? 869.525f : 869.618f; };
  ui::begin(deps);
  ui::splash(SL("Defini\xC3\xA7\xC3\xB5" "es M-Powered carregadas", "M-Powered settings loaded"));
  ui::splash(SL("Defini\xC3\xA7\xC3\xB5" "es MeshCore (fd-meshcore)", "MeshCore settings (fd-meshcore)"));
  ui::splash(SL("SD OK \xC2\xB7 14 contactos MeshCore \xC2\xB7 0 amostras", "SD OK \xC2\xB7 14 MeshCore contacts \xC2\xB7 0 samples"));
  ui::splash("MP 869.525 MHz \xC2\xB7 LongFast");
  ui::splash("MC 869.618 MHz \xC2\xB7 SF8 \xC2\xB7 62.5 kHz");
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

  route();
  engine.begin(g_simMs);
  engine.setMode(cov::MODE_MT, g_simMs);

  // Meshtastic: o B e o C anunciam-se; sonda (traceroute) ao C.
  g_mt[1]->mesh->sendNodeInfo();
  step(3000);
  g_mt[2]->mesh->sendNodeInfo();
  step(5000);
  engine.settings.target[cov::NET_MT] = 0xC3C3C3C3;
  engine.probeNow();
  step(15000);
  check(engine.lastProbe(cov::NET_MT).have && engine.lastProbe(cov::NET_MT).r.ok, "traceroute Meshtastic ao C respondeu");
  // MeshCore: advert do Monsanto e trace até ele.
  engine.setMode(cov::MODE_MC, g_simMs);
  MONS->advertise();
  step(3000);
  cov::Candidate cand[4];
  check(engine.port(cov::NET_MC).candidates(cand, 4) >= 1, "Monsanto entre os repetidores candidatos");
  engine.settings.target[cov::NET_MC] = cand[0].id;
  engine.probeNow();
  step(8000);
  check(engine.lastProbe(cov::NET_MC).have && engine.lastProbe(cov::NET_MC).r.ok, "trace MeshCore ao Monsanto respondeu");
  check(g_tones[sound::TONE_OK] >= 2, "som de sonda com resposta");
  engine.setMode(cov::MODE_ALT, g_simMs);
  step(20000);

  ui::tab = ui::T_MAP;
  shot("mapa");
  key('f');
  shot("mapa-so-meshtastic");
  key('f');
  shot("mapa-so-meshcore");
  check(mapcfg::get().filter == mapcfg::F_MC, "filtro do mapa (F) muda");
  key('f');
  ui::toastText[0] = 0;
  ui::tab = ui::T_LIVE;
  shot("medicao");
  ui::tab = ui::T_LIST;
  shot("amostras");
  // Espectro
  ui::tab = ui::T_SPECTRUM;
  shot("espectro-inicio");
  check(!engine.paused(), "entrar no separador n\xC3\xA3o p\xC3\xA1ra as redes");
  key('\r');
  check(engine.paused() && g_scanning, "OK p\xC3\xB5" "e a varrer e p\xC3\xA1ra as redes");
  for (int i = 0; i < 30; i++) draw();
  ui::svCursor = g_spec.binOf(869.525f);
  shot("espectro");
  check(g_spec.sweeps > 100, "varrimentos feitos");
  check(g_spec.strongest() >= 0 && g_spec.peak[g_spec.binOf(869.525f)] > -90, "o pacote LongFast ficou nos m\xC3\xA1ximos");
  check(fabsf(g_spec.noiseFloor() + 122.5f) < 2, "ru\xC3\xAD" "do de fundo perto de -122 dBm");
  press(IN_UP);
  check(fabsf(g_spec.span().startMHz - 868.575f) < 0.01f && fabsf(g_spec.freqOf(ui::svCursor) - 869.5f) < 0.001f,
        "faixa de pormenor, cursor no mesmo s\xC3\xADtio");
  key('m');
  check(g_spec.binOf(869.525f) == ui::svCursor, "M p\xC3\xB5" "e o cursor na frequ\xC3\xAAncia Meshtastic");
  for (int i = 0; i < 30; i++) draw();
  shot("espectro-pormenor");
  key('f');
  check(g_spec.fixed && fabsf(g_spec.fixedMHz - 869.525f) < 0.001f, "modo fixo na frequ\xC3\xAAncia do cursor");
  key('s');
  const int ticks0 = g_tones[sound::TONE_OK];
  for (int i = 0; i < 45; i++) draw();
  shot("espectro-fixo");
  check(g_tones[sound::TONE_OK] > ticks0, "som do modo fixo com os pacotes");
  key('1');
  draw();
  check(!engine.paused() && !g_scanning && g_active == engine.active(), "sair do separador devolve o r\xC3\xA1" "dio \xC3\xA0s redes");

  ui::tab = ui::T_CONFIG;
  ui::cfgSel = ui::CF_MODE;
  shot("configuracao");
  {
    const uint8_t m0 = engine.settings.mode;
    press(IN_RIGHT);  // sem OK: não muda a rede (e no último separador também não dá a volta)
    check(engine.settings.mode == m0 && ui::tab == ui::T_CONFIG, "sem OK o trackball n\xC3\xA3o muda a rede");
    press(IN_LEFT);
    check(ui::tab != ui::T_CONFIG, "\xE2\x86\x90 vai para o separador anterior");
    ui::tab = ui::T_CONFIG;
  }
  press(IN_CLICK);  // OK: modo de ajuste
  press(IN_RIGHT);
  check(engine.settings.mode == cov::MODE_MT, "Rede: alternar \xE2\x86\x92 Meshtastic");
  check(g_active == cov::NET_MT, "o r\xC3\xA1" "dio passou para Meshtastic");
  press(IN_RIGHT);
  check(engine.settings.mode == cov::MODE_MC && g_active == cov::NET_MC, "Rede: Meshtastic \xE2\x86\x92 MeshCore");
  press(IN_CLICK);  // fecha o ajuste
  ui::cfgSel = ui::CF_T_MC;
  shot("configuracao-alvos");
  ui::cfgSel = ui::CF_EXPORT;
  ui::cfgTop = 10;
  shot("configuracao-amostras");
  // sem GPS: o mapa centra-se nos dados
  g_gps.fix = false;
  engine.setPosition(false, 0, 0, 0);
  ui::tab = ui::T_MAP;
  shot("mapa-sem-gps");
  // Ajuda de teclas: ? no primeiro separador abre-a, qualquer tecla fecha.
  key('1');
  key('?');
  shot("ajuda-teclas");
  key('?');
  printf("%s\n", g_checkFail ? "HOUVE FALHAS" : "tudo OK");
  return g_checkFail ? 1 : 0;
}
