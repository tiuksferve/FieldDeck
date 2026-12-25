#pragma once
#include <stdint.h>
// Limites de duty cycle das bandas SRD europeias (ETSI EN 300 220, ERC/REC 70-03
// anexo 1), para os rádios cuja configuração é só frequência e largura de banda
// (MeshCore). O canal ocupa [f − bw/2, f + bw/2]; vale o limite mais apertado
// das bandas em que toca. Fora destas bandas devolve 100 (sem limite europeu:
// valem as regras locais, que o utilizador deve conhecer).
namespace etsi {

struct Band {
  float lo, hi;     // MHz
  float dutyPct;    // % por hora
  int8_t powerDbm;  // potência máxima (ERP): 10 mW = 10 dBm, 25 mW = 14, 500 mW = 27
};

static const Band BANDS[] = {
    {433.05f, 434.79f, 10.0f, 10},
    {863.0f, 865.0f, 0.1f, 14},
    {865.0f, 868.0f, 1.0f, 14},
    {868.0f, 868.6f, 1.0f, 14},
    {868.6f, 868.7f, 0.1f, 10},  // entre sub-bandas: o limite mais baixo
    {868.7f, 869.2f, 0.1f, 14},
    {869.2f, 869.4f, 0.1f, 10},
    {869.4f, 869.65f, 10.0f, 27},
    {869.65f, 869.7f, 0.1f, 10},
    {869.7f, 870.0f, 1.0f, 14},
};

static inline float dutyPercent(float freqMHz, float bwKHz) {
  const float half = bwKHz / 2000.0f;
  const float lo = freqMHz - half, hi = freqMHz + half;
  float duty = 100.0f;
  for (const Band& b : BANDS)
    if (hi > b.lo && lo < b.hi && b.dutyPct < duty) duty = b.dutyPct;
  return duty;
}

// Potência máxima no canal (o mais baixo das bandas em que toca); 127 fora delas.
static inline int8_t powerLimitDbm(float freqMHz, float bwKHz) {
  const float half = bwKHz / 2000.0f;
  const float lo = freqMHz - half, hi = freqMHz + half;
  int8_t p = 127;
  for (const Band& b : BANDS)
    if (hi > b.lo && lo < b.hi && b.powerDbm < p) p = b.powerDbm;
  return p;
}

}  // namespace etsi
