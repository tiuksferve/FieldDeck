// astro.h — Sol e Lua para o radioamador: posição (azimute/elevação), nascer e
// pôr, crepúsculo, linha cinzenta e fase da Lua (EME).
//
// Sol: fórmulas de baixa precisão da NOAA/Meeus (~0,01°). Lua: série de Meeus
// (cap. 47) truncada aos termos principais (~0,05°), com paralaxe topocêntrica.
// Tempo em segundos Unix (UTC). Elevações geométricas (sem refração).
#pragma once
#include <stdint.h>

namespace astro {

struct Pos {
  double az = 0, el = 0;    // graus (azimute a partir do Norte, para Este)
  double ra = 0, dec = 0;   // graus, geocêntricos
  double distKm = 0;
};

double julian(double unixSec);
void sun(double t, double lat, double lon, Pos& p);

struct MoonInfo {
  Pos p;
  double illum = 0;     // 0 … 1
  bool waxing = false;  // crescente
  double elong = 0;     // graus entre Sol e Lua
};
void moon(double t, double lat, double lon, MoonInfo& m);
int moonPhaseIndex(double illum, bool waxing);  // 0 nova … 4 cheia … 7

// Limiar cruzado entre t0 e t1 (procura a cada 10 min e afina a ~5 s).
struct RiseSet {
  uint32_t rise = 0, set = 0;  // 0 = não acontece no intervalo
  bool alwaysUp = false, alwaysDown = false;
};
RiseSet sunCross(uint32_t t0, uint32_t t1, double lat, double lon, double elevDeg);
inline RiseSet sunRiseSet(uint32_t t0, uint32_t t1, double lat, double lon) { return sunCross(t0, t1, lat, lon, -0.8333); }
RiseSet moonRiseSet(uint32_t t0, uint32_t t1, double lat, double lon);

}  // namespace astro
