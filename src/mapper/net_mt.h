// net_mt.h — a rede Meshtastic para a Cobertura (router do FieldDeck).
#pragma once
#include "mapper/cov.h"
#include "mapper/net.h"

class Mesh;
class NodeDB;

namespace cov {

class MtPort : public NetPort {
 public:
  // activate: põe o rádio nos parâmetros Meshtastic; poll: entrega ao router
  // os pacotes recebidos (no T-Deck, g_radio.poll).
  MtPort(Mesh& mesh, NodeDB& db, void (*activate)(), void (*poll)());
  uint8_t net() const override;
  void activate() override;
  void loop() override;
  int takeHeard(Heard* out, int cap) override;
  bool startProbe(uint32_t target) override;
  ProbeStatus probeStatus(ProbeResult& r) override;
  void cancelProbe() override { probing_ = false; }
  uint16_t minGapS() const override { return 30; }  // o router só deixa um traceroute a cada 30 s
  int candidates(Candidate* out, int cap) override;
  bool nameOf(uint32_t id, char* out, size_t cap) override;
  bool positionOf(uint32_t id, double& lat, double& lon) override;
  int lastRoute(bool back, RouteHop* out, int cap) override;

 private:
  Mesh& mesh_;
  NodeDB& db_;
  void (*activate_)();
  void (*poll_)();
  uint32_t lastVer_ = 0;
  bool probing_ = false;
  uint32_t probeTarget_ = 0, probeStart_ = 0;
};

}  // namespace cov
