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
#include "app/platform.h"
#include "mesh/router.h"

// ── platform falsa ──────────────────────────────────────────────────────────
static uint32_t g_ms = 1000;
static uint32_t g_rng = 0x12345678;
uint32_t platform::millis32() { return g_ms; }
uint32_t platform::epoch() { return 1766200000 + g_ms / 1000; }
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
  bool transmit(const uint8_t* buf, size_t len) override;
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
  CHECK(aAtC && aAtC->hasUser && !strcmp(aAtC->longName, "MeshDeck a0a0"), "nodeinfo A em C");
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

static void testFrequencyAndAirtime() {
  const mesh::Region* eu = mesh::regionByCode(3);
  for (size_t i = 0; mesh::presetAt(i); i++) {
    const mesh::Preset* p = mesh::presetAt(i);
    float f = mesh::channelFrequency(*eu, *p, p->name);
    CHECK(f >= eu->freqStart && f <= eu->freqEnd, "%s %.3f", p->name, f);
  }
  CHECK(mesh::airtimeMs(*mesh::presetByCode(8), 20) < mesh::airtimeMs(*mesh::presetByCode(1), 20), "turbo < slow");
}

int main() {
  testAutomationsPure();
  testFrequencyAndAirtime();
  testMesh();
  testPrivateChannel();
  printf("%d passaram, %d falharam\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
