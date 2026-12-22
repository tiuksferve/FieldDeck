// dxspots.h — spots de DX cluster (telnet): leitura das linhas "DX de …" e da
// resposta a "sh/dx", e uma lista circular dos mais recentes.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace dx {

struct Spot {
  char spotter[12] = "";
  double kHz = 0;
  char call[14] = "";
  char comment[32] = "";
  uint16_t hhmm = 0xFFFF;  // UTC; 0xFFFF = sem hora
  uint32_t rxMs = 0;
};

// Uma linha do cluster; true se for um spot.
bool parseLine(const char* line, Spot& out);

// Modo provável pelo comentário e pela frequência (para o registo).
const char* guessMode(const Spot& s);

class List {
 public:
  static constexpr int CAP = 60;
  // Junta (o mesmo indicativo na mesma frequência ±1 kHz substitui o anterior).
  void add(const Spot& s);
  int count() const { return n_; }
  const Spot& at(int i) const;  // 0 = o mais recente
  void clear() { n_ = 0; head_ = 0; version_++; }
  uint32_t version() const { return version_; }

 private:
  Spot s_[CAP];
  int n_ = 0, head_ = 0;
  uint32_t version_ = 1;
};

}  // namespace dx
