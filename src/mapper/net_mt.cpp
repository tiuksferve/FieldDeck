#include "mapper/net_mt.h"

#include <stdio.h>
#include <string.h>

#include "app/nodedb.h"
#include "mesh/router.h"

namespace cov {

MtPort::MtPort(Mesh& mesh, NodeDB& db, void (*activate)(), void (*poll)())
    : mesh_(mesh), db_(db), activate_(activate), poll_(poll) {}

uint8_t MtPort::net() const { return NET_MT; }

void MtPort::activate() {
  if (activate_) activate_();
  lastVer_ = mesh_.logVersion();  // nada do que ficou para trás conta
}

void MtPort::loop() {
  if (poll_) poll_();
  mesh_.loop();
}

int MtPort::takeHeard(Heard* out, int cap) {
  const uint32_t ver = mesh_.logVersion();
  size_t fresh = ver - lastVer_;
  lastVer_ = ver;
  if (fresh > mesh_.logCount()) fresh = mesh_.logCount();
  int n = 0;
  for (size_t i = fresh; i-- > 0 && n < cap;) {  // do mais antigo para o mais recente
    const PacketLog& p = mesh_.log(i);
    if (p.tx) continue;
    // Quem transmitiu o que ouvimos: a origem, ou (se veio por saltos) o último
    // retransmissor, de quem o pacote só traz o byte baixo.
    uint32_t who = p.from;
    if (p.hops > 0 && p.relayNode) {
      who = 0;
      for (size_t k = 0; k < db_.count(); k++)
        if ((db_.at(k).num & 0xFF) == p.relayNode && db_.at(k).num != db_.localNum()) { who = db_.at(k).num; break; }
    }
    if (who == db_.localNum()) continue;  // eco de um pacote nosso: não é cobertura de ninguém
    Heard& h = out[n++];
    h = Heard();
    h.from = who;
    h.snr = p.snr;
    h.rssi = p.rssi;
    h.hops = p.hops;
    if (who) nameOf(who, h.name, sizeof(h.name));
    else snprintf(h.name, sizeof(h.name), "?%02x", p.relayNode);
  }
  return n;
}

bool MtPort::startProbe(uint32_t target) {
  if (!target || !mesh_.startTraceroute(target)) return false;
  probing_ = true;
  probeTarget_ = target;
  probeStart_ = mesh_.trace().startedMs;
  return true;
}

ProbeStatus MtPort::probeStatus(ProbeResult& r) {
  if (!probing_) return PS_IDLE;
  const TraceState& t = mesh_.trace();
  if (t.target != probeTarget_ || t.startedMs != probeStart_) {  // outro traceroute por cima
    probing_ = false;
    return PS_IDLE;
  }
  if (t.phase == TraceState::WAITING) return PS_WAITING;
  probing_ = false;
  r = ProbeResult();
  r.target = probeTarget_;
  nameOf(probeTarget_, r.name, sizeof(r.name));
  if (t.phase == TraceState::DONE) {
    r.ok = true;
    r.snrDown = t.snrBackLocal;
    // snrTowards (×4): o primeiro é quem nos ouviu (o destino, ou o 1.º repetidor).
    if (t.rd.snrTowardsLen) {
      r.snrUp = t.rd.snrTowards[0] / 4.0f;
      r.hasUp = true;
    }
    r.hops = int8_t(t.rd.routeLen);
  }
  return PS_DONE;
}

int MtPort::candidates(Candidate* out, int cap) {
  int n = 0;
  // mais recentes primeiro
  static uint16_t order[256];
  const size_t cnt = db_.count() < 256 ? db_.count() : 256;
  for (size_t i = 0; i < cnt; i++) order[i] = uint16_t(i);
  for (size_t i = 1; i < cnt; i++)
    for (size_t j = i; j > 0 && int32_t(db_.at(order[j]).lastHeardMs - db_.at(order[j - 1]).lastHeardMs) > 0; j--) {
      const uint16_t t = order[j];
      order[j] = order[j - 1];
      order[j - 1] = t;
    }
  for (size_t i = 0; i < cnt && n < cap; i++) {
    const ::Node& nd = db_.at(order[i]);
    if (nd.num == mesh_.localNum() || nd.viaMqtt) continue;
    Candidate& c = out[n++];
    c = Candidate();
    c.id = nd.num;
    snprintf(c.name, sizeof(c.name), "%s", nd.longName[0] ? nd.longName : nd.label());
    c.snr = nd.snr;
    c.hops = nd.hops;
    c.hasPos = nd.hasPos;
    if (nd.hasPos) {
      c.lat = nd.lat();
      c.lon = nd.lon();
    }
  }
  return n;
}

bool MtPort::nameOf(uint32_t id, char* out, size_t cap) {
  const ::Node* nd = db_.get(id);
  if (nd) snprintf(out, cap, "%s", nd->label());
  else snprintf(out, cap, "!%08x", unsigned(id));
  return nd != nullptr;
}

// A rota do último traceroute com resposta (o que o router guarda).
int MtPort::lastRoute(bool back, RouteHop* out, int cap) {
  const TraceState& t = mesh_.trace();
  if (t.phase != TraceState::DONE) return 0;
  const mesh::RouteDiscovery& rd = t.rd;
  if (back && !rd.snrBackLen) return 0;  // firmware antigo: sem a volta
  const uint32_t* via = back ? rd.routeBack : rd.route;
  const int vn = back ? rd.routeBackLen : rd.routeLen;
  const int8_t* snr = back ? rd.snrBack : rd.snrTowards;
  const int sn = back ? rd.snrBackLen : rd.snrTowardsLen;
  int n = 0;
  auto add = [&](uint32_t num, bool me, int si) {
    if (n >= cap) return;
    RouteHop& h = out[n++];
    h = RouteHop();
    h.me = me;
    if (!me) h.hasPos = positionOf(num, h.lat, h.lon);
    if (si >= 0 && si < sn && snr[si] != INT8_MIN) { h.snr = snr[si] / 4.0f; h.hasSnr = true; }
  };
  add(back ? t.target : 0, !back, -1);
  for (int i = 0; i < vn; i++) add(via[i], false, i);
  add(back ? 0 : t.target, back, vn);
  return n;
}

bool MtPort::positionOf(uint32_t id, double& lat, double& lon) {
  const ::Node* nd = db_.get(id);
  if (!nd || !nd->hasPos) return false;
  lat = nd->lat();
  lon = nd->lon();
  return true;
}

}  // namespace cov
