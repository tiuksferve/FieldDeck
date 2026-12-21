// engine.h — o motor da Cobertura: qual rede está no rádio, o que se ouviu e
// as sondas. Portátil (testado no PC com as duas pilhas simuladas).
#pragma once
#include "mapper/cov.h"
#include "mapper/net.h"

namespace cov {

enum Mode : uint8_t { MODE_MT, MODE_MC, MODE_ALT };

struct Settings {
  uint8_t mode = MODE_ALT;
  uint16_t altSec = 60;        // alternar: tempo em cada rede
  bool probes = true;
  bool heard = true;           // amostras passivas (tudo o que se ouve)
  ProbePlan plan;
  uint32_t target[NET_COUNT] = {0, 0};
};

class Engine {
 public:
  Engine(Store& store, NetPort* mt, NetPort* mc);
  Settings settings;
  void (*onSample)(const Sample& s) = nullptr;   // cartão SD, som…
  void (*onSwitch)(uint8_t net) = nullptr;       // aviso no ecrã

  void begin(uint32_t nowMs);
  void setPosition(bool fix, double lat, double lon, uint32_t epoch);
  void loop(uint32_t nowMs);
  void setMode(uint8_t mode, uint32_t nowMs);    // muda de rede já, se for preciso
  void probeNow() { forceProbe_ = true; }
  // Parado (o rádio está noutra coisa, p. ex. o espectro): as redes não correm.
  // Ao retomar, a rede activa volta ao rádio.
  void pause(bool on, uint32_t nowMs);
  bool paused() const { return paused_; }

  uint8_t active() const { return active_; }
  NetPort& port(uint8_t net) { return *ports_[net]; }
  bool probing() const { return probing_; }
  uint32_t probeStartedMs() const { return probeStarted_; }
  uint32_t switchInMs(uint32_t nowMs) const;     // alternar: falta isto para mudar
  bool fix() const { return fix_; }

  struct Last {
    bool have = false;
    uint32_t ms = 0;
    Heard heard;
  };
  const Last& lastHeard(uint8_t net) const { return lastHeard_[net]; }
  struct LastProbe {
    bool have = false;
    uint32_t ms = 0;
    ProbeResult r;
    uint16_t sent = 0, ok = 0;
  };
  const LastProbe& lastProbe(uint8_t net) const { return lastProbe_[net]; }

 private:
  Store& store_;
  NetPort* ports_[NET_COUNT];
  uint8_t active_ = NET_MT;
  uint32_t switchedMs_ = 0;
  bool fix_ = false, probing_ = false, forceProbe_ = false, paused_ = false;
  double lat_ = 0, lon_ = 0;
  uint32_t epoch_ = 0, probeStarted_ = 0;
  ProbeClock clocks_[NET_COUNT];
  Last lastHeard_[NET_COUNT];
  LastProbe lastProbe_[NET_COUNT];

  void activate(uint8_t net, uint32_t nowMs);
  void record(Sample& s, uint32_t nowMs);
};

}  // namespace cov
