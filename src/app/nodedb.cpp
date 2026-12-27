#include "app/nodedb.h"

#include <math.h>
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#include "mesh/pki.h"

const char* Node::label() const {
  if (shortName[0]) return shortName;
  if (longName[0]) return longName;
  static char buf[6];
  snprintf(buf, sizeof(buf), "%04x", unsigned(num & 0xFFFF));
  return buf;
}

Node* NodeDB::get(uint32_t num) {
  for (size_t i = 0; i < count_; i++)
    if (nodes_[i].num == num) return &nodes_[i];
  return nullptr;
}
const Node* NodeDB::get(uint32_t num) const { return const_cast<NodeDB*>(this)->get(num); }

void NodeDB::clear() {
  count_ = 0;
}

static constexpr uint32_t NODES_MAGIC = 0x4E44444D;  // "MDDN"
static constexpr uint16_t NODES_VERSION = 2;  // 2: + chave pública no fim
// A versão 1 era a mesma estrutura sem os campos da chave.
static constexpr size_t NODE_V1_SIZE = (offsetof(Node, publicKey) + alignof(Node) - 1) / alignof(Node) * alignof(Node);

void NodeDB::ageLoaded(uint32_t loadMs, uint32_t extra) {
  for (size_t i = 0; i < count_; i++) {
    Node& n = nodes_[i];
    n.firstHeardMs = persist::older(n.firstHeardMs, loadMs, extra);
    n.lastHeardMs = persist::older(n.lastHeardMs, loadMs, extra);
    n.posMs = persist::older(n.posMs, loadMs, extra);
    n.metricsMs = persist::older(n.metricsMs, loadMs, extra);
    for (SignalSample& ss : n.signal) ss.ms = persist::older(ss.ms, loadMs, extra);
  }
}

bool NodeDB::save(persist::Sink& s, uint32_t nowMs, uint32_t epoch) const {
  if (!persist::writeHeader(s, NODES_MAGIC, NODES_VERSION, sizeof(Node), uint32_t(count_), nowMs, epoch)) return false;
  for (size_t i = 0; i < count_; i++)
    if (!s.write(&nodes_[i], sizeof(Node))) return false;
  return true;
}

int NodeDB::load(persist::Source& s, uint32_t nowMs, uint32_t epoch, persist::Pending* pending) {
  persist::Header h;
  if (s.read(&h, sizeof(h)) != sizeof(h) || h.magic != NODES_MAGIC) return -1;
  const bool v1 = h.version == 1 && h.recSize == NODE_V1_SIZE;
  if (!v1 && !(h.version == NODES_VERSION && h.recSize == sizeof(Node))) return -1;
  if (pending) pending->set(h, nowMs, epoch);
  const persist::Rebase rb(h, nowMs, epoch);
  int n = 0;
  for (uint32_t i = 0; i < h.count; i++) {
    Node nd;
    if (s.read(&nd, h.recSize) != h.recSize) break;
    if (v1) {  // sem chave guardada: aprende-a na próxima NodeInfo
      memset(nd.publicKey, 0, sizeof(nd.publicKey));
      nd.keyMismatch = false;
      nd.hasPublicKey = false;
    }
    if (!nd.num || get(nd.num)) continue;  // o que já cá está (o nó local) fica
    if (count_ >= MAX_NODES) break;
    nd.firstHeardMs = rb(nd.firstHeardMs);
    nd.lastHeardMs = rb(nd.lastHeardMs);
    nd.posMs = rb(nd.posMs);
    nd.metricsMs = rb(nd.metricsMs);
    for (SignalSample& ss : nd.signal) ss.ms = rb(ss.ms);
    nodes_[count_++] = nd;
    n++;
  }
  return n;
}

Node* NodeDB::touch(uint32_t num, uint32_t nowMs) {
  if (Node* n = get(num)) return n;
  size_t slot = count_;
  if (count_ >= MAX_NODES) {
    // Despeja o que não se ouve há mais tempo: nunca o nó local e, enquanto
    // houver outro, nunca um que se guarda (favorito, conversa direta).
    slot = SIZE_MAX;
    uint32_t oldest = 0;
    for (int pass = 0; pass < 2 && slot == SIZE_MAX; pass++)
      for (size_t i = 0; i < count_; i++) {
        if (nodes_[i].num == local_) continue;
        if (pass == 0 && keep_ && keep_(nodes_[i].num)) continue;
        uint32_t age = nowMs - nodes_[i].lastHeardMs;
        if (slot == SIZE_MAX || age >= oldest) { oldest = age; slot = i; }
      }
    if (slot == SIZE_MAX) slot = 0;
  } else {
    count_++;
  }
  nodes_[slot] = Node();
  nodes_[slot].num = num;
  nodes_[slot].firstHeardMs = nowMs;
  nodes_[slot].lastHeardMs = nowMs;
  return &nodes_[slot];
}

void NodeDB::heard(Node& n, uint32_t nowMs, uint32_t epoch, float snr, int16_t rssi, int hops, bool viaMqtt,
                   uint16_t port, uint32_t packetId) {
  n.lastHeardMs = nowMs;
  if (epoch) n.lastHeardEpoch = epoch;
  n.snr = snr;
  n.rssi = rssi;
  n.hops = int8_t(hops);
  n.viaMqtt = viaMqtt;
  n.lastPort = port;
  n.lastPacketId = packetId;
  n.packets++;
  // Só os directos contam para o "sinal": num retransmitido é o do retransmissor.
  if (hops == 0 && !viaMqtt) {
    SignalSample& s = n.signal[n.signalHead];
    s.ms = nowMs ? nowMs : 1;
    s.snr = snr;
    s.rssi = rssi;
    n.signalHead = uint8_t((n.signalHead + 1) % SIGNAL_SAMPLES);
  }
}

void NodeDB::setUser(Node& n, const mesh::User& u) {
  n.hasUser = true;
  strncpy(n.longName, u.longName, sizeof(n.longName) - 1);
  strncpy(n.shortName, u.shortName, sizeof(n.shortName) - 1);
  n.hwModel = u.hwModel;
  n.role = u.role;
  if (u.publicKeyLen == 32 && pki::looksValid(u.publicKey)) {
    if (!n.hasPublicKey) {
      memcpy(n.publicKey, u.publicKey, 32);
      n.hasPublicKey = true;
      n.keyMismatch = false;
    } else {
      // Uma chave diferente pode ser o nó reinstalado ou alguém a fazer-se
      // passar por ele: fica a que já conhecemos e o utilizador decide.
      n.keyMismatch = memcmp(n.publicKey, u.publicKey, 32) != 0;
    }
  }
}

void NodeDB::resetKey(Node& n) {
  memset(n.publicKey, 0, sizeof(n.publicKey));
  n.hasPublicKey = false;
  n.keyMismatch = false;
}

void NodeDB::setPosition(Node& n, const mesh::Position& p, uint32_t nowMs) {
  if (!p.hasLatLon) return;
  n.hasPos = true;
  n.latI = p.latI;
  n.lonI = p.lonI;
  n.alt = p.hasAltitude ? p.altitude : n.alt;
  n.sats = uint8_t(p.satsInView);
  n.posMs = nowMs;
}

void NodeDB::setTelemetry(Node& n, const mesh::Telemetry& t, uint32_t nowMs) {
  if (t.kind == mesh::Telemetry::DEVICE) {
    n.hasMetrics = true;
    n.metrics = t.device;
    n.metricsMs = nowMs;
  } else if (t.kind == mesh::Telemetry::ENVIRONMENT) {
    n.hasEnv = true;
    n.env = t.env;
  }
}

SignalSummary NodeDB::signalSummary(uint32_t num, uint32_t nowMs) const {
  SignalSummary s;
  const Node* n = get(num);
  if (!n) return s;
  float snr = 0, rssi = 0;
  uint8_t nr = 0;
  for (const SignalSample& x : n->signal) {
    if (!x.ms || nowMs - x.ms > SIGNAL_WINDOW_MS) continue;
    s.count++;
    snr += x.snr;
    if (x.rssi) { rssi += x.rssi; nr++; }
  }
  if (s.count) s.snr = snr / s.count;
  if (nr) { s.rssi = rssi / nr; s.hasRssi = true; }
  return s;
}

size_t NodeDB::heardWithin(uint32_t nowMs, uint32_t windowMs, bool directOnly) const {
  size_t k = 0;
  for (size_t i = 0; i < count_; i++) {
    const Node& n = nodes_[i];
    if (n.num == local_ || nowMs - n.lastHeardMs > windowMs) continue;
    if (directOnly && (n.hops != 0 || n.viaMqtt)) continue;
    k++;
  }
  return k;
}

static bool containsNoCase(const char* hay, const char* needle) {
  const size_t n = strlen(needle);
  for (; *hay; hay++)
    if (strncasecmp(hay, needle, n) == 0) return true;
  return false;
}

bool NodeDB::matches(const Node& n, const char* search) {
  if (!search || !search[0]) return true;
  const char* s = search[0] == '!' ? search + 1 : search;
  char id[12];
  snprintf(id, sizeof(id), "%08x", unsigned(n.num));
  return containsNoCase(n.longName, search) || containsNoCase(n.shortName, search) || (s[0] && containsNoCase(id, s));
}

size_t NodeDB::sorted(uint16_t* out, size_t cap, Sort by, bool (*isFav)(uint32_t), double myLat, double myLon,
                      bool hasMyPos, const char* search) const {
  size_t k = 0;
  for (size_t i = 0; i < count_ && k < cap; i++) {
    const Node& n = nodes_[i];
    if (n.num == local_) continue;
    if (by == ONLY_RF && n.viaMqtt) continue;
    if (by == ONLY_MQTT && !n.viaMqtt) continue;
    if (!matches(n, search)) continue;
    out[k++] = uint16_t(i);
  }
  auto key = [&](const Node& n) -> double {
    switch (by) {
      case BY_SNR: return -n.snr;
      case BY_DISTANCE:
        return n.hasPos && hasMyPos ? haversineKm(myLat, myLon, n.lat(), n.lon()) : 1e9;
      default: return 0;
    }
  };
  // Inserção: poucas centenas de nós, ordenado a cada redesenho é barato.
  for (size_t i = 1; i < k; i++) {
    uint16_t v = out[i];
    size_t j = i;
    while (j > 0) {
      const Node& a = nodes_[out[j - 1]];
      const Node& b = nodes_[v];
      bool fa = isFav && isFav(a.num), fb = isFav && isFav(b.num);
      bool before;
      if (fa != fb) before = fb;
      else if (by == BY_LAST_HEARD || by == ONLY_RF || by == ONLY_MQTT) before = int32_t(b.lastHeardMs - a.lastHeardMs) > 0;
      else if (by == BY_NAME) before = strcasecmp(b.label(), a.label()) < 0;
      else before = key(b) < key(a);
      if (!before) break;
      out[j] = out[j - 1];
      j--;
    }
    out[j] = v;
  }
  return k;
}
