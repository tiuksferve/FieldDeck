#include "app/nodedb.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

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

Node* NodeDB::touch(uint32_t num, uint32_t nowMs) {
  if (Node* n = get(num)) return n;
  size_t slot = count_;
  if (count_ >= MAX_NODES) {
    // Despeja o que não se ouve há mais tempo (nunca o nó local).
    slot = 0;
    uint32_t oldest = 0;
    for (size_t i = 0; i < count_; i++) {
      if (nodes_[i].num == local_) continue;
      uint32_t age = nowMs - nodes_[i].lastHeardMs;
      if (age >= oldest) { oldest = age; slot = i; }
    }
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
  n.hasPublicKey = u.publicKeyLen == 32;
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

size_t NodeDB::sorted(uint16_t* out, size_t cap, Sort by, bool (*isFav)(uint32_t), double myLat, double myLon,
                      bool hasMyPos) const {
  size_t k = 0;
  for (size_t i = 0; i < count_ && k < cap; i++)
    if (nodes_[i].num != local_) out[k++] = uint16_t(i);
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
      else if (by == BY_LAST_HEARD) before = int32_t(b.lastHeardMs - a.lastHeardMs) > 0;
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

static double rad(double d) { return d * M_PI / 180.0; }

double haversineKm(double lat1, double lon1, double lat2, double lon2) {
  double dlat = rad(lat2 - lat1), dlon = rad(lon2 - lon1);
  double a = sin(dlat / 2) * sin(dlat / 2) + cos(rad(lat1)) * cos(rad(lat2)) * sin(dlon / 2) * sin(dlon / 2);
  return 6371.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}

double bearingDeg(double lat1, double lon1, double lat2, double lon2) {
  double p1 = rad(lat1), p2 = rad(lat2), dl = rad(lon2 - lon1);
  double y = sin(dl) * cos(p2);
  double x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
  return fmod(atan2(y, x) * 180.0 / M_PI + 360.0, 360.0);
}
