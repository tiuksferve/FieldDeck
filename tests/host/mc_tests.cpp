// mc_tests.cpp — o FieldDeck MeshCore numa rede simulada, com o código oficial
// do MeshCore em todos os nós.
//
//   T-Deck (A) ── Repetidor R ── Rui (B)          A e B não se ouvem
//        │            └── Room server
//        └── Carla (C)                            vizinha direta de A
#include <stdio.h>
#include <string.h>

#include "mc_sim.h"
#include "app/etsi.h"

static constexpr size_t MAX_MSGS_BYTES = sizeof(persist::Header) + mc::MAX_MSGS * sizeof(mc::Message);

uint32_t g_simMs = 1000;
uint32_t g_simEpoch0 = 1797757200;  // 20/12/2026 09:00 UTC

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                     \
  do {                                                                  \
    if (cond) g_pass++;                                                 \
    else { g_fail++; printf("FALHOU %s:%d  %s\n", __FILE__, __LINE__, #cond); } \
  } while (0)

static sim::Air air;
static sim::Env envA(air, 11);
static mc::Node* A;
static sim::ChatPeer* B;
static sim::ChatPeer* C;
static sim::Repeater* R;
static sim::Repeater* ROOM;

static void run(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 5) {
    g_simMs += 5;
    air.step();
    A->loop();
    B->loop();
    C->loop();
    R->loop();
    ROOM->loop();
  }
}

static uint32_t key(const mesh::LocalIdentity& id) { return mc::Node::keyOf(id.pub_key); }

static const mc::Message* lastIn(mc::Node* n, uint8_t kind) {
  for (size_t i = n->messageCount(); i-- > 0;) {
    const mc::Message& m = n->messageAt(i);
    if (m.conv.kind == kind && !m.mine) return &m;
  }
  return nullptr;
}

int main() {
  mc::Config& cfg = mc::config();
  mc::defaults(cfg);
  cfg.lang = 0;  // os resumos verificam-se em português

  // Duty cycle ETSI: o canal por omissão (869,618 MHz, 62,5 kHz) fica nos 10 %,
  // e o MeshCore passa a esperar 9× o tempo de emissão em vez de 1×.
  {
    CHECK(etsi::dutyPercent(869.618f, 62.5f) == 10.0f);
    CHECK(etsi::dutyPercent(869.525f, 250.0f) == 10.0f);
    CHECK(etsi::dutyPercent(868.1f, 125.0f) == 1.0f);
    CHECK(etsi::dutyPercent(869.65f, 125.0f) == 0.1f);  // a sair da sub-banda dos 10 %
    CHECK(etsi::dutyPercent(915.0f, 250.0f) == 100.0f);  // fora da Europa: regras locais
    CHECK(etsi::dutyPercent(433.875f, 125.0f) == 10.0f);
    CHECK(etsi::powerLimitDbm(869.618f, 62.5f) == 27);
    CHECK(etsi::powerLimitDbm(868.1f, 125.0f) == 14);
    CHECK(etsi::powerLimitDbm(915.0f, 250.0f) == 127);
  }
  cfg.channel[1].enabled = true;
  strcpy(cfg.channel[1].name, "#teste");
  mc::hashtagKey("#teste", cfg.channel[1].secret);
  static_assert(mc::CHANNELS == 8, "8 lugares de canal");
  cfg.channel[7].enabled = true;  // o último lugar também funciona
  strcpy(cfg.channel[7].name, "#oeiras");
  mc::hashtagKey("#oeiras", cfg.channel[7].secret);

  // ── utilidades ──
  {
    uint8_t k[16];
    mc::hashtagKey("#test", k);
    static const uint8_t expect[] = {0x9c, 0xd8, 0xfc, 0xf2, 0x2a, 0x47, 0x33, 0x3b,
                                     0x59, 0x1d, 0x96, 0xa2, 0xb8, 0x48, 0xb7, 0x3f};
    CHECK(memcmp(k, expect, 16) == 0);  // exemplo de docs/companion_protocol.md
    uint8_t pub[16];
    CHECK(mc::base64Decode("izOH6cXN6mrJ5e26oRXNcg==", pub, 16) == 16);
    CHECK(pub[0] == 0x8b && pub[15] == 0x72);
    char b64[32];
    mc::base64Encode(pub, 16, b64, sizeof(b64));
    CHECK(strcmp(b64, "izOH6cXN6mrJ5e26oRXNcg==") == 0);
  }

  A = new mc::Node(envA.radio, envA.clock, envA.rng, envA.rtc, envA.mgr, envA.tables);
  A->begin(nullptr, 0);
  A->setName("CT7BRA T-Deck");
  B = new sim::ChatPeer(air, 22, "Rui Heltec", 38.75, -9.11);
  C = new sim::ChatPeer(air, 33, "Carla", 38.71, -9.15);
  R = new sim::Repeater(air, 44, "Monsanto Rpt", "segredo", 38.728, -9.188);
  ROOM = new sim::Repeater(air, 55, "Sala Lisboa", "sala", 38.73, -9.14, ADV_TYPE_ROOM);
  air.link(&envA.radio, &R->env.radio, 8.5f);
  air.link(&envA.radio, &C->env.radio, 5.0f);
  air.link(&R->env.radio, &B->env.radio, 6.0f);
  air.link(&R->env.radio, &ROOM->env.radio, 9.0f);

  // ── anúncios ──
  R->advertise();
  run(3000);
  B->node->advertise(true);
  run(3000);
  C->node->advertise(true);
  run(3000);
  ROOM->advertise();
  run(3000);
  A->advertise(true);
  run(4000);
  CHECK(A->contactCount() == 4);
  ContactInfo* cb = A->contactByKey(key(B->node->self_id));
  ContactInfo* cr = A->contactByKey(key(R->self_id));
  ContactInfo* cm = A->contactByKey(key(ROOM->self_id));
  CHECK(cb && strcmp(cb->name, "Rui Heltec") == 0 && cb->type == ADV_TYPE_CHAT);
  CHECK(cr && cr->type == ADV_TYPE_REPEATER);
  CHECK(cm && cm->type == ADV_TYPE_ROOM);
  CHECK(cb && cb->gps_lat == 38750000);
  const mc::ContactExtra* xb = A->extra(key(B->node->self_id));
  const mc::ContactExtra* xc = A->extra(key(C->node->self_id));
  CHECK(xb && xb->hops == 1 && xb->advertPath[0] == R->self_id.pub_key[0]);
  // Hash de rota de 2 bytes (por defeito): o repetidor junta 2 bytes por salto.
  CHECK(mc::pathHashSize() == 2);
  CHECK(xb && xb->advertHashSize() == 2 && xb->advertHopsKept() == 1 && xb->advertLastHop() == R->self_id.pub_key[0] &&
        xb->advertPath[1] == R->self_id.pub_key[1]);
  {
    const mc::ContactExtra* xa = B->node->extra(key(A->self_id));  // o nosso anúncio, ouvido via R
    CHECK(xa && xa->hops == 1 && xa->advertHashSize() == 2 && xa->advertLastHop() == R->self_id.pub_key[0]);
  }
  CHECK(xc && xc->hops == 0);
  CHECK(B->node->contactByKey(key(A->self_id)) != nullptr);  // B ouviu-nos via R
  CHECK(A->nameForHash(R->self_id.pub_key[0]) != nullptr);

  // ── DM A → B: primeiro em inundação, ACK pelo caminho de volta ──
  CHECK(cb && cb->out_path_len == OUT_PATH_UNKNOWN);
  CHECK(A->sendDm(key(B->node->self_id), "Ola Rui, ouves-me?"));
  run(8000);
  const mc::Message* got = lastIn(B->node, mc::CONV_DM);
  CHECK(got && strcmp(got->text, "Ola Rui, ouves-me?") == 0 && got->hops == 1);
  const mc::Message& sent = A->messageAt(A->messageCount() - 1);
  CHECK(sent.mine && sent.status == mc::ST_DELIVERED && sent.flood);
  CHECK(sent.ackMs > 0);
  cb = A->contactByKey(key(B->node->self_id));
  CHECK(cb && (cb->out_path_len & 63) == 1 && cb->out_path[0] == R->self_id.pub_key[0]);  // caminho aprendido

  // ── segunda DM: já vai pela rota direta ──
  CHECK(A->sendDm(key(B->node->self_id), "Agora pela rota"));
  run(6000);
  const mc::Message& sent2 = A->messageAt(A->messageCount() - 1);
  CHECK(!sent2.flood && sent2.status == mc::ST_DELIVERED);
  got = lastIn(B->node, mc::CONV_DM);
  CHECK(got && strcmp(got->text, "Agora pela rota") == 0);

  // ── DM B → A ──
  CHECK(B->node->sendDm(key(A->self_id), "Sim, 5 por 5!"));
  run(6000);
  got = lastIn(A, mc::CONV_DM);
  CHECK(got && strcmp(got->text, "Sim, 5 por 5!") == 0 && got->unread);
  mc::ConvKey kb;
  kb.kind = mc::CONV_DM;
  kb.key = key(B->node->self_id);
  CHECK(A->unread(kb) == 1);
  A->markRead(kb);
  CHECK(A->unread(kb) == 0);

  // ── canal público: B recebe "nome: texto"; A ouve o eco do repetidor ──
  CHECK(A->sendChannel(0, "Bom dia rede"));
  run(5000);
  got = lastIn(B->node, mc::CONV_CHANNEL);
  CHECK(got && strcmp(got->text, "Bom dia rede") == 0 && strcmp(got->authorName, "CT7BRA T-Deck") == 0);
  CHECK(got && got->hops == 1);
  const mc::Message& ch = A->messageAt(A->messageCount() - 1);
  CHECK(ch.status == mc::ST_REPEATED && ch.repeats >= 1);
  CHECK(lastIn(C->node, mc::CONV_CHANNEL) != nullptr);  // C (direto) também
  // canal #teste
  CHECK(B->node->sendChannel(1, "teste no hashtag"));
  run(5000);
  got = lastIn(A, mc::CONV_CHANNEL);
  CHECK(got && got->conv.key == 1 && strcmp(got->authorName, "Rui Heltec") == 0);
  CHECK(got && got->author == key(B->node->self_id));
  // canal #oeiras no 8.º lugar
  CHECK(B->node->sendChannel(7, "ola oeiras"));
  run(5000);
  got = lastIn(A, mc::CONV_CHANNEL);
  CHECK(got && got->conv.key == 7 && strcmp(got->text, "ola oeiras") == 0);
  // apagar conversas: o canal fica na lista (vazio); diretas e rooms saem
  {
    mc::ConvKey k;
    k.kind = mc::CONV_CHANNEL;
    k.key = 7;
    const size_t before = A->messageCount();
    CHECK(A->deleteConversation(k) >= 1 && A->lastOf(k) == nullptr);
    CHECK(A->messageCount() < before && A->lastOf(mc::ConvKey{mc::CONV_CHANNEL, 1}) != nullptr);
    mc::ConvKey all[48];
    size_t n = A->conversations(all, 48);
    const mc::ConvKey* dm = nullptr;
    for (size_t i = 0; i < n; i++)
      if (all[i].kind != mc::CONV_CHANNEL) dm = &all[i];
    CHECK(dm != nullptr);  // A já recebeu diretas
    if (dm) {
      const mc::ConvKey d = *dm;
      CHECK(A->deleteConversation(d) >= 1);
      n = A->conversations(all, 48);
      bool still = false;
      for (size_t i = 0; i < n; i++) still |= all[i] == d;
      CHECK(!still);
    }
  }

  // ── região (flood scope): a inundação leva o código de transporte ──
  {
    uint8_t k1[16], k2[16], z[16] = {0};
    mc::regionKey("pt", k1);
    mc::regionKey("#pt", k2);
    CHECK(memcmp(k1, k2, 16) == 0 && memcmp(k1, z, 16) != 0);
    mc::regionKey("", k2);
    CHECK(memcmp(k2, z, 16) == 0);
    mc::setRegion(mc::config(), "#pt");
    CHECK(strcmp(mc::config().scopeName, "pt") == 0 && memcmp(mc::config().scopeKey, k1, 16) == 0);
    CHECK(A->sendChannel(0, "com regiao"));
    run(5000);
    got = lastIn(B->node, mc::CONV_CHANNEL);
    CHECK(got && strcmp(got->text, "com regiao") == 0);
    bool scoped = false;
    for (size_t i = 0; i < A->logCount() && !scoped; i++) {
      const mc::PacketLog& l = A->logAt(i);
      if (l.tx && l.type == PAYLOAD_TYPE_GRP_TXT) { scoped = l.route == ROUTE_TYPE_TRANSPORT_FLOOD; break; }
    }
    CHECK(scoped);
    A->setSendUnscoped();  // a app pediu sem região
    CHECK(A->sendChannel(0, "sem regiao"));
    run(5000);
    bool flood = false;
    for (size_t i = 0; i < A->logCount(); i++) {
      const mc::PacketLog& l = A->logAt(i);
      if (l.tx && l.type == PAYLOAD_TYPE_GRP_TXT) { flood = l.route == ROUTE_TYPE_FLOOD; break; }
    }
    CHECK(flood);
    A->setSendScope(nullptr);
    mc::setRegion(mc::config(), "");
    CHECK(mc::config().scopeName[0] == 0);
  }

  // ── canais ouvidos: A descobre canais que não tem configurados ──
  {
    auto only = [&](int idx, const char* name, const uint8_t* secret) {
      ChannelDetails cd;
      memset(&cd, 0, sizeof(cd));
      snprintf(cd.name, sizeof(cd.name), "%s", name);
      memcpy(cd.channel.secret, secret, 16);
      B->node->setChannel(idx, cd);
    };
    auto heard = [&](const char* name) -> const mc::HeardChannel* {
      for (int i = 0; i < A->heardChannelCount(); i++)
        if (!strcmp(A->heardChannel(i).name, name)) return &A->heardChannel(i);
      return nullptr;
    };
    // o canal 1 já está configurado no A: fica com o lugar e o texto
    const mc::HeardChannel* h1 = nullptr;
    for (int i = 0; i < A->heardChannelCount(); i++)
      if (A->heardChannel(i).slot == 1) h1 = &A->heardChannel(i);
    CHECK(h1 && h1->known && strstr(h1->text, "teste no hashtag"));
    // #porto (da lista comum): identificado sozinho, com o texto
    uint8_t k[16];
    mc::hashtagKey("#porto", k);
    only(5, "#porto", k);
    CHECK(B->node->sendChannel(5, "ola do porto"));
    run(5000);
    const mc::HeardChannel* hp = heard("#porto");
    CHECK(hp && hp->slot == -1 && hp->packets >= 1 && strstr(hp->text, "ola do porto"));
    // canal privado: ouvido mas sem nome
    for (int i = 0; i < 16; i++) k[i] = uint8_t(0x30 + i * 7);
    only(6, "Clube", k);
    CHECK(B->node->sendChannel(6, "segredo do clube"));
    run(5000);
    int unknown = 0;
    for (int i = 0; i < A->heardChannelCount(); i++) unknown += !A->heardChannel(i).known;
    CHECK(unknown == 1);
    CHECK(A->tryChannelName("#clube") == 0);
    // #xyzclube não está na lista: só aparece quando se procura pelo nome
    mc::hashtagKey("#xyzclube", k);
    only(7, "#xyzclube", k);
    CHECK(B->node->sendChannel(7, "achaste-nos"));
    run(5000);
    CHECK(heard("#xyzclube") == nullptr);
    CHECK(A->tryChannelName("#xyzclube") == 1);
    const mc::HeardChannel* hx = heard("#xyzclube");
    CHECK(hx && strstr(hx->text, "achaste-nos"));
    // nomes extra do cartão
    mc::hashtagKey("#serra", k);
    only(4, "#serra", k);
    { const char* t = "# os meus canais\nserra\n"; A->setCandidateNames(t, strlen(t)); }
    CHECK(B->node->sendChannel(4, "da serra"));
    run(5000);
    CHECK(heard("#serra") != nullptr);
  }

  // ── login no repetidor: palavra-passe errada, certa, e estado ──
  CHECK(A->login(key(R->self_id), "errada"));
  run(6000);
  const mc::Session* s = A->session(key(R->self_id));
  CHECK(s && s->state == mc::SS_FAILED);
  CHECK(A->login(key(R->self_id), "segredo"));
  run(6000);
  s = A->session(key(R->self_id));
  CHECK(s && s->state == mc::SS_OK && (s->perms & 1));
  CHECK(A->requestStatus(key(R->self_id)));
  run(6000);
  s = A->session(key(R->self_id));
  CHECK(s && s->hasStatus && s->st.batt_milli_volts == 4080 && s->st.n_packets_recv > 4810);

  // ── room server: entra e recebe as publicações com o autor ──
  sim::Repeater::Post p1;
  memcpy(p1.author, B->node->self_id.pub_key, 4);
  p1.ts = g_simEpoch0 + 100;
  p1.text = "Encontro sabado as 10h";
  ROOM->posts.push_back(p1);
  CHECK(A->login(key(ROOM->self_id), "sala"));
  run(9000);
  s = A->session(key(ROOM->self_id));
  CHECK(s && s->state == mc::SS_OK);
  got = lastIn(A, mc::CONV_ROOM);
  CHECK(got && strcmp(got->text, "Encontro sabado as 10h") == 0 && got->author == key(B->node->self_id));
  CHECK(got && strcmp(got->authorName, "Rui Heltec") == 0);
  // publicar na sala
  CHECK(A->sendDm(key(ROOM->self_id), "La estarei"));
  run(6000);
  CHECK(ROOM->posts.size() == 2 && ROOM->posts.back().text == "La estarei");
  CHECK(A->messageAt(A->messageCount() - 1).status == mc::ST_DELIVERED);

  // ── DM para quem deixou de responder: 3 tentativas e falha ──
  air.links.erase({&envA.radio, &C->env.radio});
  air.links.erase({&C->env.radio, &envA.radio});
  CHECK(A->sendDm(key(C->node->self_id), "Estas ai?"));
  run(30000);
  const mc::Message& lost = A->messageAt(A->messageCount() - 1);
  CHECK(lost.status == mc::ST_FAILED && lost.attempt == mc::DM_ATTEMPTS - 1);
  CHECK(A->metrics().dmFailed == 1);

  // ── contactos: exportar e importar ──
  static uint8_t buf[64 * 1024];
  size_t n = A->exportContacts(buf, sizeof(buf));
  CHECK(n > 6);
  sim::Env envD(air, 66);
  mc::Node D(envD.radio, envD.clock, envD.rng, envD.rtc, envD.mgr, envD.tables);
  D.begin(nullptr, 0);
  CHECK(D.importContacts(buf, n) == 4);
  ContactInfo* db = D.contactByKey(key(B->node->self_id));
  CHECK(db && strcmp(db->name, "Rui Heltec") == 0 && (db->out_path_len & 63) == 1);

  // ── identidade: exportar e repor dá a mesma chave ──
  uint8_t idb[96];
  size_t il = A->exportIdentity(idb, sizeof(idb));
  CHECK(il == 96);
  sim::Env envE(air, 77);
  mc::Node E(envE.radio, envE.clock, envE.rng, envE.rtc, envE.mgr, envE.tables);
  E.begin(idb, il);
  CHECK(memcmp(E.self_id.pub_key, A->self_id.pub_key, 32) == 0);

  // ── métricas e sniffer ──
  const mc::Metrics& m = A->metrics();
  CHECK(m.rxTotal > 10 && m.txTotal > 5);
  CHECK(m.dmAcked >= 3 && m.chHeard >= 1);
  CHECK(A->logCount() > 10);
  bool sawAdvert = false;
  for (size_t i = 0; i < A->logCount(); i++)
    if (A->logAt(i).type == PAYLOAD_TYPE_ADVERT && strcmp(A->logAt(i).summary, "Rui Heltec (chat)") == 0) sawAdvert = true;
  CHECK(sawAdvert);
  // Diretas no sniffer: as nossas decifradas dizem de quem; as outras ficam "entre outros".
  bool sawOurs = false;
  for (size_t i = 0; i < A->logCount(); i++)
    if (A->logAt(i).type == PAYLOAD_TYPE_TXT_MSG && !A->logAt(i).tx &&
        (strstr(A->logAt(i).summary, "DM de") || strstr(A->logAt(i).summary, "para n\xC3\xB3s, de ")))
      sawOurs = true;
  CHECK(sawOurs);
  bool sawOthers = false;
  for (size_t i = 0; i < C->node->logCount(); i++)
    if (C->node->logAt(i).type == PAYLOAD_TYPE_TXT_MSG && strstr(C->node->logAt(i).summary, "entre outros")) sawOthers = true;
  CHECK(sawOthers);

  // ── persistência: mensagens e estatísticas dos contactos sobrevivem ──
  {
    CHECK(A->sendDm(key(C->node->self_id), "fica pendente"));  // guardada antes do ACK
    const uint32_t kb = key(B->node->self_id);
    const mc::ContactExtra* x0 = A->extra(kb);
    CHECK(x0 && x0->heardMs);
    const uint32_t ageB = g_simMs - x0->heardMs;
    const float snrB = x0->snr;
    const int8_t hopsB = x0->hops;
    const size_t nMsgs = A->messageCount(), unreadA = A->unreadTotal();
    uint32_t maxId = 0;
    for (size_t i = 0; i < nMsgs; i++)
      if (A->messageAt(i).id > maxId) maxId = A->messageAt(i).id;
    static uint8_t mbuf[MAX_MSGS_BYTES], xbuf[512 * 1024];
    persist::MemSink ms(mbuf, sizeof(mbuf)), xs(xbuf, sizeof(xbuf));
    const uint32_t E = g_simEpoch0 + g_simMs / 1000;
    CHECK(A->saveMessages(ms, g_simMs, E) && A->saveExtras(xs, g_simMs, E));
    uint8_t idb[96];
    const size_t il = A->exportIdentity(idb, sizeof(idb));
    static uint8_t cbuf[64 * 1024];
    const size_t cl = A->exportContacts(cbuf, sizeof(cbuf));

    // "Reinício" 10 minutos depois: a mesma identidade, os contactos e o resto do cartão.
    sim::Env envF(air, 88);
    mc::Node F(envF.radio, envF.clock, envF.rng, envF.rtc, envF.mgr, envF.tables);
    F.begin(idb, il);
    F.importContacts(cbuf, cl);
    persist::MemSource msrc(mbuf, ms.len), xsrc(xbuf, xs.len);
    CHECK(F.loadMessages(msrc, g_simMs, E + 600) == int(nMsgs) && F.messageCount() == nMsgs);
    CHECK(F.loadExtras(xsrc, g_simMs, E + 600) >= 4);
    CHECK(F.unreadTotal() == unreadA);
    const mc::Message& pend = F.messageAt(F.messageCount() - 1);
    CHECK(!strcmp(pend.text, "fica pendente") && pend.status == mc::ST_FAILED && pend.timeoutAt == 0);
    bool same = true;
    for (size_t i = 0; i < nMsgs; i++) same &= !strcmp(F.messageAt(i).text, A->messageAt(i).text);
    CHECK(same);
    const mc::ContactExtra* xf = F.extra(kb);
    CHECK(xf && g_simMs - xf->heardMs == ageB + 600000);
    CHECK(xf && xf->snr == snrB && xf->hops == hopsB && xf->advertPathLen == x0->advertPathLen && xf->advertPath[0] == x0->advertPath[0]);
    // Não repete a DM pendente e as mensagens novas continuam a numeração.
    const uint32_t tx0 = F.metrics().txTotal;
    for (int i = 0; i < 200; i++) F.loop();
    CHECK(F.metrics().txTotal == tx0);
    F.sendChannel(0, "nova");
    CHECK(F.messageAt(F.messageCount() - 1).id > maxId);
    // Ficheiro trocado (mensagens no lugar das estatísticas): ignorado.
    persist::MemSource wrong(mbuf, ms.len);
    CHECK(F.loadExtras(wrong, g_simMs, E) == -1);
    // Histórico cheio por um canal movimentado: as diretas ficam.
    for (int i = 0; i < mc::MAX_MSGS + 100; i++) {
      char t[24];
      snprintf(t, sizeof(t), "canal %d", i);
      F.sendChannel(0, t);
    }
    bool dmKept = false;
    for (size_t i = 0; i < F.messageCount(); i++) dmKept |= !strcmp(F.messageAt(i).text, "fica pendente");
    CHECK(F.messageCount() == size_t(mc::MAX_MSGS) && dmKept);
    CHECK(!strcmp(F.messageAt(F.messageCount() - 1).text, "canal 899"));
    int dms = 0;
    for (size_t i = 0; i < F.messageCount(); i++) dms += F.messageAt(i).conv.kind != mc::CONV_CHANNEL;
    CHECK(dms >= 3);
  }

  printf("MeshCore: %d passaram, %d falharam\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
