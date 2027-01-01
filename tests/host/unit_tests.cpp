// unit_tests — automações e uma rede simulada de três T-Deck (A — B — C).
// A e C não se ouvem: tudo entre eles passa por B (papel CLIENT).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "app/automations.h"
#include "app/config.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "app/persist.h"
#include "app/platform.h"
#include "hw/trackball.h"
#include "mesh/pki.h"
#include "mesh/router.h"

// ── platform falsa ──────────────────────────────────────────────────────────
static uint32_t g_ms = 1000;
static uint32_t g_rng = 0x12345678;
uint32_t platform::millis32() { return g_ms; }
static uint32_t g_epochBase = 1766200000;  // muda para simular um T-Deck desligado
static bool g_noClock = false;
uint32_t platform::epoch() { return g_noClock ? 0 : g_epochBase + g_ms / 1000; }
uint32_t platform::random32() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}
int16_t platform::tzOffsetMin() { return 0; }

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, ...)                         \
  do {                                           \
    if (cond) g_pass++;                          \
    else {                                       \
      g_fail++;                                  \
      printf("FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
      printf("" __VA_ARGS__);                       \
      printf("\n");                              \
    }                                            \
  } while (0)

// ── automações: funções puras ───────────────────────────────────────────────
static std::string norm(const char* s) {
  char out[32];
  autom::normalize(s, out, sizeof(out));
  return out;
}

static const char* fakeLookup(const char* name, void*, bool* known) {
  *known = true;
  if (!strcmp(name, "a")) return "AA";
  if (!strcmp(name, "none")) return nullptr;
  *known = false;
  return nullptr;
}

static void testAutomationsPure() {
  CHECK(norm("ping") == "ping", " ");
  CHECK(norm("  Ping!  ") == "ping", "%s", norm("  Ping!  ").c_str());
  CHECK(norm("/ping") == "ping", " ");
  CHECK(norm("ping?") == "ping", " ");
  CHECK(norm("Sinal?") == "sinal", " ");
  CHECK(norm("Posi\xC3\xA7\xC3\xA3o") == "posicao", "%s", norm("Posição").c_str());
  CHECK(norm("N\xC3\xB3s") == "nos", " ");
  CHECK(norm("?") == "?", " ");
  CHECK(norm("fiz ping ao router").empty(), " ");
  CHECK(norm("\xF0\x9F\x8F\x93").empty(), " ");
  CHECK(norm("").empty(), " ");
  CHECK(norm("abcdefghijklmnopqrstuvwxyz").empty(), "25+ letras não é palavra");

  char out[128];
  autom::render("x \xC2\xB7 {none} \xC2\xB7 {a}", fakeLookup, nullptr, out, sizeof(out));
  CHECK(!strcmp(out, "x \xC2\xB7 AA"), "[%s]", out);
  autom::render("{none} \xC2\xB7 {a} \xC2\xB7 {none}", fakeLookup, nullptr, out, sizeof(out));
  CHECK(!strcmp(out, "AA"), "[%s]", out);
  autom::render("{desconhecida} {a}", fakeLookup, nullptr, out, sizeof(out));
  CHECK(!strcmp(out, "{desconhecida} AA"), "[%s]", out);
  autom::render("l1 {a}\n{none}\nl3", fakeLookup, nullptr, out, sizeof(out));
  CHECK(!strcmp(out, "l1 AA\n\nl3"), "[%s]", out);
  // $nome: o teclado do T-Deck não tem chavetas
  autom::render("x \xC2\xB7 $none \xC2\xB7 $a: ok", fakeLookup, nullptr, out, sizeof(out));
  CHECK(!strcmp(out, "x \xC2\xB7 AA: ok"), "$nome [%s]", out);
  autom::render("custa $5 e $desconhecida, $a$a", fakeLookup, nullptr, out, sizeof(out));
  CHECK(!strcmp(out, "custa $5 e $desconhecida, AAAA"), "$ sem variável fica [%s]", out);

  char longText[400];
  memset(longText, 'a', 250);
  memcpy(longText + 195, "\xC3\xA7\xC3\xA7\xC3\xA7", 6);
  longText[250] = 0;
  autom::truncateUtf8(longText, 200);
  CHECK(strlen(longText) <= 200, "%zu", strlen(longText));
  CHECK(!strcmp(longText + strlen(longText) - 3, "\xE2\x80\xA6"), "termina em …");
}

// ── rede simulada ───────────────────────────────────────────────────────────
struct Node3;
static std::vector<Node3*> g_nodes;
static bool g_link[3][3];

struct SimRadio : RadioIface {
  int self;
  std::vector<std::vector<uint8_t>> sent;
  bool dutyOut = false;  // o rádio diz que o duty cycle se esgotou
  bool transmit(const uint8_t* buf, size_t len) override;
  bool txAllowed(size_t) override { return !dutyOut; }
};

struct Node3 {
  NodeDB db;
  MessageStore msgs;
  Metrics metrics;
  autom::Engine bot;
  SimRadio radio;
  std::unique_ptr<Mesh> mesh;
  Node3(int idx, uint32_t num) {
    radio.self = idx;
    mesh.reset(new Mesh(db, msgs, metrics, bot));
    mesh->begin(num, &radio, nullptr);
  }
};

bool SimRadio::transmit(const uint8_t* buf, size_t len) {
  sent.emplace_back(buf, buf + len);
  for (size_t j = 0; j < g_nodes.size(); j++)
    if (g_link[self][j]) g_nodes[j]->mesh->onReceive(buf, len, 6.25f - 2 * float(j), int16_t(-80 - 5 * int(j)));
  return true;
}

static void run(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 20) {
    g_ms += 20;
    for (Node3* n : g_nodes) n->mesh->loop();
  }
}

static const Message* lastMsg(Node3& n) { return n.msgs.count() ? &n.msgs.at(n.msgs.count() - 1) : nullptr; }

static void testMesh() {
  config::reset();
  Config& c = config::get();
  CHECK(c.lang == 1, "de fábrica em inglês");
  c.lang = 0;  // as respostas do bot verificam-se em português
  c.role = mesh::ROLE_CLIENT;
  c.nodeInfoMin = c.positionMin = c.telemetryMin = 0;  // sem difusões periódicas no teste
  memset(g_link, 0, sizeof(g_link));
  g_link[0][1] = g_link[1][0] = g_link[1][2] = g_link[2][1] = true;

  Node3 A(0, 0xA0A0A0A0), B(1, 0xB0B0B0B0), C(2, 0xC0C0C0C0);
  g_nodes = {&A, &B, &C};

  // NodeInfo de A chega a C por B, com o nome.
  A.mesh->sendNodeInfo();
  run(15000);
  const Node* aAtC = C.db.get(0xA0A0A0A0);
  CHECK(aAtC && aAtC->hasUser && !strcmp(aAtC->longName, "FieldDeck a0a0"), "nodeinfo A em C");
  CHECK(aAtC && aAtC->hops == 1, "A está a 1 salto de C: %d", aAtC ? aAtC->hops : -9);
  const Node* aAtB = B.db.get(0xA0A0A0A0);
  CHECK(aAtB && aAtB->hops == 0, "A directo em B");

  // Mensagem de canal: C recebe (1 salto); A ouve o eco de B → RELAYED.
  ConvKey ch;
  Message* sent = A.mesh->sendText(ch, "Ol\xC3\xA1 rede");
  CHECK(sent && sent->status == MSG_QUEUED, "fila");
  uint32_t sentId = sent->id;
  run(15000);
  const Message* got = lastMsg(C);
  CHECK(got && !strcmp(got->text, "Ol\xC3\xA1 rede") && got->hops == 1 && !got->isDm, "texto em C");
  Message* mine = A.msgs.findById(sentId, 0xA0A0A0A0);
  CHECK(mine && mine->status == MSG_RELAYED, "status A: %d", mine ? mine->status : -1);
  // B retransmitiu uma vez só, C não retransmitiu para ninguém novo
  size_t bTx = B.radio.sent.size();
  run(10000);
  CHECK(B.radio.sent.size() == bTx, "sem retransmissões repetidas");

  // DM A → C: ACK de C volta por B → DELIVERED, com latência.
  ConvKey dm;
  dm.dm = true;
  dm.peer = 0xC0C0C0C0;
  Message* d = A.mesh->sendText(dm, "s\xC3\xB3 para ti");
  uint32_t dmId = d->id;
  run(20000);
  Message* dmA = A.msgs.findById(dmId, 0xA0A0A0A0);
  CHECK(dmA && dmA->status == MSG_DELIVERED, "DM entregue: %d", dmA ? dmA->status : -1);
  CHECK(A.metrics.dmAcked == 1 && A.metrics.rttCount == 1, "rtt registado");
  const Message* dmC = lastMsg(C);
  CHECK(dmC && dmC->isDm && !strcmp(dmC->text, "s\xC3\xB3 para ti"), "DM em C");
  CHECK(C.msgs.unread(C.msgs.keyOf(*dmC, 0xC0C0C0C0), 0xC0C0C0C0) == 1, "não lida");

  // DM para um nó que não existe → FAILED depois das tentativas.
  ConvKey ghost;
  ghost.dm = true;
  ghost.peer = 0x0BADF00D;
  Message* g = A.mesh->sendText(ghost, "est\xC3\xA1s a\xC3\xAD?");
  uint32_t gid = g->id;
  run(120000);
  Message* gA = A.msgs.findById(gid, 0xA0A0A0A0);
  CHECK(gA && gA->status == MSG_FAILED, "DM sem destino falha: %d", gA ? gA->status : -1);

  // Traceroute A → C: rota [B], SNR em cada salto, ida e volta.
  CHECK(A.mesh->startTraceroute(0xC0C0C0C0), "traceroute arrancou");
  run(20000);
  const TraceState& tr = A.mesh->trace();
  CHECK(tr.phase == TraceState::DONE, "traceroute terminou: %d", tr.phase);
  CHECK(tr.rd.routeLen == 1 && tr.rd.route[0] == 0xB0B0B0B0, "rota ida via B (%u)", tr.rd.routeLen);
  CHECK(tr.rd.snrTowardsLen == 2, "SNR ida: %u", tr.rd.snrTowardsLen);
  CHECK(tr.rd.routeBackLen == 1 && tr.rd.routeBack[0] == 0xB0B0B0B0, "rota volta via B");
  CHECK(tr.rd.snrBackLen == 2, "SNR volta: %u", tr.rd.snrBackLen);
  CHECK(!A.mesh->startTraceroute(0xC0C0C0C0), "30 s entre traceroutes");

  // Automações: A liga o bot; C manda "Ping!" por DM e recebe o pong com saltos.
  c.automations.enabled = true;
  ConvKey toA;
  toA.dm = true;
  toA.peer = 0xA0A0A0A0;
  C.mesh->sendText(toA, "Ping!");
  run(20000);
  const Message* pong = lastMsg(C);
  CHECK(pong && pong->from == 0xA0A0A0A0 && strstr(pong->text, "pong") && strstr(pong->text, "1 salto"),
        "pong: %s", pong ? pong->text : "(nada)");
  CHECK(pong && pong->replyId != 0, "pong é resposta (reply_id)");
  CHECK(A.bot.logCount() == 1 && A.bot.log(0).outcome == autom::SENT, "log do bot");
  const Message* botMsg = lastMsg(A);
  CHECK(botMsg && botMsg->bot, "marcada como do bot");
  // Segundo ping logo a seguir: intervalo mínimo (30 s).
  C.mesh->sendText(toA, "ping");
  run(10000);
  CHECK(A.bot.logCount() == 2 && A.bot.log(0).outcome == autom::COOLDOWN, "cooldown: %d", A.bot.log(0).outcome);
  // Uma frase não é comando.
  C.mesh->sendText(toA, "fiz ping ao router");
  run(10000);
  CHECK(A.bot.logCount() == 2, "frase ignorada");
  // "dist" é só para favoritos.
  g_ms += 40000;
  C.mesh->sendText(toA, "dist");
  run(10000);
  CHECK(A.bot.log(0).outcome == autom::DENIED, "dist negado a não-favorito: %d", A.bot.log(0).outcome);
  // Ajuda lista os comandos.
  g_ms += 40000;
  C.mesh->sendText(toA, "ajuda");
  run(15000);
  const Message* help = lastMsg(C);
  CHECK(help && strstr(help->text, "Comandos: ping, ajuda, info"), "ajuda: %s", help ? help->text : "");
  c.automations.enabled = false;

  // Métricas de A.
  CHECK(A.metrics.rxTotal > 0 && A.metrics.txTotal > 0, "métricas");
  CHECK(A.metrics.channelUtilization(g_ms) >= 0, "ChU");
  CHECK(B.metrics.txRebroadcast > 0, "B retransmitiu");

  // CLIENT_MUTE: B deixa de retransmitir, C deixa de ouvir A.
  c.role = mesh::ROLE_CLIENT_MUTE;
  size_t before = C.msgs.count();
  A.mesh->sendText(ch, "ningu\xC3\xA9m me ouve");
  run(15000);
  CHECK(C.msgs.count() == before, "mute não retransmite");
  g_nodes.clear();
}

static void testPrivateChannel() {
  config::reset();
  Config& c = config::get();
  c.nodeInfoMin = c.positionMin = c.telemetryMin = 0;
  c.channel[1].enabled = true;
  snprintf(c.channel[1].name, sizeof(c.channel[1].name), "Privado");
  c.channel[1].pskLen = 16;
  for (int i = 0; i < 16; i++) c.channel[1].psk[i] = uint8_t(i * 7 + 3);
  memset(g_link, 0, sizeof(g_link));
  g_link[0][1] = g_link[1][0] = true;
  Node3 A(0, 0x11111111), B(1, 0x22222222);
  g_nodes = {&A, &B};
  ConvKey k;
  k.channel = 1;
  A.mesh->sendText(k, "segredo");
  run(10000);
  const Message* m = lastMsg(B);
  CHECK(m && m->channel == 1 && !strcmp(m->text, "segredo"), "canal privado");
  // B sem o canal privado: não decifra.
  c.channel[1].enabled = false;
  B.mesh->applyConfig();
  size_t before = B.msgs.count();
  A.mesh->sendText(k, "segredo 2");  // A ainda envia com o hash antigo
  run(10000);
  CHECK(B.msgs.count() == before, "sem chave não lê");
  CHECK(B.mesh->log(0).port == 0xFFFF, "logado como não decifrado");
  g_nodes.clear();
}

static void testNeighborInfo() {
  config::reset();
  Config& c = config::get();
  c.nodeInfoMin = c.positionMin = c.telemetryMin = 0;
  memset(g_link, 0, sizeof(g_link));
  g_link[0][1] = g_link[1][0] = g_link[1][2] = g_link[2][1] = true;
  Node3 A(0, 0x11111111), B(1, 0x22222222), C(2, 0x33333333);
  g_nodes = {&A, &B, &C};
  CHECK(!B.mesh->sendNeighborInfo(), "sem vizinhos n\xC3\xA3o envia");
  A.mesh->sendNodeInfo();
  run(5000);
  C.mesh->sendNodeInfo();
  run(5000);
  c.neighbor.overLora = true;
  auto heard = [&] {  // listas de vizinhos que A ouviu
    int k = 0;
    for (size_t i = 0; i < A.mesh->logCount(); i++)
      if (A.mesh->log(i).port == mesh::PORT_NEIGHBORINFO && !A.mesh->log(i).tx && strstr(A.mesh->log(i).summary, "2 ")) k++;
    return k;
  };
  CHECK(!B.mesh->neighborLoraOk() && B.mesh->sendNeighborInfo(), "h\xC3\xA1 vizinhos");
  run(5000);
  CHECK(heard() == 0, "no canal p\xC3\xBA" "blico n\xC3\xA3o sai pelo r\xC3\xA1" "dio");
  c.channel[0].pskLen = 16;
  for (int i = 0; i < 16; i++) c.channel[0].psk[i] = uint8_t(i + 9);
  for (Node3* x : g_nodes) x->mesh->applyConfig();
  CHECK(B.mesh->neighborLoraOk() && B.mesh->sendNeighborInfo(), "canal privado");
  run(5000);
  CHECK(heard() == 1, "sai pelo r\xC3\xA1" "dio e A l\xC3\xAA os 2 vizinhos");
  c.neighbor.overLora = false;
  B.mesh->sendNeighborInfo();
  run(5000);
  CHECK(heard() == 1, "desligado no r\xC3\xA1" "dio: s\xC3\xB3 para a app");
  g_nodes.clear();
  config::reset();
}

static void testFrequencyAndAirtime() {
  const mesh::Region* eu = mesh::regionByCode(3);
  for (size_t i = 0; mesh::presetAt(i); i++) {
    const mesh::Preset* p = mesh::presetAt(i);
    float f = mesh::channelFrequency(*eu, *p, p->name);
    CHECK(f >= eu->freqStart && f <= eu->freqEnd, "%s %.3f", p->name, f);
  }
  CHECK(mesh::airtimeMs(*mesh::presetByCode(8), 20) < mesh::airtimeMs(*mesh::presetByCode(1), 20), "turbo < slow");
}

// ── persistência: guardar, "desligar" uma hora, repor ───────────────────────
static void testPersistence() {
  config::reset();
  Config& c = config::get();
  c.role = mesh::ROLE_CLIENT;
  c.nodeInfoMin = c.positionMin = c.telemetryMin = 0;
  memset(g_link, 0, sizeof(g_link));
  g_link[0][1] = g_link[1][0] = true;
  g_ms = 100000;
  Node3 A(0, 0xA1A1A1A1), B(1, 0xB2B2B2B2);
  g_nodes = {&A, &B};
  B.mesh->sendNodeInfo();
  run(5000);
  ConvKey ch;
  const size_t k0 = B.radio.sent.size();
  B.mesh->sendText(ch, "mensagem do canal");
  run(5000);
  const std::vector<uint8_t> chPkt = B.radio.sent.at(k0);  // para a "ouvir" outra vez depois
  ConvKey dm;
  dm.dm = true;
  dm.peer = 0xA1A1A1A1;
  B.mesh->sendText(dm, "direta para A");
  run(5000);
  A.msgs.markRead(ch, 0xA1A1A1A1);             // o canal lido, a DM não
  ConvKey toB;
  toB.dm = true;
  toB.peer = 0xB2B2B2B2;
  run(60000);                                  // passa um minuto
  A.mesh->sendText(toB, "ainda na fila");      // não chega a sair: fica QUEUED
  const Node* bA = A.db.get(0xB2B2B2B2);
  CHECK(bA && bA->hasUser, "B conhecido em A");
  const uint32_t ageB = g_ms - bA->lastHeardMs;
  const uint32_t savedEpoch = platform::epoch();
  const size_t nNodes = A.db.count(), nMsgs = A.msgs.count();

  static uint8_t nodesBuf[MAX_NODES * sizeof(Node) + 64], msgsBuf[400000];
  persist::MemSink ns(nodesBuf, sizeof(nodesBuf)), ms(msgsBuf, sizeof(msgsBuf));
  CHECK(A.db.save(ns, g_ms, savedEpoch) && A.msgs.save(ms, g_ms, savedEpoch), "guardou");
  g_nodes.clear();

  // Reinício uma hora depois: millis() volta ao princípio, a hora é conhecida.
  g_ms = 4000;
  g_epochBase = savedEpoch + 3600 - g_ms / 1000;
  {
    Node3 A2(0, 0xA1A1A1A1), B2(1, 0xB2B2B2B2);
    g_nodes = {&A2, &B2};
    persist::MemSource nsrc(nodesBuf, ns.len), msrc(msgsBuf, ms.len);
    const int nn = A2.db.load(nsrc, g_ms, platform::epoch());
    const int nm = A2.msgs.load(msrc, g_ms, platform::epoch());
    CHECK(nn == int(nNodes) - 1 && A2.db.count() == nNodes, "n\xC3\xB3s repostos: %d (o local j\xC3\xA1 existia)", nn);
    CHECK(nm == int(nMsgs) && A2.msgs.count() == nMsgs, "mensagens repostas: %d", nm);
    const Node* b = A2.db.get(0xB2B2B2B2);
    CHECK(b && !strcmp(b->longName, "FieldDeck b2b2"), "nome de B");
    CHECK(b && g_ms - b->lastHeardMs == ageB + 3600000, "idade de B = antes + 1 h: %u", b ? g_ms - b->lastHeardMs : 0);
    CHECK(A2.msgs.unread(ch, 0xA1A1A1A1) == 0, "canal continua lido");
    CHECK(A2.msgs.unread(toB, 0xA1A1A1A1) == 1, "DM continua por ler");
    const Message* q = nullptr;
    for (size_t i = 0; i < A2.msgs.count(); i++)
      if (!strcmp(A2.msgs.at(i).text, "ainda na fila")) q = &A2.msgs.at(i);
    CHECK(q && q->status == MSG_FAILED, "a da fila passa a falhada: %d", q ? q->status : -1);
    // O mesmo pacote outra vez (retransmitido por alguém): não duplica.
    const size_t before = A2.msgs.count();
    A2.mesh->onReceive(chPkt.data(), chPkt.size(), 5.0f, -90);
    CHECK(A2.msgs.count() == before, "pacote repetido depois do rein\xC3\xADcio n\xC3\xA3o duplica");
    // A rede continua a funcionar: B fala e é actualizado.
    B2.mesh->sendText(ch, "depois de reiniciar");
    run(5000);
    CHECK(A2.msgs.count() == before + 1 && g_ms - A2.db.get(0xB2B2B2B2)->lastHeardMs < 6000, "nova mensagem e B fresco");
    g_nodes.clear();
  }

  // Reinício sem hora (sem GPS ainda): repõe sem o tempo desligado e corrige
  // quando a hora chega. O que se ouviu entretanto não envelhece.
  g_ms = 4000;
  g_noClock = true;
  {
    Node3 A3(0, 0xA1A1A1A1), C3(1, 0xC3C3C3C3);
    g_nodes = {&A3, &C3};
    persist::MemSource nsrc(nodesBuf, ns.len), msrc(msgsBuf, ms.len);
    persist::Pending pend, pendM;
    CHECK(A3.db.load(nsrc, g_ms, platform::epoch(), &pend) > 0 && pend.active(), "pendente");
    A3.msgs.load(msrc, g_ms, platform::epoch(), &pendM);
    const Node* b = A3.db.get(0xB2B2B2B2);
    CHECK(b && g_ms - b->lastHeardMs == ageB, "sem hora: s\xC3\xB3 a idade de antes");
    C3.mesh->sendNodeInfo();   // um nó novo depois do arranque
    run(10000);
    g_noClock = false;         // chegou a hora do GPS: esteve desligado 1 h
    g_epochBase = savedEpoch + 3600 - 4;
    const uint32_t extra = pend.missingMs(platform::epoch(), g_ms);
    CHECK(extra >= 3599000 && extra <= 3601000, "falta somar ~1 h: %u", extra);
    A3.db.ageLoaded(pend.loadMs, extra);
    A3.msgs.ageLoaded(pendM.loadMs, pendM.missingMs(platform::epoch(), g_ms));
    b = A3.db.get(0xB2B2B2B2);
    const uint32_t want = ageB + 3600000 + 10000;
    CHECK(b && (g_ms - b->lastHeardMs) - want + 1000 <= 2000, "B corrigido: %u (quero %u)", g_ms - b->lastHeardMs, want);
    const Node* cn = A3.db.get(0xC3C3C3C3);
    CHECK(cn && g_ms - cn->lastHeardMs < 11000, "o n\xC3\xB3 ouvido depois n\xC3\xA3o envelhece");
    g_nodes.clear();
  }

  // Ficheiro de outra versão / estragado: ignorado.
  nodesBuf[0] ^= 0xFF;
  {
    NodeDB db;
    persist::MemSource bad(nodesBuf, ns.len);
    CHECK(db.load(bad, 1000, 0) == -1 && db.count() == 0, "magia errada");
    persist::MemSource shortSrc(msgsBuf, 10);
    MessageStore st;
    CHECK(st.load(shortSrc, 1000, 0) == -1, "cabe\xC3\xA7" "alho cortado");
    persist::MemSource half(msgsBuf, sizeof(persist::Header) + sizeof(Message) + 50);
    CHECK(st.load(half, 1000, 0) == 0 || st.count() <= 1, "ficheiro cortado: s\xC3\xB3 o que est\xC3\xA1 inteiro");
  }
  // Instantes: muito velhos ficam com 20 dias; 0 continua 0.
  persist::Header h;
  h.savedMs = 50000;
  h.savedEpoch = 1000;
  const persist::Rebase rb(h, 3000, 1000 + 40 * 86400);
  CHECK(rb(0) == 0 && 3000 - rb(40000) == persist::MAX_AGE_MS, "limite de 20 dias");
  g_noClock = false;
  g_epochBase = 1766200000;
}


// ── PKI: DMs cifradas de ponta a ponta (Meshtastic 2.5+) ────────────────────
static void hexTo(uint8_t* o, const char* h) {
  for (size_t i = 0; h[2 * i]; i++) { unsigned v; sscanf(h + 2 * i, "%2x", &v); o[i] = uint8_t(v); }
}

static void testPkiVectors() {
  // Vectores do firmware oficial (test/test_crypto/test_main.cpp).
  uint8_t pub[32], priv[32], out[32], exp[32];
  hexTo(pub, "504a36999f489cd2fdbc08baff3d88fa00569ba986cba22548ffde80f9806829");
  hexTo(priv, "c8a9d5a91091ad851c668b0736c1c9a02936c0d3ad62670858088047ba057475");
  hexTo(exp, "436a2c040cf45fea9b29a0cb81b1f41458f863d0d61b453d0a982720d6d61320");
  CHECK(pki::x25519(out, priv, pub) && !memcmp(out, exp, 32), "x25519 wycheproof");
  hexTo(pub, "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f");
  hexTo(priv, "18630f93598637c35da623a74559cf944374a559114c7937811041fc8605564a");
  CHECK(!pki::x25519(out, priv, pub), "ponto fraco recusado");
  hexTo(pub, "f7e13a1a067d2f4e1061bf9936fde5be6b0c2494a8f809cbac7f290ef719e91c");
  hexTo(priv, "10300724f3bea134eb1575245ef26ff9b8ccd59849cd98ce1a59002fe1d5986c");
  hexTo(exp, "24becd5dfed9e9289ba2e15b82b0d54f8e9aacb72f5e4248c58d8d74b451ce76");
  CHECK(pki::sharedKey(priv, pub, out) && !memcmp(out, exp, 32), "SHA-256 do segredo");
  // Pacote real: decifra e volta a cifrar igual (com o mesmo extraNonce).
  uint8_t radio[38], plain[16], again[32], key[32], want[10];
  hexTo(pub, "db18fc50eea47f00251cb784819a3cf5fc361882597f589f0d7ff820e8064457");
  hexTo(priv, "a00330633e63522f8a4d81ec6d9d1e6617f6c8ffd3a4c698229537d44e522277");
  hexTo(radio, "8c646d7a2909000062d6b2136b00000040df24abfcc30a17a3d9046726099e796a1c036a792b");
  hexTo(want, "08011204746573744800");
  CHECK(pki::sharedKey(priv, pub, key), "chave partilhada");
  CHECK(pki::decrypt(key, 0x0929, 0x13b2d662, radio + 16, 22, plain) && !memcmp(plain, want, 10), "decifra pacote real");
  CHECK(pki::encrypt(key, 0x0929, 0x13b2d662, 0x2b796a03, want, 10, again) && !memcmp(again, radio + 16, 22),
        "cifra igual ao firmware");
  radio[20] ^= 1;
  CHECK(!pki::decrypt(key, 0x0929, 0x13b2d662, radio + 16, 22, plain), "etiqueta CCM apanha um bit trocado");
  // Pares gerados: as duas pontas chegam à mesma chave.
  uint8_t r1[32], r2[32], p1[32], q1[32], p2[32], q2[32], k1[32], k2[32];
  for (int i = 0; i < 32; i++) { r1[i] = uint8_t(platform::random32()); r2[i] = uint8_t(platform::random32()); }
  CHECK(pki::generate(p1, q1, r1) && pki::generate(p2, q2, r2), "gera pares");
  CHECK(pki::sharedKey(p1, q2, k1) && pki::sharedKey(p2, q1, k2) && !memcmp(k1, k2, 32), "ECDH simétrico");
}

static void setKey(Node3& n) {
  uint8_t r[32], priv[32], pub[32];
  for (int i = 0; i < 32; i++) r[i] = uint8_t(platform::random32());
  pki::generate(priv, pub, r);
  n.mesh->setPrivateKey(priv);
}

static void testPkiMesh() {
  config::reset();
  Config& c = config::get();
  c.role = mesh::ROLE_CLIENT;
  c.nodeInfoMin = c.positionMin = c.telemetryMin = 0;
  memset(g_link, 0, sizeof(g_link));
  g_link[0][1] = g_link[1][0] = g_link[1][2] = g_link[2][1] = true;
  Node3 A(0, 0xA1A1A1A1), B(1, 0xB1B1B1B1), C(2, 0xC1C1C1C1);
  g_nodes = {&A, &B, &C};
  setKey(A);
  setKey(B);
  setKey(C);

  // Sem a chave de C, a DM não sai (como o firmware 2.7): falha com 39 e pede a NodeInfo.
  ConvKey dm;
  dm.dm = true;
  dm.peer = 0xC1C1C1C1;
  Message* m = A.mesh->sendText(dm, "ol\xC3\xA1");
  CHECK(m && m->status == MSG_FAILED && m->errorReason == 39, "sem chave: falha 39 (%d/%d)", m ? m->status : -1,
        m ? m->errorReason : -1);
  run(20000);  // o pedido de NodeInfo vai e a resposta de C (com a chave) volta
  const Node* cAtA = A.db.get(0xC1C1C1C1);
  CHECK(cAtA && cAtA->hasPublicKey && !memcmp(cAtA->publicKey, C.mesh->publicKey(), 32), "A aprendeu a chave de C");
  const Node* aAtC = C.db.get(0xA1A1A1A1);
  CHECK(aAtC && aAtC->hasPublicKey, "C aprendeu a chave de A");

  // Agora sai cifrada, B retransmite sem a conseguir ler, C decifra e confirma.
  size_t bBefore = B.msgs.count();
  m = A.mesh->sendText(dm, "segredo \xF0\x9F\x94\x92");
  CHECK(m && m->pki, "DM marcada PKI");
  uint32_t id = m->id;
  run(20000);
  const Message* got = lastMsg(C);
  CHECK(got && got->isDm && got->pki && !strcmp(got->text, "segredo \xF0\x9F\x94\x92"), "C decifrou a DM");
  Message* mine = A.msgs.findById(id, 0xA1A1A1A1);
  CHECK(mine && mine->status == MSG_DELIVERED, "ACK de C: %d", mine ? mine->status : -1);
  CHECK(B.msgs.count() == bBefore, "B não vê o texto");
  // No ar: hash 0 e o texto não aparece em claro.
  bool sawPki = false, leaked = false;
  for (auto& f : A.radio.sent) {
    mesh::Header h;
    if (!mesh::unpackHeader(f.data(), f.size(), h) || h.id != id) continue;
    sawPki = h.channelHash == 0;
    leaked = memmem(f.data(), f.size(), "segredo", 7) != nullptr;
  }
  CHECK(sawPki && !leaked, "no ar: hash 0, sem texto em claro");

  // Resposta de C para A também cifrada.
  ConvKey back;
  back.dm = true;
  back.peer = 0xA1A1A1A1;
  Message* r = C.mesh->sendText(back, "recebido");
  CHECK(r && r->pki, "resposta PKI");
  run(20000);
  CHECK(lastMsg(A) && lastMsg(A)->pki && !strcmp(lastMsg(A)->text, "recebido"), "A decifrou");

  // Mensagens de canal continuam com a PSK do canal (B lê).
  ConvKey ch;
  A.mesh->sendText(ch, "para todos");
  run(15000);
  CHECK(lastMsg(B) && !lastMsg(B)->isDm && !lastMsg(B)->pki && !strcmp(lastMsg(B)->text, "para todos"), "canal normal");

  // Chave anunciada diferente: fica a primeira e marca-se (pode ser impostor).
  Node* cn = A.db.get(0xC1C1C1C1);
  mesh::User u;
  snprintf(u.longName, sizeof(u.longName), "Impostor");
  u.publicKeyLen = 32;
  memset(u.publicKey, 0x42, 32);
  u.publicKey[0] = 1;
  A.db.setUser(*cn, u);
  CHECK(cn->keyMismatch && !memcmp(cn->publicKey, C.mesh->publicKey(), 32), "chave antiga mantida, aviso");
  A.db.resetKey(*cn);
  CHECK(!cn->hasPublicKey && !cn->keyMismatch, "esquecer a chave");

  // Em modo radioamador: sem cifra, a DM vai pelo canal.
  c.isLicensed = true;
  Message* h = B.mesh->sendText(back, "73");
  CHECK(h && !h->pki && h->status == MSG_QUEUED, "radioamador: DM sem PKI");
  c.isLicensed = false;
  run(20000);
}

// O emissor tem uma chave nossa que não é a nossa (ex.: T-Deck reinstalado):
// recebemos PKI que não decifra → NAK PKI_UNKNOWN_PUBKEY e trocam-se NodeInfo.
static void testPkiUnknownSender() {
  config::reset();
  Config& c = config::get();
  c.nodeInfoMin = c.positionMin = c.telemetryMin = 0;
  memset(g_link, 0, sizeof(g_link));
  g_link[0][1] = g_link[1][0] = true;
  Node3 A(0, 0xA2A2A2A2), B(1, 0xB2B2B2B2);
  g_nodes = {&A, &B};
  setKey(A);
  setKey(B);
  // A conhece a chave de B; B não conhece A.
  Node* bAtA = A.db.touch(0xB2B2B2B2, g_ms);
  mesh::User u;
  u.publicKeyLen = 32;
  memcpy(u.publicKey, B.mesh->publicKey(), 32);
  A.db.setUser(*bAtA, u);
  ConvKey dm;
  dm.dm = true;
  dm.peer = 0xB2B2B2B2;
  Message* m = A.mesh->sendText(dm, "conheces-me?");
  uint32_t id = m->id;
  run(3000);
  Message* mine = A.msgs.findById(id, 0xA2A2A2A2);
  CHECK(mine && mine->status == MSG_FAILED && mine->errorReason == 35, "NAK 35: %d/%d", mine ? mine->status : -1,
        mine ? mine->errorReason : -1);
  run(20000);
  const Node* aAtB = B.db.get(0xA2A2A2A2);
  CHECK(aAtB && aAtB->hasPublicKey, "B aprendeu a chave de A depois do NAK");
  m = A.mesh->sendText(dm, "e agora?");
  id = m->id;
  run(20000);
  mine = A.msgs.findById(id, 0xA2A2A2A2);
  CHECK(mine && mine->status == MSG_DELIVERED, "segunda tentativa entregue: %d", mine ? mine->status : -1);
}

static void testDeleteAndChannels() {
  MessageStore st;
  for (int i = 0; i < 6; i++) {
    Message m;
    m.id = 100 + i;
    m.from = i % 2 ? 0x11 : 0x22;
    m.to = 0x99;
    m.isDm = i < 4;
    m.status = MSG_RECEIVED;
    snprintf(m.text, sizeof(m.text), "m%d", i);
    st.add(m);
  }
  ConvKey k;
  k.dm = true;
  k.peer = 0x11;
  CHECK(st.removeConversation(k, 0x99) == 2 && st.count() == 4, "apagar conversa");
  CHECK(!strcmp(st.at(0).text, "m0") && !strcmp(st.at(1).text, "m2") && !strcmp(st.at(3).text, "m5"), "ordem mantida");
  CHECK(st.unreadTotal(0x99) == 4, "não lidas acompanham");
  CHECK(st.removeAllDms() == 2 && st.count() == 2 && !st.at(0).isDm, "apagar todas as DMs");
  Message extra;
  extra.id = 999;
  st.add(extra);
  CHECK(st.count() == 3 && st.at(2).id == 999, "continua a acrescentar no sítio certo");

  config::reset();
  char err[64];
  const char* txt =
      "# canais do clube\n"
      "Clube;" "AAECAwQFBgcICQoLDA0ODw==\n"
      "Emerg,default\n"
      "  Aberto ; none \n"
      "Clube;EBESExQVFhcYGRobHB0eHw==\n";
  int n = config::importChannelText(txt, err, sizeof(err));
  const Config& c = config::get();
  CHECK(n == 4, "4 linhas importadas: %d (%s)", n, err);
  CHECK(c.channel[1].enabled && !strcmp(c.channel[1].name, "Clube") && c.channel[1].pskLen == 16 && c.channel[1].psk[0] == 0x10,
        "Clube actualizado no mesmo lugar");
  CHECK(c.channel[2].enabled && !strcmp(c.channel[2].name, "Emerg") && c.channel[2].pskLen == 1, "Emerg AQ==");
  CHECK(c.channel[3].enabled && !strcmp(c.channel[3].name, "Aberto") && c.channel[3].pskLen == 0, "Aberto sem cifra");
  CHECK(!c.channel[4].enabled, "resto livre");
  CHECK(config::importChannelText("Mau;xyz\n", err, sizeof(err)) < 0 && strstr(err, "PSK"), "PSK inválida: %s", err);
  // URL com add=true junta em vez de substituir.
  config::reset();
  config::addChannel("Primeiro", "default", err, sizeof(err));
  CHECK(config::get().channel[1].enabled, "addChannel");
}

static void testTrackballAndSearch() {
  TrackballFilter tb;
  uint32_t t = 10000;
  auto feed = [&](int u, int d, int l, int r) {
    int16_t p[4] = {int16_t(u), int16_t(d), int16_t(l), int16_t(r)};
    tb.add(p, t);
  };
  auto drain = [&](int& up, int& down, int& left, int& right) {
    for (InputKind k; (k = tb.next(t)) != IN_NONE;) {
      up += k == IN_UP; down += k == IN_DOWN; left += k == IN_LEFT; right += k == IN_RIGHT;
    }
  };
  // A rolar para baixo, com impulsos laterais a escapar: só ↓.
  int u = 0, d = 0, l = 0, r = 0;
  for (int i = 0; i < 20; i++) {
    t += 30;
    feed(0, 2, 0, i % 3 == 0 ? 2 : 0);
    drain(u, d, l, r);
  }
  CHECK(d >= 10 && l == 0 && r == 0, "vertical com ruído lateral: d=%d l=%d r=%d", d, l, r);
  // Um impulso solto não faz nada, e esquece-se.
  t += 1000;
  u = d = l = r = 0;
  feed(0, 0, 0, 1);
  drain(u, d, l, r);
  t += 800;
  feed(0, 0, 0, 1);
  drain(u, d, l, r);
  CHECK(r == 0, "impulsos soltos esquecem-se: r=%d", r);
  // Um gesto lateral curto, mesmo lento, passa.
  t += 300;
  feed(0, 0, 0, 1);
  drain(u, d, l, r);
  CHECK(r == 1, "lateral curto e lento: r=%d", r);
  // Logo a seguir a rolar na vertical, um impulso lateral perdido não passa.
  u = d = l = r = 0;
  t += 2000;
  feed(0, 3, 0, 0);
  feed(0, 0, 0, 2);
  drain(u, d, l, r);
  CHECK(d == 1 && r == 0, "lateral perdido depois de rolar: d=%d r=%d", d, r);

  // Pesquisa e filtros RF/MQTT na lista de nós.
  NodeDB db;
  db.setLocal(1);
  Node* a = db.touch(0x1234abcd, 1000);
  snprintf(a->longName, sizeof(a->longName), "Rui Heltec");
  snprintf(a->shortName, sizeof(a->shortName), "RUI");
  Node* b = db.touch(0x0badf00d, 1000);
  snprintf(b->longName, sizeof(b->longName), "Gateway Lisboa");
  b->viaMqtt = true;
  uint16_t out[8];
  CHECK(db.sorted(out, 8, NodeDB::BY_NAME, nullptr, 0, 0, false, "rui") == 1 && out[0] == 0, "procurar pelo nome");
  CHECK(db.sorted(out, 8, NodeDB::BY_NAME, nullptr, 0, 0, false, "!0bad") == 1, "procurar pelo ID");
  CHECK(db.sorted(out, 8, NodeDB::ONLY_MQTT, nullptr, 0, 0, false) == 1 && out[0] == 1, "s\xC3\xB3 MQTT");
  CHECK(db.sorted(out, 8, NodeDB::ONLY_RF, nullptr, 0, 0, false) == 1 && out[0] == 0, "s\xC3\xB3 RF");
}

// Tabela cheia: despeja o mais antigo, mas não um favorito (nem uma DM).
static uint32_t g_keepNum = 0;
static bool keepTest(uint32_t n) { return n == g_keepNum; }
static void testNodeEvictionKeepsFavorites() {
  std::unique_ptr<NodeDB> db(new NodeDB);
  db->setLocal(1);
  db->touch(1, 0);
  Node* fav = db->touch(0xFA000001, 0);  // o mais antigo de todos
  fav->hasPublicKey = true;
  g_keepNum = fav->num;
  db->setKeep(keepTest);
  for (uint32_t i = 0; db->count() < MAX_NODES; i++) db->touch(0x10000000 + i, 1000 + i);
  db->touch(0x20000000, 900000);  // cheia: um sai
  CHECK(db->count() == MAX_NODES, "despejo: a tabela fica cheia");
  CHECK(db->get(0xFA000001) && db->get(0xFA000001)->hasPublicKey, "despejo: o favorito fica, com a chave");
  CHECK(!db->get(0x10000000), "despejo: sai o mais antigo dos outros");
  CHECK(db->get(1) && db->get(0x20000000), "despejo: o local e o novo estão");
}

static void testChannelMqtt() {
  config::get() = Config();
  uint8_t k1[32], k2[16];
  for (auto& b : k1) b = uint8_t(rand());
  for (auto& b : k2) b = uint8_t(rand());
  char b1[64], b2[32], text[400], err[64];
  mesh::base64Encode(k1, 32, b1, sizeof(b1));
  mesh::base64Encode(k2, 16, b2, sizeof(b2));
  snprintf(text, sizeof(text), "# teste\nSOS;AQ==;updown\nPriv;%s;off\nSo;%s;up\nSem;AQ==\n", b1, b2);
  CHECK(config::importChannelText(text, err, sizeof(err)) == 4, "importa 4 canais com MQTT (%s)", err);
  const Config& c = config::get();
  CHECK(!strcmp(c.channel[1].name, "SOS") && c.uplink(1) && c.downlink(1), "SOS: enviar e receber");
  CHECK(!strcmp(c.channel[2].name, "Priv") && c.channel[2].pskLen == 32 && !memcmp(c.channel[2].psk, k1, 32) &&
            !c.uplink(2) && !c.downlink(2), "privado: PSK certa e s\xC3\xB3 RF");
  CHECK(c.uplink(3) && !c.downlink(3) && c.channel[3].pskLen == 16, "s\xC3\xB3 enviar");
  CHECK(!c.uplink(4) && !c.downlink(4), "sem campo MQTT: desligado");
  CHECK(config::importChannelText("X;AQ==;talvez\n", err, sizeof(err)) < 0, "MQTT inv\xC3\xA1lido recusado");
  config::get() = Config();
}

// O rádio recusa (duty cycle guardado de antes de reiniciar): a mensagem fica na
// fila, a barra diz DUTY, e sai quando o rádio voltar a deixar.
static void testRadioDutyHold() {
  config::reset();
  Config& c = config::get();
  c.role = mesh::ROLE_CLIENT;
  c.nodeInfoMin = c.positionMin = c.telemetryMin = 0;
  memset(g_link, 0, sizeof(g_link));
  g_link[0][1] = g_link[1][0] = true;
  Node3 A(0, 0xA1A1A1A1), B(1, 0xB1B1B1B1);
  g_nodes = {&A, &B};
  A.radio.dutyOut = true;
  ConvKey ch;
  Message* m = A.mesh->sendText(ch, "retida");
  const uint32_t id = m ? m->id : 0;
  run(10000);
  CHECK(A.radio.sent.empty(), "nada sai sem duty cycle");
  CHECK(A.mesh->dutyCycleBlocked(), "DUTY na barra");
  const Message* q = A.msgs.findById(id, 0xA1A1A1A1);
  CHECK(q && q->status == MSG_QUEUED, "continua na fila");
  A.radio.dutyOut = false;
  run(40000);
  CHECK(!A.radio.sent.empty() && !A.mesh->dutyCycleBlocked(), "sai quando o rádio deixa");
  const Message* got = lastMsg(B);
  CHECK(got && !strcmp(got->text, "retida"), "chegou a B");
  g_nodes.clear();
}

static void testCustomRuleSplit() {
  char w[16], r[64];
  CHECK(autom::splitCustomRule("ping=pong", w, sizeof(w), r, sizeof(r)) && !strcmp(w, "ping") && !strcmp(r, "pong"), "regra: ping=pong");
  CHECK(autom::splitCustomRule("ola: Bom dia, 10:30", w, sizeof(w), r, sizeof(r)) && !strcmp(w, "ola") &&
        !strcmp(r, "Bom dia, 10:30"), "regra com dois pontos: %s|%s", w, r);
  CHECK(autom::splitCustomRule("a:b=c", w, sizeof(w), r, sizeof(r)) && !strcmp(w, "a:b") && !strcmp(r, "c"), "regra: o = tem prioridade");
  CHECK(!autom::splitCustomRule("sem separador", w, sizeof(w), r, sizeof(r)) && !w[0] && !r[0], "regra sem separador");
  CHECK(!autom::splitCustomRule("  : resposta", w, sizeof(w), r, sizeof(r)), "regra sem palavra");
}

int main() {
  testCustomRuleSplit();
  testAutomationsPure();
  testNodeEvictionKeepsFavorites();
  testFrequencyAndAirtime();
  testMesh();
  testPrivateChannel();
  testNeighborInfo();
  testPersistence();
  testPkiVectors();
  testPkiMesh();
  testPkiUnknownSender();
  testDeleteAndChannels();
  testTrackballAndSearch();
  testChannelMqtt();
  testRadioDutyHold();
  printf("%d passaram, %d falharam\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
