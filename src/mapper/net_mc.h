// net_mc.h — a rede MeshCore para a Cobertura (o mesmo mc::Node da app MeshCore).
#pragma once
#include "mapper/cov.h"
#include "mapper/net.h"
#include "mc/mc_node.h"

namespace cov {

class McPort : public NetPort, public mc::NodeListener {
 public:
  McPort(mc::Node& node, void (*activate)());
  uint8_t net() const override { return NET_MC; }
  void activate() override;
  void loop() override;
  int takeHeard(Heard* out, int cap) override;
  bool startProbe(uint32_t target) override;
  ProbeStatus probeStatus(ProbeResult& r) override;
  void cancelProbe() override { probing_ = false; }
  uint16_t minGapS() const override { return 10; }
  int candidates(Candidate* out, int cap) override;  // repetidores
  bool nameOf(uint32_t id, char* out, size_t cap) override;
  bool positionOf(uint32_t id, double& lat, double& lon) override;
  int lastRoute(bool back, RouteHop* out, int cap) override;

  void onTrace(const mesh::Packet* pkt, uint32_t tag, uint32_t auth, uint8_t flags, const uint8_t* snrs,
               const uint8_t* hashes, uint8_t pathLen) override;

 private:
  mc::Node& node_;
  void (*activate_)();
  uint32_t lastVer_ = 0;
  bool probing_ = false, done_ = false;
  uint32_t tag_ = 0, target_ = 0, deadline_ = 0;
  uint8_t pathN_ = 0;
  uint8_t path_[64];  // o caminho da sonda em curso (1 byte por repetidor)
  ProbeResult result_;
  // a última sonda com resposta: o caminho e o SNR de cada salto
  uint8_t routePath_[64], routeN_ = 0;
  int8_t routeSnr_[65];  // × 4; o último é como nós ouvimos a resposta
  bool routeOk_ = false;
  bool hopPos(uint8_t hash, double& lat, double& lon);
};

}  // namespace cov
