// Tempo no ar inventado para as capturas: emissões espalhadas pela última hora.
#pragma once
#include "app/airledger.h"

inline bool g_airFull = false;  // true = limite esgotado
inline void demoAir(AirInfo& out) {
  uint32_t in[AirLedger::N] = {};
  static const uint8_t at[] = {1, 4, 5, 9, 14, 15, 21, 27, 28, 33, 39, 46, 52};
  static const uint16_t ms[] = {900, 2200, 700, 1400, 3100, 1200, 800, 2600, 1900, 700, 1500, 1100, 2300};
  for (int i = 0; i < 13; i++) in[at[i]] = g_airFull ? 27800u : ms[i];
  AirLedger l;
  l.restore(in, 0);
  out.from(l, 0, 10, 2200);
}
