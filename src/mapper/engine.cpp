#include "mapper/engine.h"

#include <math.h>
#include <string.h>

namespace cov {

Engine::Engine(Store& store, NetPort* mt, NetPort* mc) : store_(store) {
  ports_[NET_MT] = mt;
  ports_[NET_MC] = mc;
}

void Engine::begin(uint32_t nowMs) { activate(settings.mode == MODE_MC ? NET_MC : NET_MT, nowMs); }

void Engine::activate(uint8_t net, uint32_t nowMs) {
  if (probing_) {  // a sonda da outra rede já não volta
    ports_[active_]->cancelProbe();
    probing_ = false;
  }
  active_ = net;
  switchedMs_ = nowMs;
  ports_[net]->activate();
  if (onSwitch) onSwitch(net);
}

void Engine::pause(bool on, uint32_t nowMs) {
  if (on == paused_) return;
  paused_ = on;
  if (on) {
    if (probing_) {
      ports_[active_]->cancelProbe();
      probing_ = false;
    }
  } else {
    activate(active_, nowMs);  // o rádio volta à rede (e o que ficou para trás não conta)
  }
}

void Engine::setMode(uint8_t mode, uint32_t nowMs) {
  settings.mode = mode;
  if (paused_) {  // fica escolhida; o rádio muda ao retomar
    if (mode == MODE_MT) active_ = NET_MT;
    else if (mode == MODE_MC) active_ = NET_MC;
    return;
  }
  if (mode == MODE_MT && active_ != NET_MT) activate(NET_MT, nowMs);
  else if (mode == MODE_MC && active_ != NET_MC) activate(NET_MC, nowMs);
  else if (mode == MODE_ALT) switchedMs_ = nowMs;
}

void Engine::setPosition(bool fix, double lat, double lon, uint32_t epoch) {
  fix_ = fix;
  if (fix) {
    lat_ = lat;
    lon_ = lon;
  }
  epoch_ = epoch;
}

uint32_t Engine::switchInMs(uint32_t nowMs) const {
  if (settings.mode != MODE_ALT) return 0;
  const uint32_t el = nowMs - switchedMs_, per = uint32_t(settings.altSec) * 1000;
  return el >= per ? 0 : per - el;
}

void Engine::record(Sample& s, uint32_t nowMs) {
  s.ms = nowMs;
  s.epoch = epoch_;
  s.latE7 = int32_t(lround(lat_ * 1e7));
  s.lonE7 = int32_t(lround(lon_ * 1e7));
  store_.add(s);
  if (onSample) onSample(s);
}

void Engine::loop(uint32_t nowMs) {
  if (paused_) return;
  NetPort& p = *ports_[active_];
  p.loop();

  // o que se ouviu
  Heard hb[16];
  const int n = p.takeHeard(hb, 16);
  for (int i = 0; i < n; i++) {
    Last& l = lastHeard_[active_];
    l.have = true;
    l.ms = nowMs;
    l.heard = hb[i];
    if (!settings.heard || !fix_) continue;
    Sample s;
    s.net = active_;
    s.kind = K_HEARD;
    s.from = hb[i].from;
    memcpy(s.name, hb[i].name, sizeof(s.name));
    s.name[sizeof(s.name) - 1] = 0;
    s.snr = hb[i].snr;
    s.rssi = hb[i].rssi;
    s.hops = hb[i].hops;
    record(s, nowMs);
  }

  // sonda a decorrer
  if (probing_) {
    ProbeResult r;
    const ProbeStatus st = p.probeStatus(r);
    if (st != PS_WAITING) probing_ = false;
    if (st == PS_DONE) {
      LastProbe& lp = lastProbe_[active_];
      lp.have = true;
      lp.ms = nowMs;
      lp.r = r;
      if (r.ok) lp.ok++;
      if (fix_) {
        Sample s;
        s.net = active_;
        s.kind = r.ok ? K_PROBE_OK : K_PROBE_FAIL;
        s.from = r.target;
        memcpy(s.name, r.name, sizeof(s.name));
        s.name[sizeof(s.name) - 1] = 0;
        s.snr = r.snrDown;
        s.rssi = r.rssi;
        s.snrUp = r.snrUp;
        s.hasUp = r.hasUp;
        s.hops = r.hops;
        record(s, nowMs);
      }
    }
  }

  // alternar de rede (nunca a meio de uma sonda)
  if (settings.mode == MODE_ALT && !probing_ && nowMs - switchedMs_ >= uint32_t(settings.altSec) * 1000) {
    activate(active_ == NET_MT ? NET_MC : NET_MT, nowMs);
    return;
  }

  // sonda nova
  const uint32_t target = settings.target[active_];
  if (!probing_ && target && (settings.probes || forceProbe_)) {
    ProbePlan plan = settings.plan;
    if (plan.minGapS < p.minGapS()) plan.minGapS = p.minGapS();
    const bool due = forceProbe_ ? true : clocks_[active_].due(nowMs, fix_, lat_, lon_, plan);
    // a seguir a mudar de rede, dá ao rádio uns segundos para ouvir primeiro
    if (due && nowMs - switchedMs_ >= 3000) {
      forceProbe_ = false;
      clocks_[active_].mark(nowMs, fix_, lat_, lon_);
      if (p.startProbe(target)) {
        probing_ = true;
        probeStarted_ = nowMs;
        lastProbe_[active_].sent++;
      }
    }
  }
}

}  // namespace cov
