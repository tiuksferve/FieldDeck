// cov.h — amostras de cobertura (portátil: corre no T-Deck e nos testes no PC).
//
// Uma amostra é um "ouvi X com este sinal, aqui" (passiva) ou o resultado de
// uma sonda: traceroute no Meshtastic, trace no MeshCore, com o SNR nos dois
// sentidos. Ficam num anel em memória (para o mapa e a lista) e numa linha de
// CSV no cartão; o CSV também se lê de volta e exporta para KML.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace cov {

enum Net : uint8_t { NET_MT, NET_MC, NET_COUNT };
enum Kind : uint8_t { K_HEARD, K_PROBE_OK, K_PROBE_FAIL };

const char* netName(uint8_t n);   // "M-Powered" / "MeshCore"
const char* netShort(uint8_t n);  // "MP" (M-Powered) / "MC"

struct Sample {
  uint32_t epoch = 0;     // UTC (0 = sem hora)
  uint32_t ms = 0;        // millis() quando se registou (só em memória)
  int32_t latE7 = 0, lonE7 = 0;
  uint8_t net = NET_MT, kind = K_HEARD;
  int8_t hops = -1;       // -1 = desconhecido
  uint32_t from = 0;      // MT: número do nó; MC: 4 bytes da chave (ou 1 byte do caminho)
  char name[16] = "";
  float snr = 0;          // como o ouvimos (sonda: a resposta)
  int16_t rssi = 0;
  float snrUp = 0;        // sonda: como o outro lado nos ouviu
  bool hasUp = false;
  double lat() const { return latE7 / 1e7; }
  double lon() const { return lonE7 / 1e7; }
};

// Cor do SNR (mesma escala no mapa, na lista e no KML): ≥ 5 bom … < −10 mau.
uint8_t snrLevel(float snr);  // 0 bom, 1 razoável, 2 fraco, 3 mau

// ── CSV ──
extern const char* const CSV_HEADER;
size_t toCsv(const Sample& s, char* out, size_t cap);
bool fromCsv(const char* line, Sample& s);  // false para o cabeçalho ou lixo

// ── KML (Google Earth, QGIS) ──
// Pontos com o estilo do nível do SNR, numa pasta por rede.
size_t kmlHeader(char* out, size_t cap, const char* title);
size_t kmlPlacemark(const Sample& s, char* out, size_t cap, bool en);
size_t kmlFooter(char* out, size_t cap);

// ── memória ──
class Store {
 public:
  // buf: espaço para cap amostras (no T-Deck vem da PSRAM).
  Store(Sample* buf, size_t cap) : buf_(buf), cap_(cap) {}
  void add(const Sample& s);
  size_t count() const { return n_; }
  const Sample& at(size_t i) const;  // 0 = mais recente
  void clear();
  uint32_t version() const { return version_; }

  struct Stats {
    uint32_t heard = 0, ok = 0, fail = 0;
    float bestSnr = -99;
    uint32_t lastMs = 0;
  };
  const Stats& stats(uint8_t net) const { return stats_[net < NET_COUNT ? net : 0]; }

 private:
  Sample* buf_;
  size_t cap_, head_ = 0, n_ = 0;
  uint32_t version_ = 0;
  Stats stats_[NET_COUNT];
};

// ── sondas ──
// Uma sonda quando nos deslocámos everyM metros desde a última, ou passaram
// everyS segundos; nunca antes de minGapS (o traceroute do Meshtastic tem 30 s).
struct ProbePlan {
  uint16_t everyM = 200;
  uint16_t everyS = 120;
  uint16_t minGapS = 30;
};
class ProbeClock {
 public:
  bool due(uint32_t nowMs, bool fix, double lat, double lon, const ProbePlan& p) const;
  void mark(uint32_t nowMs, bool fix, double lat, double lon);
  void reset() { have_ = false; }

 private:
  bool have_ = false, haveFix_ = false;
  uint32_t ms_ = 0;
  double lat_ = 0, lon_ = 0;
};

double distanceM(double lat1, double lon1, double lat2, double lon2);

}  // namespace cov
