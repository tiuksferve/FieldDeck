// solar.h — dados de propagação do hamqsl.com (N0NBH): fluxo solar, índices
// A/K, raios X, manchas e condições por banda de dia e de noite.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace solar {

enum Cond : uint8_t { C_UNKNOWN, C_POOR, C_FAIR, C_GOOD };

struct Data {
  bool valid = false;
  char updated[32] = "";   // "22 Dec 2026 1941 GMT"
  int sfi = 0, sunspots = 0, a = 0, k = 0;
  char xray[8] = "";
  float solarWind = 0;     // km/s
  float bz = 0;            // nT
  // 80m-40m, 30m-20m, 17m-15m, 12m-10m
  Cond day[4] = {}, night[4] = {};
  bool esEurope = false, es6m = false, es4m = false, es2m = false, aurora = false;
};
extern const char* const BAND_GROUPS[4];

bool parse(const char* xml, size_t len, Data& out);

}  // namespace solar
