// calc.h — contas de antena e de linha para o radioamador (só cabeçalho).
#pragma once
#include <math.h>

namespace calc {

constexpr double C_MPS = 299792458.0;

inline double wavelengthM(double mhz) { return C_MPS / (mhz * 1e6); }
// Comprimentos práticos (fio nu, factor de encurtamento ~0,95).
inline double dipoleM(double mhz, double k = 0.95) { return wavelengthM(mhz) / 2 * k; }
inline double quarterM(double mhz, double k = 0.95) { return wavelengthM(mhz) / 4 * k; }
inline double fiveEighthM(double mhz, double k = 0.95) { return wavelengthM(mhz) * 0.625 * k; }

// ROE → coeficiente de reflexão, perda de retorno e perda por desadaptação.
inline double gammaFromSwr(double swr) { return swr <= 1 ? 0 : (swr - 1) / (swr + 1); }
inline double returnLossDb(double swr) {
  const double g = gammaFromSwr(swr);
  return g <= 0 ? 99 : -20 * log10(g);
}
inline double mismatchLossDb(double swr) {
  const double g = gammaFromSwr(swr);
  return -10 * log10(1 - g * g);
}
inline double reflectedPct(double swr) {
  const double g = gammaFromSwr(swr);
  return g * g * 100;
}
inline double swrFromReturnLoss(double rl) {
  const double g = pow(10, -rl / 20);
  return (1 + g) / (1 - g);
}

inline double wattsFromDbm(double dbm) { return pow(10, (dbm - 30) / 10); }
inline double dbmFromWatts(double w) { return w > 0 ? 10 * log10(w) + 30 : -999; }
// Unidades S: S9 = −73 dBm abaixo de 30 MHz, −93 dBm acima; 6 dB por unidade.
inline double sUnits(double dbm, double mhz) {
  const double s9 = mhz < 30 ? -73 : -93;
  return 9 + (dbm - s9) / 6;
}

// Cabos coaxiais: perda aproximada (dB/100 m) = a·√f + b·f, a partir de dois
// pontos típicos de catálogo (100 e 1000 MHz).
struct Coax {
  const char* name;
  double at100, at1000;  // dB/100 m
  double vf;             // factor de velocidade
};
inline const Coax* coaxTable(int& n) {
  static const Coax t[] = {
      {"RG-58", 16.0, 60.0, 0.66},
      {"RG-8X", 12.0, 43.0, 0.78},
      {"RG-213", 7.0, 26.0, 0.66},
      {"LMR-400", 3.9, 13.5, 0.85},
  };
  n = int(sizeof(t) / sizeof(t[0]));
  return t;
}
inline double coaxLossDb(const Coax& c, double mhz, double lengthM) {
  // 10a + 100b = at100 ; 31,623a + 1000b = at1000
  const double b = (c.at1000 - 3.16227766 * c.at100) / (1000 - 316.227766);
  const double a = (c.at100 - 100 * b) / 10;
  return (a * sqrt(mhz) + b * mhz) * lengthM / 100;
}

// Horizonte rádio (km), com refração normal (k = 4/3); alturas em metros.
inline double radioHorizonKm(double h1, double h2) { return 4.12 * (sqrt(h1) + sqrt(h2)); }
// Raio da 1.ª zona de Fresnel no meio do percurso (m).
inline double fresnelMidM(double km, double mhz) { return 8.656 * sqrt(km / (mhz / 1000)); }
// Perda em espaço livre (dB).
inline double fsplDb(double km, double mhz) { return 20 * log10(km) + 20 * log10(mhz) + 32.44; }

}  // namespace calc
