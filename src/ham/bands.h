// bands.h — bandas de radioamador (nomes ADIF e Cabrillo) e plano de bandas
// IARU Região 1, simplificado. Confirmar sempre no plano oficial e na licença.
#pragma once
#include <stddef.h>

namespace bands {

struct Band {
  const char* adif;      // "20m", "70cm"
  double lo, hi;         // MHz (limites da tabela ADIF)
  const char* cabrillo;  // VHF e acima: "144", "1.2G"; HF: nullptr (usa os kHz)
};
const Band* byFreq(double mhz);
const Band* byName(const char* adif);
int count();
const Band& at(int i);

struct Segment {
  double lo, hi;
  const char* pt;
  const char* en;
};
const Segment* segment(double mhz);
int segmentCount();
const Segment& segmentAt(int i);

// Frequências habituais (para ←→ no registo).
int presetCount();
double preset(int i);

}  // namespace bands
