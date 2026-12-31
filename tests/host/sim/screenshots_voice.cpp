// screenshots_voice — desenha a interface verdadeira do FieldDeck Voz (src/voice/ui_voice.cpp)
// com dois T-Deck simulados: o motor e o Codec2 são os verdadeiros (a voz é sintética).
//   make -C tests/host screenshots-voice  →  tests/host/sim/out-voice/*.png
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include <deque>
#include <vector>

extern "C" {
#include "codec2.h"
}
#include "app/platform.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/power.h"
#include "ui/display.h"
#include "voice/engine.h"
#include "voice/voice_config.h"

#include "../../../src/voice/ui_voice.cpp"

#define SL(pt, en) (getenv("FIELDDECK_LANG_EN") ? (en) : (pt))

uint32_t g_simMs = 1000;
uint32_t g_simEpoch0 = 1798020000;  // 23/12/2026 10:00 UTC
static uint32_t g_rng = 0x5BE0CD19;
bool input::next(InputEvent&) { return false; }
uint32_t platform::millis32() { return g_simMs; }
uint32_t platform::epoch() { return g_simEpoch0 + g_simMs / 1000; }
uint32_t platform::random32() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}
int16_t platform::tzOffsetMin() { return 0; }
static GpsState g_gps;
const GpsState& gps::state() { return g_gps; }
int power::percent() { return 77; }
float power::voltage() { return 3.98f; }
uint32_t input::lastActivityMs() { return g_simMs; }
void input::keyboardLight(bool) {}
void input::noteActivity() {}
LGFX_TDeck* LGFX_TDeck::instance = nullptr;
bool vcfg::load() { return true; }
bool vcfg::save() { return true; }
// o cartão: só os mosaicos do mapa, de FIELDDECK_SD (sem ele, o mapa é o radar)
static std::string g_sdRoot;
bool storage::ok() { return true; }
bool storage::exists(const char* path) {
  struct stat st;
  return !g_sdRoot.empty() && stat((g_sdRoot + path).c_str(), &st) == 0;
}
size_t storage::readFile(const char* path, uint8_t* out, size_t cap) {
  if (g_sdRoot.empty()) return 0;
  FILE* f = fopen((g_sdRoot + path).c_str(), "rb");
  if (!f) return 0;
  size_t n = fread(out, 1, cap, f);
  fclose(f);
  return n;
}

// ── dois T-Deck e o ar entre eles ───────────────────────────────────────────
static voice::Store g_sa, g_sb;
static voice::Engine A, B;  // A = o T-Deck do ecrã; B = os outros (muda de nome)
static voice::Key g_key;
static std::deque<std::vector<uint8_t>> g_toA, g_toB;
static int g_drop = 0, g_n = 0;
static float g_mic = 0, g_play = 0;
static int g_exportPct = -1;
static bool sendA(const uint8_t* b, size_t n) {
  g_toB.emplace_back(b, b + n);
  g_simMs += voice::airtimeMs(A.settings().radio, n);
  return true;
}
static bool sendB(const uint8_t* b, size_t n) {
  g_toA.emplace_back(b, b + n);
  g_simMs += voice::airtimeMs(B.settings().radio, n);
  return true;
}
static bool notBusy() { return false; }
static uint32_t nowMs() { return g_simMs; }
static uint32_t epochNow() { return platform::epoch(); }
static void deliver(int rssi = -97, float snr = 5.5f) {
  while (!g_toB.empty()) { B.onPacket(g_toB.front().data(), g_toB.front().size(), snr, int16_t(rssi)); g_toB.pop_front(); }
  while (!g_toA.empty()) {
    g_n++;
    if (!(g_drop && g_n % g_drop == 0)) A.onPacket(g_toA.front().data(), g_toA.front().size(), snr, int16_t(rssi));
    g_toA.pop_front();
  }
}

static void speech(int16_t* out, int n, int t0, double pitch) {
  for (int i = 0; i < n; i++) {
    const double t = (t0 + i) / 8000.0;
    const double f0 = pitch + 35 * sin(2 * M_PI * 0.7 * t);
    const double env = 0.5 + 0.5 * sin(2 * M_PI * 1.3 * t);
    double s = 0;
    for (int h = 1; h <= 20 && f0 * h < 3600; h++) {
      const double fh = f0 * h;
      s += (exp(-pow((fh - 700) / 300, 2)) + 0.6 * exp(-pow((fh - 1200) / 350, 2)) + 0.3 * exp(-pow((fh - 2500) / 500, 2))) *
           sin(2 * M_PI * fh * t + h);
    }
    out[i] = int16_t(6000 * env * s);
  }
}

// e fala `secs` segundos (codificados a sério); finish = largar e mandar o resto
static void talk(voice::Engine& e, double secs, double pitch, bool finish = true, int rssi = -97, float snr = 5.5f) {
  CODEC2* c2 = codec2_create(e.settings().mode);
  const int spf = codec2_samples_per_frame(c2);
  std::vector<int16_t> pcm(spf);
  uint8_t fr[8];
  if (!e.talking()) e.talkStart();
  const int n = int(secs * 1000 / e.codec().ms);
  uint32_t audioMs = g_simMs;
  for (int i = 0; i < n && e.talking(); i++) {
    speech(pcm.data(), spf, i * spf, pitch);
    codec2_encode(c2, fr, pcm.data());
    audioMs += e.codec().ms;
    if (g_simMs < audioMs) g_simMs = audioMs;
    e.talkFrame(fr);
    e.service();
    deliver(rssi, snr);
  }
  if (finish) {
    e.talkStop();
    for (int i = 0; i < 40000 && e.sending(); i++) { e.service(); g_simMs += 5; deliver(rssi, snr); }
  }
  codec2_destroy(c2);
}

// os dois motores a correr um bocado: as confirmações saem e chegam
static void settle(uint32_t ms) {
  const uint32_t end = g_simMs + ms;
  while (int32_t(g_simMs - end) < 0) { A.service(); B.service(); deliver(); g_simMs += 10; }
}

// A ouve até ao fim o que está a tocar
static void drain() {
  uint8_t f[8];
  for (int i = 0; i < 4000 && A.playingId(); i++) {
    if (A.pull(f) == voice::PULL_WAIT) break;
  }
}

// Onde estão os outros (o GPS do T-Deck de cada um); A está em Lisboa (g_gps).
static voice::Position g_bPos;
static bool g_bHasPos = false;
static bool posB(voice::Position& o) {
  o = g_bPos;
  return g_bHasPos;
}
static bool posA(voice::Position& o) {
  return g_gps.fix && voice::makePosition(g_gps.lat, g_gps.lon, g_gps.hasAlt, g_gps.altM, 1000, o);
}
static void asB(const char* name, const char* call = "") {
  voice::Settings s = A.settings();
  struct { const char* who; double lat, lon; float alt; } const WHERE[] = {
      {"Rui", 38.7402, -9.1185, 96}, {"Ana", 38.6180, -9.1650, 41}, {"CT1", 38.9712, -9.4189, 157}};
  g_bHasPos = false;
  for (const auto& w : WHERE)
    if (!strncmp(name, w.who, strlen(w.who))) g_bHasPos = voice::makePosition(w.lat, w.lon, true, w.alt, 4000, g_bPos);
  s.sharePos = g_bHasPos;
  snprintf(s.name, sizeof(s.name), "%s", name);
  snprintf(s.call, sizeof(s.call), "%s", call);
  s.dutyPct = 100;  // os outros não contam aqui
  B.configure(s);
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
  putU32(c, uint32_t(crc32(0, c.data() + 4, uInt(c.size() - 4))));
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
  snprintf(path, sizeof(path), "out-voice/%02d-%s.png", ++g_shot, name);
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
  ui::lastDraw = 0;
  ui::dirty = true;
  // o histórico do nível enche-se (barras dos dois lados do botão)
  for (int i = 0; i < 14; i++) {
    g_simMs += 50;
    ui::lastDraw = 0;
    ui::dirty = true;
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
static void shot(const char* name, bool keepToast = false) {
  if (!keepToast) ui::toastText[0] = 0;
  draw();
  savePng(name);
  layoutProbe();
}
static int g_fail = 0;
static void check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "OK:" : "FALHOU:", what);
  if (!ok) g_fail++;
}

static void applyA() {
  voice::keyFromPassphrase(vcfg::get().pass, g_key);
  voice::Settings s;
  vcfg::toEngine(vcfg::get(), s, g_key);
  A.configure(s);
}

int main() {
  if (const char* sd = getenv("FIELDDECK_SD")) g_sdRoot = sd;
  mkdir("out-voice", 0755);
  const bool en = getenv("FIELDDECK_LANG_EN") != nullptr;
  vcfg::Config& c = vcfg::get();
  c.lang = en;
  c.sharePos = true;  // A partilha a sua posição (Lisboa)
  g_gps.present = g_gps.fix = true;
  g_gps.lat = 38.7223;
  g_gps.lon = -9.1393;
  g_gps.altM = 62;
  g_gps.hasAlt = true;
  g_gps.sats = 9;
  g_gps.hdop = 1.1f;
  g_gps.fixAgeMs = 1000;
  snprintf(c.name, sizeof(c.name), "CT7BRA T-Deck");
  snprintf(c.call, sizeof(c.call), "CT7BRA");
  // senha ao acaso (nunca uma senha verdadeira nas capturas)
  voice::randomPassphrase(c.pass, sizeof(c.pass), platform::random32);
  uint8_t* pa = static_cast<uint8_t*>(calloc(1, voice::POOL_BYTES));
  uint8_t* pb = static_cast<uint8_t*>(calloc(1, voice::POOL_BYTES));
  g_sa.begin(pa);
  g_sb.begin(pb);
  voice::Hooks ha;
  ha.send = sendA;
  ha.channelBusy = notBusy;
  ha.nowMs = nowMs;
  ha.epoch = epochNow;
  ha.position = posA;
  voice::Hooks hb = ha;
  hb.send = sendB;
  hb.position = posB;
  A.begin(ha, &g_sa, 0xC7B4A001);
  B.begin(hb, &g_sb, 0x52554901);
  applyA();
  asB("Rui");

  ui::VoiceDeps deps{};
  deps.eng = &A;
  deps.talk = [](bool on) {
    if (on) return A.talkStart();
    A.talkStop();
    return true;
  };
  deps.play = [](uint32_t id) { A.play(id); };
  deps.stopPlay = [] { A.stopPlay(); };
  deps.remove = [](uint32_t id) { g_sa.remove(id); };
  deps.micLevel = [] { return g_mic; };
  deps.playLevel = [] { return g_play; };
  deps.micOk = [] { return true; };
  deps.radioOk = [] { return true; };
  deps.applyCfg = applyA;
  deps.saveCfg = [] {};
  deps.reboot = [] {};
  deps.rebootToLauncher = [] { return true; };
  deps.sdOk = [] { return true; };
  deps.savedCount = [] { return 7; };
  deps.touchEnabled = [] { return true; };
  deps.setTouch = [](bool) {};
  deps.setFav = [](uint32_t id, bool on) {
    voice::Message* m = g_sa.byId(id);
    if (!m || !m->done) return -1;
    if (on && !m->fav && g_sa.favCount() >= voice::MAX_FAVS) return 0;
    m->fav = on;
    g_sa.touch();
    return 1;
  };
  deps.exportWav = [](uint32_t) { g_exportPct = 0; return true; };
  deps.exportPct = [] { return g_exportPct; };
  deps.clearMsgs = [] {
    int n = 0;
    for (int i = g_sa.count() - 1; i >= 0; i--)
      if (!g_sa.at(i)->fav && g_sa.at(i)->done) { g_sa.remove(g_sa.at(i)->id); n++; }
    return n;
  };
  ui::begin(deps);
  // make layout-check: os avisos das cinco apps (um por linha) cabem em 3 linhas? (a letra é a mesma em todas)
  if (const char* lt = getenv("LAYOUT_TOASTS")) {
    FILE* f = fopen(lt, "r");
    char l[400];
    while (f && fgets(l, sizeof(l), f)) {
      l[strcspn(l, "\n")] = 0;
      if (l[0]) ui::toastSet(l, 1);
    }
    if (f) fclose(f);
    return 0;
  }
  ui::splash("CT7BRA T-Deck");
  ui::splash(SL("Teclado OK", "Keyboard OK"));
  ui::splash(SL("Microfone OK \xC2\xB7 altifalante OK \xC2\xB7 Codec2 1200", "Microphone OK \xC2\xB7 speaker OK \xC2\xB7 Codec2 1200"));
  ui::splash("LoRa 869.525 MHz \xC2\xB7 SF7 \xC2\xB7 250 kHz");
  ui::splash(SL("SD OK (as falas ficam em /fielddeck/voz)", "SD OK (messages go to /fielddeck/voz)"));
  {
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

  // ── histórico: algumas falas no grupo ─────────────────────────────────────
  check(A.realtimeLink(), "SF7/250 a 1200 bps d\xC3\xA1 para tempo real");
  asB("Rui");
  talk(B, 6.2, 125, true, -92, 7.0f);
  drain();
  g_simMs += 95000;
  talk(A, 4.4, 150);
  settle(4000);  // o Rui confirma
  g_simMs += 56000;
  {  // a Ana tem o seu T-Deck (outro emissor)
    voice::Hooks hb;
    hb.send = sendB;
    hb.channelBusy = notBusy;
    hb.nowMs = nowMs;
    hb.epoch = epochNow;
    hb.position = posB;
    B.begin(hb, &g_sb, 0x414E4101, 8u << 16);
    asB("Ana \xF0\x9F\x8F\x95");
    g_drop = 3;
    talk(B, 8.6, 190, true, -116, -4.5f);
    g_drop = 0;
    B.begin(hb, &g_sb, 0x52554901, 3u << 16);  // de volta ao T-Deck do Rui
  }
  g_simMs += 15000;
  A.service();
  drain();
  g_simMs += 140000;
  asB("Rui");
  talk(B, 3.1, 120, true, -90, 8.0f);
  drain();
  g_simMs += 30000;
  talk(A, 2.2, 150);
  settle(4000);
  g_simMs += 41000;
  {  // um que chegou com o ecrã apagado: fica por ouvir
    voice::Settings s = A.settings();
    s.autoPlay = false;
    A.configure(s);
    asB("Marta");  // outro T-Deck (outro emissor), sem GPS
    voice::Hooks hb;
    {
      hb.send = sendB;
      hb.channelBusy = notBusy;
      hb.nowMs = nowMs;
      hb.epoch = epochNow;
      hb.position = posB;
      B.begin(hb, &g_sb, 0x4D415254, 9u << 16);
      asB("Marta");
    }
    talk(B, 5.0, 210, true, -101, 3.0f);
    hb.position = posB;
    B.begin(hb, &g_sb, 0x52554901, 3u << 16);  // de volta ao T-Deck do Rui (e dos outros)
    applyA();
  }
  check(g_sa.count() == 6, "6 falas na lista");
  check(g_sa.at(2)->hasPos && fabs(g_sa.at(2)->pos.lat() - 38.7402) < 1e-6, "a do Rui chegou com a posi\xC3\xA7\xC3\xA3o");
  check(!g_sa.at(0)->hasPos, "a da Marta chegou sem posi\xC3\xA7\xC3\xA3o");
  check(g_sa.at(1)->mine && g_sa.at(1)->hasPos, "a nossa leva a posi\xC3\xA7\xC3\xA3o de Lisboa");
  check(g_sa.at(3)->lossPct() > 10, "a da Ana chegou com perdas");
  check(g_sa.at(1)->nHeard == 1 && !strcmp(g_sa.at(1)->heardBy[0].name, "Rui"), "o Rui confirmou a nossa fala");

  // ── Falar ─────────────────────────────────────────────────────────────────
  ui::tab = ui::T_TALK;
  g_simMs += 20000;
  shot("falar");
  // a falar: o micro com nível
  g_mic = 0.55f;
  talk(A, 3.4, 150, false);
  for (int i = 0; i < 12; i++) {
    g_mic = 0.25f + 0.6f * fabsf(sinf(i * 0.9f));
    ui::levels[i] = 0.2f + 0.7f * fabsf(sinf(i * 1.3f + 0.4f));
  }
  ui::levelMs = g_simMs + 100000;  // não mexe no histórico na captura
  shot("falar-a-gravar");
  check(A.talking() && A.txMessage() && A.txMessage()->packets == 0, "a gravar: ainda nada saiu");
  A.talkStop();
  // ao largar: o 1.º pacote sai, os outros esperam a pausa
  A.service();
  deliver();
  check(A.sending() && A.txSent() == 1 && A.txPlanned() >= 2, "a enviar: um pacote de cada vez");
  for (int i = 0; i < 12; i++) ui::levels[i] = 0;
  shot("falar-a-enviar");
  for (int i = 0; i < 40000 && A.sending(); i++) { A.service(); g_simMs += 5; deliver(); }
  ui::levelMs = 0;
  g_mic = 0;
  asB("Rui");
  settle(4000);
  g_simMs += 5000;
  // a ouvir: o Rui fala; quando a fala chega toda, o A toca-a
  asB("Rui");
  talk(B, 2.3, 120, true, -94, 6.5f);
  check(A.playingId() == g_sa.at(0)->id && g_sa.at(0)->done, "a fala do Rui toca quando chega toda");
  {
    uint8_t f[8];
    for (int i = 0; i < 30; i++) A.pull(f);
  }
  g_play = 0.6f;
  for (int i = 0; i < 12; i++) ui::levels[i] = 0.15f + 0.55f * fabsf(sinf(i * 1.1f + 2));
  ui::levelMs = g_simMs + 100000;
  shot("falar-a-ouvir");
  drain();
  ui::levelMs = 0;
  g_play = 0;

  // ── Mensagens ─────────────────────────────────────────────────────────────
  g_simMs += 4000;
  ui::tab = ui::T_MSGS;
  ui::msgSel = 0;
  shot("mensagens");
  // favorita (F) e exportar (W): a estrela no cartão e a barra da exportação
  ui::msgSel = 1;
  key('f');
  check(g_sa.at(1)->fav && g_sa.favCount() == 1, "F marca a favorita");
  key('w');
  check(g_exportPct == 0, "W come\xC3\xA7" "a a exportar");
  g_exportPct = 45;
  shot("mensagens-favorita");
  g_exportPct = -1;
  ui::msgSel = 4;
  key('\r');
  {
    uint8_t f[8];
    for (int i = 0; i < 70; i++) A.pull(f);
  }
  g_play = 0.7f;
  shot("mensagens-a-ouvir");
  A.stopPlay();
  g_play = 0;

  // ── Mapa: o Rui e a Ana, com a nossa posição em Lisboa ───────────────────
  ui::tab = ui::T_MAP;
  ui::mapFocus = 0;
  for (int i = 0; i < g_sa.count(); i++)
    if (!strcmp(g_sa.at(i)->name, "Rui")) ui::mapFocus = g_sa.at(i)->sender;
  {
    ui::MapScene ms = ui::buildScene();
    check(ms.n == 2 && ms.focus >= 0 && ms.haveMe, "o mapa tem o Rui e a Ana, e a nossa posi\xC3\xA7\xC3\xA3o");
  }
  shot("mapa");
  ui::msgSel = 0;
  ui::tab = ui::T_MSGS;
  key('m');
  check(ui::tab == ui::T_MAP, "M nas Mensagens abre o mapa");

  // ── Tempo no ar ───────────────────────────────────────────────────────────
  ui::tab = ui::T_AIR;
  ui::airSel = 0;
  shot("tempo-no-ar");

  // ── Configuração ──────────────────────────────────────────────────────────
  ui::tab = ui::T_CONFIG;
  ui::cfgSel = ui::CF_NAME;
  ui::cfgTop = 0;
  shot("configuracao");
  ui::cfgSel = ui::CF_NEWPASS;
  key('\r');
  check(strlen(c.pass) == 19 && ui::showPass, "senha nova gerada e \xC3\xA0 vista");
  ui::cfgSel = ui::CF_FP;  // a impressão da chave à vista, por baixo da senha
  shot("configuracao-senha");
  ui::cfgSel = ui::CF_SOS;
  shot("configuracao-posicao");

  // ── Emergência: E arma, a fala sai com a posição e repete-se ──────────────
  ui::tab = ui::T_TALK;
  key('e');
  check(A.sosArmed(), "E no Falar arma a emerg\xC3\xAAncia");
  talk(A, 8, 150);
  settle(4000);
  check(A.sosActive() && A.sosSent() == 1 && g_sa.byId(A.sosMsg())->sos, "a de emerg\xC3\xAAncia saiu");
  check(g_sb.at(0)->hasPos, "chegou com a posi\xC3\xA7\xC3\xA3o");
  g_simMs += 72000;
  ui::toastText[0] = 0;
  shot("falar-emergencia");
  ui::tab = ui::T_MSGS;
  ui::msgSel = 0;
  shot("mensagens-emergencia");
  ui::tab = ui::T_TALK;
  key('e');
  check(!A.sosActive(), "E outra vez cancela");
  ui::toastText[0] = 0;

  // canal lento e 1 %: o tempo no ar acaba
  c.profile = vcfg::P_EU1;
  c.sf = 10;
  c.powerDbm = 14;
  applyA();
  check(!A.realtimeLink(), "SF10 a 1 %: s\xC3\xB3 mensagens");
  ui::tab = ui::T_AIR;
  ui::airSel = 3;
  {  // as falas da última meia hora a SF10 (pior SNR −4,5 dB): sobra folga, sugere SF9
    uint8_t keep[voice::MAX_MSGS];
    for (int i = 0; i < g_sa.count(); i++) keep[i] = g_sa.at(i)->sf, const_cast<voice::Message*>(g_sa.at(i))->sf = 10;
    const ui::SfAdvice adv = ui::sfAdvice();
    check(adv.sf == 9 && adv.worst < -4, "SF10 com SNR de -4,5 dB: sugere SF9");
    shot("tempo-no-ar-lento");
    for (int i = 0; i < g_sa.count(); i++) const_cast<voice::Message*>(g_sa.at(i))->sf = keep[i];
  }
  ui::tab = ui::T_TALK;
  g_simMs += 1000;
  talk(A, 40, 150);
  g_simMs += 2000;
  talk(A, 10, 150);  // o resto do tempo no ar
  check(A.canTalk() == voice::TB_DUTY, "sem tempo no ar depois de falar muito a 1 %");
  ui::toastText[0] = 0;
  shot("falar-sem-tempo");

  // radioamador: sem cifra e com o indicativo
  c.profile = vcfg::P_HAM;
  c.sf = 7;
  c.bwKHz = 125;
  c.powerDbm = 22;
  applyA();
  ui::tab = ui::T_TALK;
  shot("falar-radioamador");
  ui::tab = ui::T_CONFIG;
  ui::cfgSel = ui::CF_PROFILE;
  ui::cfgTop = 0;
  shot("configuracao-radioamador");

  // sem senha
  c.profile = vcfg::P_EU10;
  c.pass[0] = 0;
  applyA();
  ui::tab = ui::T_TALK;
  shot("falar-sem-senha");
  voice::randomPassphrase(c.pass, sizeof(c.pass), platform::random32);
  applyA();

  // tema claro
  c.theme = 1;
  ui::tab = ui::T_MSGS;
  ui::msgSel = 1;
  shot("tema-claro-mensagens");
  c.theme = 0;

  // ajuda de teclas no Falar
  key('1');
  key('?');
  shot("ajuda-teclas");
  key('?');
  free(pa);
  free(pb);
  printf("%s\n", g_fail ? "HOUVE FALHAS" : "tudo OK");
  return g_fail ? 1 : 0;
}
