// mapper_tests.cpp — a Cobertura com as duas redes simuladas ao mesmo tempo.
//
// Meshtastic (router do FieldDeck):   T-Deck ── B ── C        (C só por B)
// MeshCore (código oficial):         T-Deck ── Monsanto      Sintra (longe)
//
// O T-Deck tem um rádio só: quando uma rede está activa, a outra não chega.
// Verifica as amostras passivas, as sondas (traceroute e trace) com o SNR nos
// dois sentidos, as falhas, o alternar, o CSV e o KML.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <vector>

#include "mc_sim.h"

#include "app/automations.h"
#include "app/config.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "app/platform.h"
#include "mapper/cov.h"
#include "mapper/engine.h"
#include "mapper/net_mc.h"
#include "mapper/net_mt.h"
#include "app/spectrum.h"
#include "mesh/router.h"

uint32_t g_simMs = 1000;
uint32_t g_simEpoch0 = 1797757200;
static uint32_t g_rng = 0x2545F491;
uint32_t platform::millis32() { return g_simMs; }
uint32_t platform::epoch() { return g_simEpoch0 + g_simMs / 1000; }
uint32_t platform::random32() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}
int16_t platform::tzOffsetMin() { return 0; }

static int g_fail = 0, g_pass = 0;
#define CHECK(c)                                                              \
  do {                                                                        \
    if (c) g_pass++;                                                          \
    else { g_fail++; printf("FALHOU %s:%d  %s\n", __FILE__, __LINE__, #c); } \
  } while (0)

static uint8_t g_active = cov::NET_MT;  // o que o rádio do T-Deck está a ouvir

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
static sim::Env envM(air, 7);
static mc::Node* M;
static sim::Repeater* MONS;
static sim::Repeater* SINT;

// ── ganchos do rádio do T-Deck ──
static int g_switches = 0;
static void activateMt() {
  g_active = cov::NET_MT;
  g_mt[0]->inbox.clear();
  g_switches++;
}
static void activateMc() {
  g_active = cov::NET_MC;
  envM.radio.inbox.clear();
  g_switches++;
}
static void pollMt() { g_mt[0]->deliver(); }

static cov::Sample g_buf[500];
static cov::Store store(g_buf, 500);
static cov::Engine* eng;
static std::vector<cov::Sample> g_written;
static void onSample(const cov::Sample& s) { g_written.push_back(s); }

static void run(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 5) {
    g_simMs += 5;
    air.step();
    if (g_active != cov::NET_MC) envM.radio.inbox.clear();  // rádio noutra rede: surdo ao MeshCore
    MONS->loop();
    SINT->loop();
    for (size_t i = 1; i < g_mt.size(); i++) {
      g_mt[i]->deliver();
      g_mt[i]->mesh->loop();
    }
    if (g_active != cov::NET_MT) g_mt[0]->inbox.clear();
    eng->loop(g_simMs);
  }
}

// Espectro inventado: ruído a -121 ± 1,5, uma portadora em 865,2 a -100 e, de
// vez em quando, um pacote LoRa em 869,525 a -85.
static bool g_burst = false;
static float fakeRssi(float mhz) {
  float v = -121.0f + float(int(platform::random32() % 31) - 15) / 10.0f;
  if (fabsf(mhz - 865.2f) < 0.06f) v = -100;
  if (g_burst && fabsf(mhz - 869.525f) < 0.07f) v = -85;
  return v;
}

static int count(uint8_t net, uint8_t kind) {
  int n = 0;
  for (size_t i = 0; i < store.count(); i++) n += store.at(i).net == net && store.at(i).kind == kind;
  return n;
}
static const cov::Sample* last(uint8_t net, uint8_t kind) {
  for (size_t i = 0; i < store.count(); i++)
    if (store.at(i).net == net && store.at(i).kind == kind) return &store.at(i);
  return nullptr;
}

int main() {
  // ── CSV e KML ──
  {
    cov::Sample s;
    s.epoch = 1797757200;
    s.latE7 = 387139000;
    s.lonE7 = -91394000;
    s.net = cov::NET_MC;
    s.kind = cov::K_PROBE_OK;
    s.from = 0xA1B2C3D4;
    snprintf(s.name, sizeof(s.name), "Mons, \"R1\"");
    s.snr = 6.25f;
    s.rssi = -97;
    s.hops = 2;
    s.snrUp = -3.5f;
    s.hasUp = true;
    char line[200];
    cov::toCsv(s, line, sizeof(line));
    cov::Sample b;
    CHECK(cov::fromCsv(line, b));
    CHECK(b.net == cov::NET_MC && b.kind == cov::K_PROBE_OK && b.from == 0xA1B2C3D4 && !strcmp(b.name, s.name));
    CHECK(b.latE7 == s.latE7 && b.lonE7 == s.lonE7 && b.hops == 2 && b.rssi == -97);
    CHECK(b.hasUp && b.snrUp == -3.5f && b.snr == 6.25f);
    CHECK(!cov::fromCsv(cov::CSV_HEADER, b));
    CHECK(!cov::fromCsv("lixo", b));
    s.hasUp = false;
    s.kind = cov::K_HEARD;
    cov::toCsv(s, line, sizeof(line));
    CHECK(cov::fromCsv(line, b) && !b.hasUp && b.kind == cov::K_HEARD);
    char kml[1200];
    size_t n = cov::kmlHeader(kml, sizeof(kml), "teste");
    CHECK(n > 100 && strstr(kml, "<kml") && strstr(kml, "Style id=\"s3\""));
    snprintf(s.name, sizeof(s.name), "A<B&C");
    n = cov::kmlPlacemark(s, kml, sizeof(kml), true);
    CHECK(strstr(kml, "A&lt;B&amp;C") && strstr(kml, "-9.1394000,38.7139000") && strstr(kml, "#s0"));
    CHECK(cov::snrLevel(7) == 0 && cov::snrLevel(2) == 1 && cov::snrLevel(-4) == 2 && cov::snrLevel(-12) == 3);
  }
  // ── anel ──
  {
    cov::Sample tb[3];
    cov::Store st(tb, 3);
    for (int i = 0; i < 5; i++) {
      cov::Sample s;
      s.rssi = int16_t(i);
      st.add(s);
    }
    CHECK(st.count() == 3 && st.at(0).rssi == 4 && st.at(2).rssi == 2);
    CHECK(st.stats(cov::NET_MT).heard == 5);
  }
  // ── relógio das sondas ──
  {
    cov::ProbeClock pc;
    cov::ProbePlan p;
    p.everyM = 200;
    p.everyS = 120;
    p.minGapS = 30;
    CHECK(pc.due(0, true, 38.7, -9.1, p));
    pc.mark(0, true, 38.7, -9.1);
    CHECK(!pc.due(20000, true, 38.71, -9.1, p));   // andou 1 km mas só passaram 20 s
    CHECK(pc.due(31000, true, 38.71, -9.1, p));    // passou o mínimo e andou
    CHECK(!pc.due(31000, true, 38.7005, -9.1, p)); // 55 m: ainda não
    CHECK(pc.due(121000, false, 0, 0, p));         // sem GPS: pelo tempo
  }

  // ── espectro ──
  {
    spec::Span sp[2];
    CHECK(spec::spansFor(869.525f, 869.618f, sp, 2) == 2);
    CHECK(sp[0].startMHz == 863.0f && sp[0].bins == 71 && fabsf(sp[0].endMHz() - 870.0f) < 0.001f);
    // pormenor centrado entre as duas redes (869,57 → 869,575 na grelha de 25 kHz)
    CHECK(fabsf(sp[1].startMHz - 868.575f) < 0.001f && fabsf(sp[1].endMHz() - 870.575f) < 0.001f && sp[1].bwKHz == 62.5f);
    CHECK(spec::spansFor(869.618f, 869.618f, sp, 2) == 2 && fabsf(sp[1].startMHz + 1.0f - 869.625f) < 0.001f);
    CHECK(spec::spansFor(867.0f, 869.618f, sp, 2) == 2 && fabsf(sp[1].startMHz + 1.0f - 867.0f) < 0.001f);
    CHECK(spec::spansFor(906.875f, 910.525f, sp, 2) == 2 && fabsf(sp[0].startMHz - (908.7f - 3.5f)) < 0.01f);
    static spec::Spectrum s;
    spec::Span eu;
    s.configure(eu);
    CHECK(s.binOf(863.0f) == 0 && s.binOf(870.0f) == 70 && s.binOf(862.0f) == -1 && s.binOf(869.525f) == 65);
    CHECK(fabsf(s.freqOf(22) - 865.2f) < 0.001f);
    int done = 0;
    for (int i = 0; i < 200; i++) done += s.step(fakeRssi, 12);  // 2400 medições = 33 varrimentos
    CHECK(done == 33 && s.sweeps == 33 && s.rowsFilled == 33);
    CHECK(fabsf(s.noiseFloor() + 122) < 1.5f);
    CHECK(s.strongest() == 22 && s.peak[22] == -100);
    CHECK(s.peak[65] < -118);  // ainda sem pacotes
    g_burst = true;
    for (int i = 0; i < 6; i++) s.step(fakeRssi, 12);
    g_burst = false;
    CHECK(s.peak[65] == -85);                      // o máximo ficou
    for (int i = 0; i < 12; i++) s.step(fakeRssi, 12);
    CHECK(s.cur[65] < -118);                       // o pacote acabou
    CHECK(s.floor_[65] < -118);                    // e o fundo não subiu
    bool sawBurst = false;
    for (int r = 0; r < s.rowsFilled; r++) sawBurst |= s.row(r)[65] == -85;
    CHECK(sawBurst && s.row(0)[22] == -100);
    s.resetPeaks();
    CHECK(s.peak[65] < -118);
    // modo fixo: um ponto a cada 50 ms com o máximo da janela
    s.fixed = true;
    s.fixedMHz = 869.525f;
    s.fixedReset();
    uint32_t t = 0;
    for (int i = 0; i < 100; i++, t += 10) {
      g_burst = i >= 40 && i < 43;
      s.tick(fakeRssi, 12, t);
    }
    g_burst = false;
    CHECK(s.histN >= 18 && s.histN <= 21);
    CHECK(s.fixedMax == -85 && s.fixedFloor < -118);
    CHECK(spec::tickIntervalMs(1) == 0 && spec::tickIntervalMs(3) == 1000 && spec::tickIntervalMs(40) == 100);
    CHECK(spec::tickIntervalMs(15) < spec::tickIntervalMs(10));
    // indicadores do canal: 869,525 MHz a 250 kHz = bins 64…66 (869,4 … 869,6)
    s.fixed = false;
    s.configure(eu);
    for (int i = 0; i < 60; i++) s.step(fakeRssi, 12);
    int b0, b1;
    CHECK(spec::channelBins(s, 869.525f, 250, b0, b1) && b0 == 64 && b1 == 66);
    CHECK(spec::channelBins(s, 869.618f, 62.5f, b0, b1) && b0 == 66 && b1 == 66);
    CHECK(!spec::channelBins(s, 900.0f, 250, b0, b1));
    CHECK(fabsf(spec::channelFloor(s, 869.525f, 250) + 122) < 2);
    CHECK(spec::strongestOutside(s, 869.525f, 250) == 22);
    CHECK(spec::strongestOutside(s, 865.2f, 125) != 22);
    CHECK(spec::snrLimitDb(7) == -7.5f && spec::snrLimitDb(11) == -17.5f && spec::snrLimitDb(12) == -20.0f);
    CHECK(fabsf(spec::minSignalDbm(-120, 125, 250, 11) - (-120 + 3.01f - 17.5f)) < 0.05f);
    CHECK(spec::subBandOf(869.525f) && !strcmp(spec::subBandOf(869.525f)->label, "10%"));
    CHECK(spec::subBandOf(868.1f) && !spec::subBandOf(867.0f));
    spec::Occupancy oc;
    CHECK(oc.pct() == -1);
    for (int i = 0; i < 100; i++) oc.add(i % 4 == 0);
    CHECK(oc.pct() == 25);
    for (int i = 0; i < 200; i++) oc.add(false);
    CHECK(oc.pct() == 0 && oc.n == spec::Occupancy::N);
  }

  // ── as duas redes ──
  config::reset();
  config::get().role = mesh::ROLE_CLIENT;  // o B retransmite (por omissão o FieldDeck não)
  g_mt.push_back(new MtSim(0, 0xA1A1A1A1));
  g_mt.push_back(new MtSim(1, 0xB2B2B2B2));
  g_mt.push_back(new MtSim(2, 0xC3C3C3C3));
  g_mtLink[0][1] = 7.5f;
  g_mtLink[1][0] = 6.0f;
  g_mtLink[1][2] = 4.0f;
  g_mtLink[2][1] = 4.25f;

  mc::defaults(mc::config());
  M = new mc::Node(envM.radio, envM.clock, envM.rng, envM.rtc, envM.mgr, envM.tables);
  M->begin(nullptr, 0);
  M->setName("T-Deck CT7");
  MONS = new sim::Repeater(air, 101, "Monsanto", "x", 38.73, -9.19);
  SINT = new sim::Repeater(air, 102, "Sintra", "x", 38.80, -9.38);
  air.link(&envM.radio, &MONS->env.radio, 8.0f);  // Monsanto ouve-nos a 7,3 dB (link() tira 0,7 no regresso)
  air.link(&MONS->env.radio, &SINT->env.radio, 5.0f);

  cov::MtPort mt(*g_mt[0]->mesh, g_mt[0]->db, activateMt, pollMt);
  cov::McPort mc(*M, activateMc);
  cov::Engine engine(store, &mt, &mc);
  eng = &engine;
  engine.onSample = onSample;
  engine.settings.mode = cov::MODE_MT;
  engine.settings.plan.everyM = 0;
  engine.settings.plan.everyS = 40;
  engine.setPosition(true, 38.7139, -9.1394, 1797757200);
  engine.begin(g_simMs);
  CHECK(engine.active() == cov::NET_MT);

  // 1. Meshtastic, passivo: o B e o C anunciam-se (o C chega por B).
  g_mt[1]->mesh->sendNodeInfo();
  run(3000);
  g_mt[2]->mesh->sendNodeInfo();
  run(5000);
  CHECK(count(cov::NET_MT, cov::K_HEARD) >= 2);
  const cov::Sample* h = last(cov::NET_MT, cov::K_HEARD);
  CHECK(h && h->latE7 == 387139000 && h->epoch > 0);
  CHECK(engine.lastHeard(cov::NET_MT).have);
  // O MeshCore não chega enquanto estamos no Meshtastic.
  MONS->advertise();
  run(3000);
  CHECK(count(cov::NET_MC, cov::K_HEARD) == 0);

  // 2. Sonda Meshtastic: traceroute ao C (por B): SNR nos dois sentidos.
  engine.settings.target[cov::NET_MT] = 0xC3C3C3C3;
  run(20000);
  const cov::Sample* pr = last(cov::NET_MT, cov::K_PROBE_OK);
  CHECK(pr != nullptr);
  if (pr) {
    printf("  MT sonda: volta %.2f dB, ida %.2f dB, %d saltos, %s\n", pr->snr, pr->snrUp, pr->hops, pr->name);
    CHECK(pr->from == 0xC3C3C3C3 && pr->hops == 1);
    CHECK(pr->hasUp && pr->snrUp == 7.5f);  // o B ouviu-nos a 7,5
    CHECK(pr->snr == 6.0f);                // ouvimos o B a 6,0
  }
  CHECK(engine.lastProbe(cov::NET_MT).ok == 1);
  {  // a rota para o mapa: nós → B → C e a volta C → B → nós, com o SNR de cada salto
    cov::RouteHop r[8];
    const int n = mt.lastRoute(false, r, 8);
    CHECK(n == 3 && r[0].me && !r[1].me && !r[2].me);
    CHECK(n == 3 && r[1].hasSnr && r[1].snr == 7.5f && !r[0].hasSnr);
    const int nb = mt.lastRoute(true, r, 8);
    CHECK(nb == 3 && !r[0].me && r[2].me && r[2].hasSnr && r[2].snr == 6.0f);
  }
  // O eco do nosso próprio traceroute (retransmitido pelo B) não é amostra.
  for (size_t i = 0; i < store.count(); i++) CHECK(store.at(i).from != 0xA1A1A1A1);
  // O C só chega por B: quem ouvimos foi o B.
  CHECK(!strcmp(engine.lastHeard(cov::NET_MT).heard.name, "b2b2") || engine.lastHeard(cov::NET_MT).heard.from == 0xB2B2B2B2);

  // 3. Sonda sem resposta.
  engine.settings.target[cov::NET_MT] = 0xDEADBEEF;
  run(90000);
  CHECK(count(cov::NET_MT, cov::K_PROBE_FAIL) >= 1);

  // 4. MeshCore: o advert do Monsanto entra (contacto) e é uma amostra.
  engine.setMode(cov::MODE_MC, g_simMs);
  CHECK(engine.active() == cov::NET_MC && g_active == cov::NET_MC);
  engine.settings.target[cov::NET_MT] = 0;
  MONS->advertise();
  run(3000);
  CHECK(count(cov::NET_MC, cov::K_HEARD) >= 1);
  const cov::Sample* mh = last(cov::NET_MC, cov::K_HEARD);
  CHECK(mh && !strcmp(mh->name, "Monsanto"));
  // Enquanto isso o Meshtastic não chega.
  const int mtHeard = count(cov::NET_MT, cov::K_HEARD);
  g_mt[1]->mesh->sendNodeInfo();
  run(3000);
  CHECK(count(cov::NET_MT, cov::K_HEARD) == mtHeard);

  // 5. Trace ao Monsanto: ele diz como nos ouviu, nós medimos a volta.
  cov::Candidate cand[8];
  const int nc = engine.port(cov::NET_MC).candidates(cand, 8);
  CHECK(nc >= 1 && !strcmp(cand[0].name, "Monsanto"));
  engine.settings.target[cov::NET_MC] = nc ? cand[0].id : 0;
  run(8000);
  const cov::Sample* mp = last(cov::NET_MC, cov::K_PROBE_OK);
  CHECK(mp != nullptr);
  if (mp) {
    printf("  MC sonda: volta %.2f dB, ida %.2f dB, %d saltos, %s\n", mp->snr, mp->snrUp, mp->hops, mp->name);
    CHECK(mp->hasUp && mp->snrUp == 8.0f);   // Monsanto ouviu-nos a 8 (×4 inteiro)
    CHECK(mp->snr > 7.2f && mp->snr < 7.4f);  // nós ouvimo-lo a 7,3
    CHECK(!strcmp(mp->name, "Monsanto"));
  }
  {  // a rota: nós → Monsanto (com posição) e a volta
    cov::RouteHop r[8];
    const int n = mc.lastRoute(false, r, 8);
    CHECK(n == 2 && r[0].me && r[1].hasPos && fabs(r[1].lat - 38.73) < 1e-4 && r[1].hasSnr && r[1].snr == 8.0f);
    const int nb = mc.lastRoute(true, r, 8);
    CHECK(nb == 2 && r[0].hasPos && r[1].me && r[1].hasSnr && r[1].snr > 7.2f && r[1].snr < 7.4f);
  }
  // A resposta ao trace não conta como "ouvido" (o caminho dela são SNRs).
  CHECK(!strcmp(engine.lastHeard(cov::NET_MC).heard.name, "Monsanto"));
  // 6. Sintra não é vizinho: o trace direto falha.
  SINT->advertise();
  run(4000);
  ContactInfo ci;
  uint32_t sintKey = 0;
  for (int i = 0; i < M->contactCount(); i++)
    if (M->contactAt(i, ci) && !strcmp(ci.name, "Sintra")) sintKey = mc::Node::keyOf(ci.id.pub_key);
  CHECK(sintKey != 0);
  const int okBefore = count(cov::NET_MC, cov::K_PROBE_OK);
  engine.settings.target[cov::NET_MC] = sintKey;
  engine.probeNow();
  run(15000);
  CHECK(count(cov::NET_MC, cov::K_PROBE_FAIL) >= 1);
  CHECK(count(cov::NET_MC, cov::K_PROBE_OK) == okBefore);

  // 7. Alternar: muda de rede de 20 em 20 s (sem cortar uma sonda a meio).
  engine.settings.target[cov::NET_MC] = 0;
  engine.settings.altSec = 20;
  const int sw0 = g_switches;
  engine.setMode(cov::MODE_ALT, g_simMs);
  run(65000);
  CHECK(g_switches - sw0 >= 3 && g_switches - sw0 <= 4);
  CHECK(engine.switchInMs(g_simMs) <= 20000);

  // 8. Sem GPS: não há amostras (não se sabe onde), mas o último ouvido actualiza.
  engine.setMode(cov::MODE_MT, g_simMs);
  engine.setPosition(false, 0, 0, 0);
  const size_t before = store.count();
  g_mt[1]->mesh->sendNodeInfo();
  run(3000);
  CHECK(store.count() == before);

  // 9. Pausa (espectro): as redes param e nada entra; ao retomar, a rede volta ao rádio.
  engine.setPosition(true, 38.7139, -9.1394, 1797757200);
  engine.setMode(cov::MODE_MT, g_simMs);
  const int swP = g_switches;
  engine.pause(true, g_simMs);
  CHECK(engine.paused());
  const size_t beforeP = store.count();
  g_mt[1]->mesh->sendNodeInfo();
  run(3000);
  CHECK(store.count() == beforeP);
  engine.setMode(cov::MODE_MC, g_simMs);       // escolhida em pausa: o rádio só muda ao retomar
  CHECK(g_switches == swP);
  engine.pause(false, g_simMs);
  CHECK(!engine.paused() && engine.active() == cov::NET_MC && g_active == cov::NET_MC && g_switches == swP + 1);
  MONS->advertise();
  run(3000);
  CHECK(store.count() > beforeP);

  // Tudo o que entrou no anel foi também para o "cartão".
  CHECK(g_written.size() == store.count());
  printf("cobertura: %d passaram, %d falharam (%u amostras)\n", g_pass, g_fail, unsigned(store.count()));
  return g_fail ? 1 : 0;
}
