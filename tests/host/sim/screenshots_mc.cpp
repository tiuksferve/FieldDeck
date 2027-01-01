// screenshots_mc — desenha a interface MeshCore verdadeira (src/mc/ui_mc.cpp)
// no Linux, com uma rede MeshCore simulada (código oficial em todos os nós).
//
// Nomes, posições e palavras-passe são inventados; as chaves são geradas na
// hora. Uso: make -C tests/host screenshots-mc  →  tests/host/sim/out-mc/*.png
#include "air_demo.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include <string>
#include <vector>

#include "../mc_sim.h"
#include "app/platform.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/power.h"
#include "hw/storage.h"
#include "ui/display.h"

// A interface entra aqui inteira para o simulador poder escolher o que mostrar.
#include "../../../src/mc/ui_mc.cpp"
#include "fake_spectrum.h"

// Linhas do arranque nas capturas em inglês (FIELDDECK_LANG_EN=1).
#define SL(pt, en) (getenv("FIELDDECK_LANG_EN") ? (en) : (pt))

// ── relógio e plataforma ────────────────────────────────────────────────────
uint32_t g_simMs = 1000;
uint32_t g_simEpoch0 = 1797757200;  // 20/12/2026 09:00 UTC
static uint32_t g_rng = 0x51ED270B;
bool input::next(InputEvent&) { return false; }  // sem teclado no simulador
uint32_t platform::millis32() { return g_simMs; }
uint32_t platform::epoch() { return g_simEpoch0 + g_simMs / 1000; }
uint32_t platform::random32() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}
int16_t platform::tzOffsetMin() { return mc::config().tzMin; }

// ── hardware falso ──────────────────────────────────────────────────────────
static const double MY_LAT = 38.7139, MY_LON = -9.1394;
static GpsState g_gps;
const GpsState& gps::state() { return g_gps; }
int power::percent() { return 81; }
float power::voltage() { return 3.99f; }
uint32_t input::lastActivityMs() { return g_simMs; }
void input::keyboardLight(bool) {}
void input::noteActivity() {}
static sound::Settings g_snd;
static int g_tones[5] = {0, 0, 0, 0, 0};
sound::Settings& sound::settings() { return g_snd; }
void sound::saveSettings() {}
void sound::play(sound::Tone t) { g_tones[t]++; }
LGFX_TDeck* LGFX_TDeck::instance = nullptr;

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

// ── a rede fictícia ─────────────────────────────────────────────────────────
static sim::Air air;
static sim::Env envMe(air, 0xC7B4A);
static mc::Node* me;
static const char* mc_heardName() {  // o canal ouvido escolhido no separador Canais
  ui::refreshChannels();
  return ui::chN ? me->heardChannel(ui::chOrder[ui::chSel]).name : "";
}
static std::vector<sim::ChatPeer*> chats;
static std::vector<sim::Repeater*> servers;

static sim::ChatPeer* rui;    // via Monsanto
static sim::ChatPeer* carla;  // vizinha direta
static sim::ChatPeer* ana;    // via Almada
static sim::ChatPeer* pedro;  // via Monsanto › Sintra
static sim::ChatPeer* joao;   // desaparece (DM sem ACK)
static sim::Repeater* mons;
static sim::Repeater* almd;
static sim::Repeater* sint;
static sim::Repeater* room;

static spec::Spectrum g_spec;
static bool g_scanning = false;
static float simRssi(float mhz) { return simBandRssi(mhz, g_simMs); }

static void step(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 10) {
    g_simMs += 10;
    if (g_scanning) g_spec.tick(simRssi, 12, g_simMs);
    air.step();
    me->loop();
    for (auto* c : chats) c->loop();
    for (auto* s : servers) s->loop();
  }
}

static float frand(float a, float b) { return a + (b - a) * float(platform::random32() % 10000) / 10000.f; }

static const char* const CHATTER[] = {
    "Bom dia malta, algu\xC3\xA9m em Lisboa?", "Teste de alcance a partir de Benfica", "Algu\xC3\xA9m ouve o repetidor de Sintra?",
    "Ouvido via Monsanto, SNR 6", "Vou p\xC3\xB4r um repetidor em Almada", "Obrigado pelo relat\xC3\xB3rio!",
    "Ligado em port\xC3\xA1til, 868 MHz", "Rede semanal \xC3\xA0s 21h", "Funciona bem com 62,5 kHz",
};

// Mais umas horas de rede: adverts e conversa nos canais.
static void background(uint32_t ms) {
  const uint32_t end = g_simMs + ms;
  while (g_simMs < end) {
    step(20000);
    uint32_t r = platform::random32() % 100;
    if (r < 10) servers[platform::random32() % servers.size()]->advertise();
    else if (r < 16) chats[platform::random32() % (chats.size() - 1)]->node->advertise(true);
    else if (r < 22) {
      auto* c = chats[platform::random32() % (chats.size() - 1)];
      c->node->sendChannel(platform::random32() % 2, CHATTER[platform::random32() % (sizeof(CHATTER) / sizeof(CHATTER[0]))]);
    }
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
  snprintf(path, sizeof(path), "out-mc/%02d-%s.png", ++g_shot, name);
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
static void type(const char* s) {
  for (; *s; s++) key(*s);
}
static uint8_t g_bleState = 0;

static void draw() {
  step(1200);
  ui::lastDraw = 0;
  ui::dirty = true;
  ui::loop();
  for (int i = 0; i < 60 && ui::animating(); i++) {  // as listas acabam de deslizar
    g_simMs += 33;
    ui::loop();
  }
}
static void tap(int x, int y) {
  draw();
  int16_t xs[1] = {int16_t(x)}, ys[1] = {int16_t(y)};
  ui::touch(1, xs, ys);
  g_simMs += 40;
  ui::touch(0, xs, ys);
  g_simMs += 400;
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

static uint32_t K(mc::Node* n) { return n->selfKey(); }
static uint32_t K(sim::Repeater* r) { return mc::Node::keyOf(r->self_id.pub_key); }

static void selectContact(uint32_t key) {
  ui::tab = ui::T_CONTACTS;
  ui::conDetail = false;
  ui::refreshContacts();
  for (int i = 0; i < ui::conN; i++)
    if (ui::conOrder[i] == key) ui::conSel = i;
}

static void openConv(uint8_t kind, uint32_t k) {
  mc::ConvKey c;
  c.kind = kind;
  c.key = k;
  ui::tab = ui::T_MSGS;
  ui::openChat(c);
}

// ── main ────────────────────────────────────────────────────────────────────
int main() {
  mkdir("out-mc", 0755);
  if (const char* sd = getenv("FIELDDECK_SD")) g_sdRoot = sd;
  mc::Config& c = mc::config();
  mc::defaults(c);
  c.lang = getenv("FIELDDECK_LANG_EN") ? 1 : 0;  // capturas em inglês ou português
  snprintf(c.name, sizeof(c.name), "CT7BRA T-Deck");
  c.channel[1].enabled = true;
  snprintf(c.channel[1].name, sizeof(c.channel[1].name), "#lisboa");
  mc::hashtagKey("#lisboa", c.channel[1].secret);
  c.channel[2].enabled = true;
  snprintf(c.channel[2].name, sizeof(c.channel[2].name), "Equipa");
  for (int i = 0; i < 16; i++) c.channel[2].secret[i] = uint8_t(platform::random32());

  g_gps.present = g_gps.fix = true;
  g_gps.lat = MY_LAT;
  g_gps.lon = MY_LON;
  g_gps.altM = 74;
  g_gps.hasAlt = true;
  g_gps.sats = 12;
  g_gps.hdop = 1.0f;
  g_gps.fixAgeMs = 800;
  g_gps.baud = 38400;
  g_gps.timeSet = true;

  me = new mc::Node(envMe.radio, envMe.clock, envMe.rng, envMe.rtc, envMe.mgr, envMe.tables);
  me->begin(nullptr, 0);
  me->setLocation(true, MY_LAT, MY_LON);

  ui::McDeps deps{};
  deps.node = me;
  deps.applyConfig = [] { me->applyConfig(); };
  deps.reboot = [] {};
  deps.rebootToLauncher = [] { return true; };
  deps.saveContacts = [] {};
  deps.radioOk = [] { return true; };
  deps.radioStats = [](ui::RadioStats& s) {  // valores de exemplo para a captura
    s.rx = 4812;
    s.crc = 131;
    s.queued = 9;
    s.late = 2;
    s.maxDelayMs = 140;
    s.loopMaxMs = 62;
  };
  deps.sdOk = [] { return true; };
  deps.spectrum = &g_spec;
  deps.scan = [](bool on) { g_scanning = on; return on; };
  deps.bleState = [] { return g_bleState; };
  deps.blePin = [] { return uint32_t(482915); };  // PIN de exemplo (no T-Deck é aleatório)
  deps.appName = [] { return "MeshCore (Android)"; };
  deps.touchEnabled = [] { return true; };
  deps.airInfo = demoAir;
  deps.dutyHeld = [] { return g_airFull; };
  ui::begin(deps);

  ui::splash(SL("Defini\xC3\xA7\xC3\xB5" "es carregadas (fd-meshcore)", "Settings loaded (fd-meshcore)"));
  char line[96];
  const uint8_t* pk = me->self_id.pub_key;
  snprintf(line, sizeof(line), "Identidade %02x%02x%02x%02x\xE2\x80\xA6 \xC2\xB7 0 contactos", pk[0], pk[1], pk[2], pk[3]);
  ui::splash(line);
  ui::splash(SL("Teclado OK \xC2\xB7 trackball OK", "Keyboard OK \xC2\xB7 trackball OK"));
  ui::splash(SL("Cart\xC3\xA3o SD OK (/fielddeck/meshcore)", "SD card OK (/fielddeck/meshcore)"));
  ui::splash(SL("GPS: u-blox a 38400 baud", "GPS: u-blox at 38400 baud"));
  ui::splash("LoRa 869.618 MHz \xC2\xB7 SF7 \xC2\xB7 62.5 kHz \xC2\xB7 4/6");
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

  // Rede: chat, repetidores e uma room. A SNR de cada ligação é fixa.
  rui = new sim::ChatPeer(air, 101, "Rui Heltec V3", 38.7480, -9.1050);
  carla = new sim::ChatPeer(air, 102, "Carla T-Echo", 38.7065, -9.1520);
  ana = new sim::ChatPeer(air, 103, "Ana Carro", 38.6700, -9.1900);
  pedro = new sim::ChatPeer(air, 104, "Pedro Sintra", 38.7980, -9.3870);
  joao = new sim::ChatPeer(air, 105, "Joao Portatil", 0, 0);
  chats = {rui, carla, ana, pedro, joao};
  mons = new sim::Repeater(air, 201, "Monsanto Rpt", "segredo", 38.7287, -9.1885);
  almd = new sim::Repeater(air, 202, "Almada Rpt", "x", 38.6790, -9.1569);
  sint = new sim::Repeater(air, 203, "Sintra Serra", "x", 38.7880, -9.3900);
  room = new sim::Repeater(air, 204, "Sala Lisboa", "sala", 38.7225, -9.1450, ADV_TYPE_ROOM);
  servers = {mons, almd, sint, room};
  air.link(&envMe.radio, &mons->env.radio, 8.5f);
  air.link(&envMe.radio, &carla->env.radio, 5.25f);
  air.link(&envMe.radio, &almd->env.radio, 3.75f);
  air.link(&envMe.radio, &joao->env.radio, -2.5f);
  air.link(&mons->env.radio, &rui->env.radio, 6.0f);
  air.link(&mons->env.radio, &sint->env.radio, 2.5f);
  air.link(&mons->env.radio, &room->env.radio, 9.0f);
  air.link(&mons->env.radio, &almd->env.radio, 4.0f);
  air.link(&sint->env.radio, &pedro->env.radio, 7.0f);
  air.link(&almd->env.radio, &ana->env.radio, -1.5f);

  // Toda a gente se anuncia.
  for (auto* s : servers) { s->advertise(); step(4000); }
  for (auto* ch : chats) { ch->node->advertise(true); step(4000); }
  me->advertise(true);
  step(8000);

  // Conversa nos canais.
  rui->node->sendChannel(0, "Bom dia malta, algu\xC3\xA9m em Lisboa?");
  step(9000);
  carla->node->sendChannel(0, "Bom dia! Aqui no Saldanha, a ouvir-te via Monsanto");
  step(9000);
  me->sendChannel(0, "Bom dia! T-Deck com MeshCore no ar \xF0\x9F\x93\xA1");
  step(9000);
  pedro->node->sendChannel(0, "Sintra a ouvir 2 saltos, SNR 7");
  step(9000);
  pedro->node->sendChannel(1, "Encontro #lisboa no s\xC3\xA1" "bado?");
  step(9000);
  ana->node->sendChannel(1, "Conta comigo, levo o repetidor port\xC3\xA1til");
  step(9000);
  me->sendChannel(2, "Teste do canal privado, ouvem?");
  step(9000);
  // Canais que o T-Deck não tem: um #hashtag comum, um que só se acha
  // procurando pelo nome e um privado.
  auto extraChannel = [](mc::Node* n, int idx, const char* name, const uint8_t* key) {
    ChannelDetails cd;
    memset(&cd, 0, sizeof(cd));
    snprintf(cd.name, sizeof(cd.name), "%s", name);
    memcpy(cd.channel.secret, key, 16);
    n->setChannel(idx, cd);
  };
  {
    uint8_t k[16];
    mc::hashtagKey("#porto", k);
    extraChannel(rui->node, 5, "#porto", k);
    mc::hashtagKey("#serra-sintra", k);
    extraChannel(pedro->node, 5, "#serra-sintra", k);
    for (int i = 0; i < 16; i++) k[i] = uint8_t(0x5A ^ (i * 29));
    extraChannel(carla->node, 5, "Clube", k);
    extraChannel(ana->node, 5, "Clube", k);
  }
  rui->node->sendChannel(5, "Algu\xC3\xA9m do Porto por aqui?");
  step(9000);
  carla->node->sendChannel(5, "Reuni\xC3\xA3o do clube \xC3\xA0s 21h");
  step(9000);
  pedro->node->sendChannel(5, "Subida \xC3\xA0 Pena domingo de manh\xC3\xA3");
  step(9000);
  ana->node->sendChannel(5, "Confirmado");
  step(9000);

  // Mensagens diretas: a primeira vai em inundação e aprende o caminho.
  me->sendDm(K(rui->node), "Ol\xC3\xA1 Rui, ouves-me bem?");
  step(10000);
  rui->node->sendDm(K(me), "Sim! Via Monsanto, SNR 6. E tu?");
  step(10000);
  me->sendDm(K(rui->node), "Perfeito, j\xC3\xA1 vou por rota direta");
  step(10000);
  rui->node->sendDm(K(me), "\xF0\x9F\x91\x8D Confirmado, chegou com ACK");
  step(10000);
  me->sendDm(K(pedro->node), "Pedro, chegas a Lisboa pelo Monsanto?");
  step(12000);
  pedro->node->sendDm(K(me), "Chego, 2 saltos: Sintra \xE2\x80\xBA Monsanto");
  step(10000);
  ana->node->sendDm(K(me), "Chego em 20 min");
  step(10000);
  // O Joao saiu de alcance: 3 tentativas sem ACK.
  air.links.erase({&envMe.radio, &joao->env.radio});
  air.links.erase({&joao->env.radio, &envMe.radio});
  me->sendDm(K(joao->node), "Joao, est\xC3\xA1s por a\xC3\xAD?");
  step(40000);

  // Room server com publicações de outros.
  sim::Repeater::Post p;
  memcpy(p.author, rui->node->self_id.pub_key, 4);
  p.ts = g_simEpoch0 - 3600 * 5;
  p.text = "Reuni\xC3\xA3o de s\xC3\xA1" "bado: 10h no Parque Eduardo VII";
  room->posts.push_back(p);
  memcpy(p.author, pedro->node->self_id.pub_key, 4);
  p.ts = g_simEpoch0 - 3600 * 2;
  p.text = "Levo um RAK com painel solar para testarmos";
  room->posts.push_back(p);
  me->login(K(room), "sala");
  step(15000);
  me->sendDm(K(room), "L\xC3\xA1 estarei com o T-Deck");
  step(10000);

  // Mais umas horas de rede para as métricas.
  background(40UL * 60 * 1000);
  // Uma DM recente para haver não lidas.
  carla->node->sendDm(K(me), "Vi o teu advert, bem-vindo ao MeshCore!");
  step(8000);
  // O aviso animado da DM (começa no ui::loop) ocupa o ecrã e o clique abriria
  // a conversa: deixa-o arrancar e fecha-o.
  draw();
  ui::notify::stop();

  // ── capturas ──
  selectContact(K(rui->node));
  ui::conSel = 0;
  shot("contactos");
  selectContact(K(rui->node));
  press(IN_CLICK);
  shot("contacto-rui");
  key(0x08);
  key('t');
  key('t');
  shot("contactos-repetidores");
  key('t');
  key('t');

  key('2');
  ui::inChat = false;
  ui::convSel = 0;
  shot("mensagens");
  openConv(mc::CONV_CHANNEL, 0);
  shot("canal-public");
  // responder: escolher a mensagem mais recente e OK, como no M-Powered
  press(IN_UP);
  press(IN_CLICK);
  check(ui::replyTo != 0, "canal: OK numa mensagem prepara a resposta");
  {
    const mc::Message* q = ui::messageById(ui::replyTo);
    char who[32];
    snprintf(who, sizeof(who), "%s", q ? ui::authorOf(*q) : "");
    type("Combinado, vou a caminho");
    shot("canal-a-responder");
    key('\r');
    step(3000);
    const mc::Message& sent = me->messageAt(me->messageCount() - 1);
    char expect[80];
    snprintf(expect, sizeof(expect), "@[%s] Combinado, vou a caminho", who);
    check(sent.mine && !strcmp(sent.text, expect), "canal: a resposta sai como @[Nome] texto");
    check(ui::replyTo == 0, "canal: depois de enviar deixa de responder");
    // e quem recebe vê a resposta com a citação
    rui->node->sendChannel(0, (std::string("@[") + me->name() + "] Boa, at\xC3\xA9 j\xC3\xA1").c_str());
    step(5000);
  }
  shot("canal-resposta");
  key(0x08);
  openConv(mc::CONV_CHANNEL, 1);
  type("Eu vou de bicicleta!");
  shot("canal-hashtag-a-escrever");
  for (int i = 0; i < 20; i++) key(0x08);
  openConv(mc::CONV_DM, K(rui->node));
  shot("dm-rui");
  key(0x08);
  openConv(mc::CONV_DM, K(joao->node));
  shot("dm-sem-ack");
  key(0x08);
  openConv(mc::CONV_ROOM, K(room));
  shot("room-sala-lisboa");
  key(0x08);
  key(0x08);

  // Repetidores: entrar no Monsanto com palavra-passe e pedir o estado.
  key('6');
  step(3000);  // o aviso anterior já saiu
  shot("repetidores");
  ui::focusKey = K(mons);
  ui::rptDetail = true;
  ui::rptMenuSel = 0;
  press(IN_CLICK);
  type("segredo");
  shot("repetidor-palavra-passe");
  key('\r');
  step(8000);
  press(IN_DOWN);
  press(IN_CLICK);
  step(8000);
  shot("repetidor-estado");
  key(0x08);

  // Canais ouvidos: o #porto tem nome sozinho; o #serra-sintra acha-se a procurar.
  key('3');
  ui::chSel = 0;
  shot("canais");
  key('b');
  type("serra-sintra");
  shot("canais-procurar");
  key('\r');
  check(ui::chSel >= 0 && !strcmp(mc_heardName(), "#serra-sintra"), "canais: procurar acha o #serra-sintra");
  shot("canais-encontrado");
  key('\r');
  check(ui::tab == ui::T_MSGS && ui::inChat, "canais: OK junta e abre a conversa");
  check(mc::config().channel[3].enabled && !strcmp(mc::config().channel[3].name, "#serra-sintra"), "canais: ficou nas defini\xC3\xA7\xC3\xB5" "es");
  key(0x08);

  // Mapa (caminho até ao Pedro: Monsanto › Sintra), radar e navegação.
  ui::focusKey = K(rui->node);
  key('4');
  press(IN_DOWN);  // um nível mais afastado: vê-se o Monsanto no caminho
  step(3000);
  shot("mapa-caminho");
  key('0');
  g_sdMaps = false;
  step(31000);
  shot("mapa-radar");
  g_sdMaps = true;
  ui::focusKey = K(pedro->node);
  key('5');
  shot("navegacao");

  key('7');
  for (int pg = 0; pg < ui::METRICS_PAGES; pg++) {
    char name[32];
    snprintf(name, sizeof(name), "metricas-%d", pg + 1);
    shot(name);
    press(IN_DOWN);
  }
  key('8');
  shot("sniffer");
  press(IN_DOWN, 3);
  press(IN_CLICK);
  shot("sniffer-detalhe");
  key(0x08);
  // ── espectro ──
  key('9');
  shot("espectro-inicio");
  check(!g_scanning, "entrar no Espectro n\xC3\xA3o p\xC3\xA1ra a rede");
  key('\r');
  check(g_scanning, "OK p\xC3\xB5" "e a varrer");
  for (int i = 0; i < 12; i++) draw();
  shot("espectro");
  press(IN_UP, 2);  // pormenor (vários passos dão o mesmo)
  check(fabsf(g_spec.span().startMHz - 868.625f) < 0.01f, "\xE2\x86\x91 d\xC3\xA1 o pormenor centrado na rede");
  key('c');
  for (int i = 0; i < 12; i++) draw();
  shot("espectro-pormenor");
  key('f');
  for (int i = 0; i < 12; i++) draw();
  shot("espectro-fixo");
  check(g_spec.fixed && fabsf(g_spec.fixedMHz - 869.618f) < 0.02f, "modo fixo no canal da rede");
  key('f');
  key('8');
  draw();
  check(!g_scanning, "sair do separador devolve o r\xC3\xA1" "dio \xC3\xA0 rede");
  // ── som e toque ──
  check(g_tones[sound::TONE_DM] > 0, "som das diretas tocou");
  key('2');
  ui::inChat = false;
  ui::convSel = 0;
  key('m');  // Public sem som
  check(!g_snd.channelOn(0) && g_snd.channelOn(1), "M tira o som s\xC3\xB3 ao Public");
  shot("mensagens-sem-som");
  tap(40, 10);
  shot("toque-separadores");
  tap(55, 100);  // Mapa (4.º, segunda fila)
  check(ui::tab == ui::T_MAP, "grelha: toque no Mapa");
  drag(160, 130, 90, 110);
  check(ui::mapFree, "arrastar desloca o mapa");
  tap(300, 170);  // centrar
  check(!ui::mapFree, "centrar volta ao centro");
  key('1');  // no mapa o 0 é o zoom automático: sair primeiro
  key('0');
  check(ui::tab == ui::T_CONFIG, "0 abre as definições");
  shot("configuracao");
  press(IN_DOWN, 4);
  shot("configuracao-radio");
  press(IN_DOWN, 7);
  shot("configuracao-hash-rota");
  press(IN_DOWN, 1);
  shot("configuracao-regiao");
  press(IN_DOWN, 1);
  shot("configuracao-canais");
  press(IN_DOWN, 27);
  shot("configuracao-som");
  g_bleState = 3;  // app MeshCore ligada por Bluetooth
  press(IN_DOWN, 8);
  shot("configuracao-app");
  // ── tema claro ──
  mc::config().theme = 1;
  key('1');
  shot("tema-claro-contactos");
  key('3');
  shot("tema-claro-canais");
  key('2');
  shot("tema-claro-mensagens");
  key('9');
  shot("tema-claro-espectro");
  key('8');
  mc::config().theme = 0;
  // Ajuda de teclas: ? no primeiro separador abre-a, qualquer tecla fecha.
  key('1');
  key('?');
  shot("ajuda-teclas");
  key('?');

  // ── rolar com o dedo: nada fica escolhido; o trackball escolhe o primeiro à vista ──
  dragStop(160, 200, 160, 128);
  shot("contactos-toque-rolar");
  press(IN_DOWN);
  shot("contactos-toque-trackball");
  drag(160, 190, 160, 110, 4);  // deslize rápido: a lista continua com inércia
  shot("contactos-toque-inercia");

  // ── conversa: rola ao píxel com o dedo ──
  openConv(mc::CONV_CHANNEL, 0);
  for (int i = 0; i < 12; i++) {
    char t[64];
    snprintf(t, sizeof(t), "Mensagem de teste %d", i);
    me->sendChannel(0, t);
    step(1500);
  }
  draw();
  {
    ui::Scroll& cs = ui::scrollOf(&ui::msgSel);
    check(cs.pos == 0 && ui::msgSel == -1, "conversa: abre no fim");
    dragStop(160, 80, 160, 117);
    const float p = cs.pos;
    check(fabsf(p - 37) < 0.5f && cs.free && ui::msgSel == -1, "conversa: segue o dedo ao pixel, sem escolher");
    shot("conversa-toque-rolar");
    press(IN_UP);
    draw();
    check(!cs.free && ui::msgSel > 0 && fabsf(cs.pos - p) < 45, "conversa: o trackball escolhe a que se ve");
    press(IN_DOWN, 20);
    draw();
    check(cs.pos == 0 && ui::msgSel == -1, "conversa: trackball ate ao fim");
  }

  // ── emoji na lista e na conversa: do tamanho da letra, sem sair da linha ──
  rui->node->sendDm(K(me), "\xF0\x9F\xA4\x96 Bot: recebido \xF0\x9F\x93\xA1\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD \xE2\x9D\xA4\xEF\xB8\x8F \xF0\x9F\x87\xB5\xF0\x9F\x87\xB9 ok");
  step(1000);
  g_simMs += 3000;
  ui::loop();
  press(IN_CLICK);  // abre a conversa
  shot("conversa-emoji");
  key(0x08);
  shot("mensagens-emoji");
  // ── duty cycle esgotado ──
  g_airFull = true;
  ui::inChat = false;
  ui::tab = ui::T_METRICS;
  ui::metricsPage = 4;
  shot("metricas-sem-tempo-no-ar");
  g_airFull = false;
  return g_checkFail ? 1 : 0;
}
