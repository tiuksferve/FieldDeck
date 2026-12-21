// mc_sim.h — uma rede MeshCore simulada no Linux, com o código oficial.
//
// Cada nó tem um rádio falso ligado a um "ar" comum: um pacote transmitido
// chega, depois do tempo de antena, aos nós com ligação (e com o SNR dessa
// ligação). Há nós de chat (mc::Node, o mesmo do T-Deck), repetidores e um
// room server mínimos, feitos com a classe mesh::Mesh do MeshCore. Serve aos
// testes (mc_tests.cpp) e às capturas de ecrã (sim/screenshots_mc.cpp).
#pragma once
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <helpers/AdvertDataHelpers.h>
#include <helpers/StaticPoolPacketManager.h>
#include <helpers/TxtDataHelpers.h>

#include "mc/mc_node.h"

extern uint32_t g_simMs;
extern uint32_t g_simEpoch0;  // hora UTC no arranque da simulação

namespace sim {

// Parâmetros "Portugal 868": SF7, 62,5 kHz, CR 4/6. Tempo de antena aproximado.
inline uint32_t airtimeMs(int len) {
  const double sf = 7, bw = 62500, cr = 2;
  const double tsym = pow(2, sf) / bw * 1000;
  const double payloadSym = 8 + fmax(ceil((8.0 * len - 4 * sf + 28 + 16) / (4 * sf)) * (cr + 4), 0);
  return uint32_t((16 + 4.25 + payloadSym) * tsym);
}

struct Radio;

// O ar: ligações (com SNR) e pacotes a caminho.
struct Air {
  struct InFlight {
    Radio* to;
    std::vector<uint8_t> data;
    uint32_t at;
    float snr;
    int16_t rssi;
  };
  std::vector<Radio*> radios;
  std::map<std::pair<Radio*, Radio*>, float> links;
  std::vector<InFlight> flying;
  std::function<void(Radio*, const uint8_t*, int)> onTx;  // espião (opcional)
  void link(Radio* a, Radio* b, float snr) {
    links[{a, b}] = snr;
    links[{b, a}] = snr - 0.7f;
  }
  void transmit(Radio* from, const uint8_t* buf, int len);
  void step();
};

struct Radio : mesh::Radio {
  Air* air = nullptr;
  std::vector<Air::InFlight> inbox;
  uint32_t txUntil = 0;
  float lastSnr = 0;
  int16_t lastRssi = 0;
  uint32_t txCount = 0;
  int recvRaw(uint8_t* bytes, int sz) override {
    if (inbox.empty()) return 0;
    Air::InFlight p = inbox.front();
    inbox.erase(inbox.begin());
    lastSnr = p.snr;
    lastRssi = p.rssi;
    int n = int(p.data.size()) < sz ? int(p.data.size()) : sz;
    memcpy(bytes, p.data.data(), n);
    return n;
  }
  uint32_t getEstAirtimeFor(int len) override { return airtimeMs(len); }
  float packetScore(float snr, int len) override {
    float s = (snr + 7.5f) / 10.0f * (1 - len / 256.0f);
    return s < 0 ? 0 : s > 1 ? 1 : s;
  }
  bool startSendRaw(const uint8_t* bytes, int len) override {
    txCount++;
    txUntil = g_simMs + airtimeMs(len);
    air->transmit(this, bytes, len);
    return true;
  }
  bool isSendComplete() override { return int32_t(g_simMs - txUntil) >= 0; }
  void onSendFinished() override {}
  bool isInRecvMode() const override { return int32_t(g_simMs - txUntil) >= 0; }
  float getLastRSSI() const override { return lastRssi; }
  float getLastSNR() const override { return lastSnr; }
};

inline void Air::transmit(Radio* from, const uint8_t* buf, int len) {
  if (onTx) onTx(from, buf, len);
  for (Radio* r : radios) {
    auto it = links.find({from, r});
    if (it == links.end()) continue;
    InFlight f;
    f.to = r;
    f.data.assign(buf, buf + len);
    f.at = g_simMs + airtimeMs(len);
    f.snr = it->second;
    f.rssi = int16_t(-118 + it->second * 1.8f);
    flying.push_back(f);
  }
}

inline void Air::step() {
  for (size_t i = 0; i < flying.size();) {
    if (int32_t(g_simMs - flying[i].at) >= 0) {
      flying[i].to->inbox.push_back(flying[i]);
      flying.erase(flying.begin() + i);
    } else {
      i++;
    }
  }
}

struct Clock : mesh::MillisecondClock {
  unsigned long getMillis() override { return g_simMs; }
};

struct Rtc : mesh::RTCClock {
  uint32_t getCurrentTime() override { return g_simEpoch0 + g_simMs / 1000; }
  void setCurrentTime(uint32_t) override {}
};

// Determinista: as capturas saem sempre iguais.
struct Rng : mesh::RNG {
  uint32_t s;
  explicit Rng(uint32_t seed) : s(seed) {}
  void random(uint8_t* dest, size_t sz) override {
    for (size_t i = 0; i < sz; i++) {
      s = s * 1664525u + 1013904223u;
      dest[i] = uint8_t(s >> 24);
    }
  }
};

// Tudo o que um nó precisa, num sítio só.
struct Env {
  Radio radio;
  Clock clock;
  Rtc rtc;
  Rng rng;
  StaticPoolPacketManager mgr{32};
  SimpleMeshTables tables;
  explicit Env(Air& air, uint32_t seed) : rng(seed) {
    radio.air = &air;
    air.radios.push_back(&radio);
  }
};

// Nó de chat: o mesmo mc::Node do T-Deck (para os outros utilizadores da rede).
struct ChatPeer {
  Env env;
  mc::Node* node;
  ChatPeer(Air& air, uint32_t seed, const char* name, double lat, double lon) : env(air, seed) {
    node = new mc::Node(env.radio, env.clock, env.rng, env.rtc, env.mgr, env.tables);
    node->begin(nullptr, 0);
    node->setName(name);
    if (lat != 0) node->setLocation(true, lat, lon);
  }
  void loop() { node->loop(); }
};

// O ambiente tem de existir antes de mesh::Mesh (que chama o relógio logo no
// construtor): por isso vem numa classe base declarada primeiro.
struct EnvHolder {
  Env env;
  EnvHolder(Air& air, uint32_t seed) : env(air, seed) {}
};

// Repetidor mínimo: retransmite, aceita login (palavra-passe) e responde ao
// pedido de estado com RepeaterStats, como o examples/simple_repeater.
class Repeater : public EnvHolder, public mesh::Mesh {
 public:
  std::string name, password;
  double lat, lon;
  uint8_t advType;
  struct Client {
    mesh::Identity id;
    uint8_t secret[PUB_KEY_SIZE];
    uint8_t outPath[MAX_PATH_SIZE];
    uint8_t outPathLen = OUT_PATH_UNKNOWN;
  };
  std::vector<Client> clients;
  int matches[8];
  // room server: publicações guardadas (autor, hora, texto)
  struct Post {
    uint8_t author[4];
    uint32_t ts;
    std::string text;
  };
  std::vector<Post> posts;

  Repeater(Air& air, uint32_t seed, const char* n, const char* pw, double la, double lo, uint8_t type = ADV_TYPE_REPEATER)
      : EnvHolder(air, seed),
        Mesh(env.radio, env.clock, env.rng, env.rtc, env.mgr, env.tables),
        name(n),
        password(pw),
        lat(la),
        lon(lo),
        advType(type) {
    self_id = mesh::LocalIdentity(&env.rng);
    begin();
  }

  void advertise() {
    uint8_t app[MAX_ADVERT_DATA_SIZE];
    AdvertDataBuilder b(advType, name.c_str(), lat, lon);
    uint8_t n = b.encodeTo(app);
    mesh::Packet* p = createAdvert(self_id, app, n);
    if (p) sendFlood(p);
  }

 protected:
  bool allowPacketForward(const mesh::Packet* packet) override { return advType == ADV_TYPE_REPEATER; }
  uint32_t getRetransmitDelay(const mesh::Packet* packet) override {
    return getRNG()->nextInt(0, 5 * _radio->getEstAirtimeFor(packet->getPathByteLen() + packet->payload_len + 2) + 1);
  }
  uint32_t getDirectRetransmitDelay(const mesh::Packet* packet) override { return 20; }

  int searchPeersByHash(const uint8_t* hash) override {
    int n = 0;
    for (size_t i = 0; i < clients.size() && n < 8; i++)
      if (clients[i].id.isHashMatch(hash)) matches[n++] = int(i);
    return n;
  }
  void getPeerSharedSecret(uint8_t* dest, int idx) override { memcpy(dest, clients[matches[idx]].secret, PUB_KEY_SIZE); }

  void reply(mesh::Packet* in, const mesh::Identity& to, const uint8_t* secret, const uint8_t* data, int len) {
    if (in->isRouteFlood()) {
      mesh::Packet* p = createPathReturn(to, secret, in->path, in->path_len, PAYLOAD_TYPE_RESPONSE, data, len);
      if (p) sendFlood(p, 300);
    } else {
      mesh::Packet* p = createDatagram(PAYLOAD_TYPE_RESPONSE, to, secret, data, len);
      if (p) sendFlood(p, 300);
    }
  }

  void onAnonDataRecv(mesh::Packet* packet, const uint8_t* secret, const mesh::Identity& sender, uint8_t* data,
                      size_t len) override {
    if (packet->getPayloadType() != PAYLOAD_TYPE_ANON_REQ || len < 4) return;
    data[len] = 0;
    // room: [hora][sync_since][palavra-passe]; repetidor: [hora][palavra-passe]
    const char* pw = (const char*)&data[advType == ADV_TYPE_ROOM ? 8 : 4];
    uint8_t r[13] = {0};
    uint32_t now = getRTCClock()->getCurrentTimeUnique();
    memcpy(r, &now, 4);
    if (password != pw) {
      r[4] = 1;  // recusado (qualquer coisa que não seja RESP_SERVER_LOGIN_OK)
      reply(packet, sender, secret, r, 5);
      return;
    }
    Client* c = nullptr;
    for (Client& k : clients)
      if (k.id.matches(sender)) c = &k;
    if (!c) {
      clients.push_back(Client());
      c = &clients.back();
      c->id = sender;
    }
    memcpy(c->secret, secret, PUB_KEY_SIZE);
    r[4] = RESP_SERVER_LOGIN_OK;
    r[5] = 0;
    r[6] = 1;  // administrador
    r[7] = 3;
    r[12] = 2;
    reply(packet, sender, secret, r, 13);
    if (advType == ADV_TYPE_ROOM) pushPosts(*c);
  }

  // Envia as publicações guardadas (TXT_TYPE_SIGNED_PLAIN, com o autor).
  void pushPosts(Client& c) {
    uint32_t delay = 1500;
    for (const Post& p : posts) {
      uint8_t d[5 + 4 + 160];
      memcpy(d, &p.ts, 4);
      d[4] = TXT_TYPE_SIGNED_PLAIN << 2;
      memcpy(&d[5], p.author, 4);
      int n = int(p.text.size());
      memcpy(&d[9], p.text.c_str(), n);
      mesh::Packet* pkt = createDatagram(PAYLOAD_TYPE_TXT_MSG, c.id, c.secret, d, 9 + n);
      if (pkt) sendFlood(pkt, delay);
      delay += 1500;
    }
  }

  void onPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data,
                      size_t len) override {
    Client& c = clients[matches[sender_idx]];
    if (type == PAYLOAD_TYPE_REQ && len >= 5 && data[4] == REQ_TYPE_GET_STATUS) {
      uint8_t r[4 + sizeof(mc::RepeaterStats)];
      memcpy(r, data, 4);
      mc::RepeaterStats st = {};
      st.batt_milli_volts = 4080;
      st.curr_tx_queue_len = 0;
      st.noise_floor = -112;
      st.last_rssi = int16_t(env.radio.lastRssi);
      st.n_packets_recv = getNumRecvFlood() + getNumRecvDirect() + 4810;
      st.n_packets_sent = getNumSentFlood() + getNumSentDirect() + 3922;
      st.total_air_time_secs = getTotalAirTime() / 1000 + 1830;
      st.total_up_time_secs = g_simMs / 1000 + 9 * 86400 + 4 * 3600;
      st.n_sent_flood = getNumSentFlood() + 3600;
      st.n_sent_direct = getNumSentDirect() + 322;
      st.n_recv_flood = getNumRecvFlood() + 4500;
      st.n_recv_direct = getNumRecvDirect() + 310;
      st.last_snr = int16_t(env.radio.lastSnr * 4);
      st.n_direct_dups = 12;
      st.n_flood_dups = 1940;
      memcpy(&r[4], &st, sizeof(st));
      reply(packet, c.id, secret, r, sizeof(r));
    } else if (type == PAYLOAD_TYPE_TXT_MSG && len > 5 && advType == ADV_TYPE_ROOM) {
      // publicação nova: confirma e guarda
      data[len] = 0;
      int tl = int(strlen((char*)&data[5]));
      uint32_t ack;
      mesh::Utils::sha256((uint8_t*)&ack, 4, data, 5 + tl, c.id.pub_key, PUB_KEY_SIZE);
      mesh::Packet* a = createAck(ack);
      if (a) sendFlood(a, 200);
      Post p;
      memcpy(p.author, c.id.pub_key, 4);
      memcpy(&p.ts, data, 4);
      p.text = (char*)&data[5];
      posts.push_back(p);
    }
  }
};

}  // namespace sim
