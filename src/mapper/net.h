// net.h — o que a Cobertura precisa de cada rede (Meshtastic ou MeshCore).
//
// Cada adaptador embrulha a pilha verdadeira (router do Meshtastic, nó do
// MeshCore): pacotes ouvidos desde a última vez, sondas e o rádio. Só a rede
// activa corre; a outra fica parada até voltar a ser escolhida.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace cov {

struct Heard {
  uint32_t from = 0;
  char name[16] = "";
  float snr = 0;
  int16_t rssi = 0;
  int8_t hops = -1;
};

struct ProbeResult {
  bool ok = false;
  uint32_t target = 0;
  char name[16] = "";
  float snrDown = 0, snrUp = 0;  // volta (como ouvimos) e ida (como nos ouviram)
  bool hasUp = false;
  int16_t rssi = 0;
  int8_t hops = -1;
};

// Um alvo possível para as sondas (para escolher nas definições).
struct Candidate {
  uint32_t id = 0;
  char name[24] = "";
  float snr = 0;
  int8_t hops = -1;
  bool hasPos = false;
  double lat = 0, lon = 0;
};

// Um nó da rota da última sonda (para o mapa). me = nós (a posição vem do GPS).
struct RouteHop {
  bool me = false, hasPos = false;
  double lat = 0, lon = 0;
  float snr = 0;      // como este nó ouviu o anterior
  bool hasSnr = false;
};

enum ProbeStatus : uint8_t { PS_IDLE, PS_WAITING, PS_DONE };

class NetPort {
 public:
  virtual ~NetPort() {}
  virtual uint8_t net() const = 0;
  virtual void activate() = 0;  // rádio nos parâmetros desta rede
  virtual void loop() = 0;      // a pilha a correr (só quando activa)
  virtual int takeHeard(Heard* out, int cap) = 0;  // pacotes ouvidos (RX) desde a última chamada
  virtual bool startProbe(uint32_t target) = 0;
  virtual ProbeStatus probeStatus(ProbeResult& r) = 0;  // PS_DONE uma vez, com r preenchido
  virtual void cancelProbe() = 0;
  virtual uint16_t minGapS() const = 0;
  virtual int candidates(Candidate* out, int cap) = 0;  // mais recentes primeiro
  virtual bool nameOf(uint32_t id, char* out, size_t cap) = 0;
  virtual bool positionOf(uint32_t id, double& lat, double& lon) = 0;
  // A rota da última sonda com resposta, nó a nó: a ida (back = false, de nós
  // ao alvo) ou a volta. 0 = não há.
  virtual int lastRoute(bool back, RouteHop* out, int cap) { return 0; }
};

}  // namespace cov
