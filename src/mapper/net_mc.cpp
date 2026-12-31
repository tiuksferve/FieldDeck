#include "mapper/net_mc.h"

#include <stdio.h>
#include <string.h>

#include "app/platform.h"
#include "mapper/cov.h"

namespace cov {

McPort::McPort(mc::Node& node, void (*activate)()) : node_(node), activate_(activate) { node_.setListener(this); }

void McPort::activate() {
  if (activate_) activate_();
  lastVer_ = node_.logVersion();
}

void McPort::loop() { node_.loop(); }

int McPort::takeHeard(Heard* out, int cap) {
  const uint32_t ver = node_.logVersion();
  size_t fresh = ver - lastVer_;
  lastVer_ = ver;
  if (fresh > node_.logCount()) fresh = node_.logCount();
  int n = 0;
  for (size_t i = fresh; i-- > 0 && n < cap;) {
    const mc::PacketLog& p = node_.logAt(i);
    // O trace traz SNRs no caminho (não identificadores) e já dá a amostra da sonda.
    if (p.tx || p.type == PAYLOAD_TYPE_TRACE) continue;
    Heard& h = out[n++];
    h = Heard();
    // Quem transmitiu o que ouvimos: o último repetidor do caminho, ou a origem.
    const uint8_t who = p.pathN ? p.path[p.pathN - 1] : p.src;
    h.from = who;
    h.snr = p.snr;
    h.rssi = p.rssi;
    h.hops = int8_t(p.hops);
    const char* nm = node_.nameForHash(who);
    if (nm) snprintf(h.name, sizeof(h.name), "%s", nm);
    else snprintf(h.name, sizeof(h.name), "%02x", who);
  }
  return n;
}

bool McPort::startProbe(uint32_t target) {
  ContactInfo* c = node_.contactByKey(target);
  if (!c) return false;
  // Ida pelo caminho conhecido até ao repetidor e volta pelo mesmo (ao contrário).
  uint8_t path[MAX_PATH_SIZE];
  uint8_t n = 0;
  if (c->out_path_len != OUT_PATH_UNKNOWN) {
    const int hops = c->out_path_len & 63, hs = (c->out_path_len >> 6) + 1;
    if (2 * hops + 1 > MAX_PATH_SIZE) return false;
    for (int i = 0; i < hops; i++) path[n++] = c->out_path[i * hs];
    path[n++] = c->id.pub_key[0];
    for (int i = hops; i-- > 0;) path[n++] = c->out_path[i * hs];
  } else {
    path[n++] = c->id.pub_key[0];  // sem caminho: tenta como vizinho direto
  }
  memcpy(path_, path, n);
  tag_ = platform::random32();
  const uint32_t timeout = node_.sendTrace(path, n, tag_);
  if (!timeout) return false;
  probing_ = true;
  done_ = false;
  target_ = target;
  pathN_ = n;
  deadline_ = platform::millis32() + timeout;
  return true;
}

void McPort::onTrace(const mesh::Packet* pkt, uint32_t tag, uint32_t, uint8_t, const uint8_t* snrs, const uint8_t*,
                     uint8_t pathLen) {
  if (!probing_ || done_ || tag != tag_) return;
  done_ = true;
  routeOk_ = true;
  routeN_ = pathN_;
  memcpy(routePath_, path_, pathN_);
  for (int i = 0; i < pathN_; i++) routeSnr_[i] = i < pathLen ? int8_t(snrs[i]) : INT8_MIN;
  routeSnr_[pathN_] = int8_t(pkt->getSNR() * 4);
  result_ = ProbeResult();
  result_.ok = true;
  result_.target = target_;
  result_.snrDown = pkt->getSNR();
  // o primeiro repetidor do caminho diz como nos ouviu (SNR × 4)
  if (pkt->path_len) {
    result_.snrUp = int8_t(snrs[0]) / 4.0f;
    result_.hasUp = true;
  }
  result_.hops = int8_t(pathN_);
}

ProbeStatus McPort::probeStatus(ProbeResult& r) {
  if (!probing_) return PS_IDLE;
  if (!done_ && int32_t(platform::millis32() - deadline_) < 0) return PS_WAITING;
  probing_ = false;
  if (done_) {
    r = result_;
  } else {
    r = ProbeResult();
    r.target = target_;
  }
  nameOf(target_, r.name, sizeof(r.name));
  return PS_DONE;
}

int McPort::candidates(Candidate* out, int cap) {
  int n = 0;
  ContactInfo c;
  for (int i = 0; i < node_.contactCount() && n < cap; i++) {
    if (!node_.contactAt(i, c) || c.type != ADV_TYPE_REPEATER) continue;
    Candidate& k = out[n++];
    k = Candidate();
    k.id = mc::Node::keyOf(c.id.pub_key);
    snprintf(k.name, sizeof(k.name), "%s", c.name);
    k.hops = c.out_path_len == OUT_PATH_UNKNOWN ? -1 : int8_t(c.out_path_len & 63);
    if (c.gps_lat || c.gps_lon) {
      k.hasPos = true;
      k.lat = c.gps_lat / 1e6;
      k.lon = c.gps_lon / 1e6;
    }
  }
  // os mais recentes primeiro
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0; j--) {
      ContactInfo* a = node_.contactByKey(out[j].id);
      ContactInfo* b = node_.contactByKey(out[j - 1].id);
      if (!a || !b || a->lastmod <= b->lastmod) break;
      const Candidate t = out[j];
      out[j] = out[j - 1];
      out[j - 1] = t;
    }
  return n;
}

bool McPort::nameOf(uint32_t id, char* out, size_t cap) {
  ContactInfo* c = node_.contactByKey(id);
  if (c) snprintf(out, cap, "%s", c->name);
  else snprintf(out, cap, "%08x", unsigned(id));
  return c != nullptr;
}

// O repetidor com posição cujo primeiro byte da chave é hash.
bool McPort::hopPos(uint8_t hash, double& lat, double& lon) {
  ContactInfo c;
  for (int k = 0; k < node_.contactCount(); k++)
    if (node_.contactAt(k, c) && c.type != ADV_TYPE_CHAT && c.id.pub_key[0] == hash && (c.gps_lat || c.gps_lon)) {
      lat = c.gps_lat / 1e6;
      lon = c.gps_lon / 1e6;
      return true;
    }
  return false;
}

// O caminho vai e volta pelos mesmos repetidores: [r1 … rk, alvo, rk … r1].
// A ida é nós → r1 … rk → alvo; a volta, alvo → rk … r1 → nós.
int McPort::lastRoute(bool back, RouteHop* out, int cap) {
  if (!routeOk_ || !routeN_) return 0;
  const int mid = routeN_ / 2;  // índice do alvo no caminho
  int n = 0;
  auto add = [&](int pi, int si, bool me) {  // pi: posição no caminho; si: o SNR com que ouviu
    if (n >= cap) return;
    RouteHop& h = out[n++];
    h = RouteHop();
    h.me = me;
    if (!me) h.hasPos = hopPos(routePath_[pi], h.lat, h.lon);
    if (si >= 0 && routeSnr_[si] != INT8_MIN) { h.snr = routeSnr_[si] / 4.0f; h.hasSnr = true; }
  };
  if (!back) {
    add(0, -1, true);
    for (int i = 0; i <= mid; i++) add(i, i, false);
  } else {
    add(mid, -1, false);
    for (int i = mid + 1; i < routeN_; i++) add(i, i, false);
    add(0, routeN_, true);
  }
  return n;
}

bool McPort::positionOf(uint32_t id, double& lat, double& lon) {
  ContactInfo* c = node_.contactByKey(id);
  if (!c || (!c->gps_lat && !c->gps_lon)) return false;
  lat = c->gps_lat / 1e6;
  lon = c->gps_lon / 1e6;
  return true;
}

}  // namespace cov
