// gps.h — GPS do T-Deck Plus (u-blox M10 a 38400 baud; tenta 9600 também).
#pragma once
#include <stdint.h>

struct GpsState {
  bool present = false;     // já vimos NMEA válido
  bool fix = false;
  double lat = 0, lon = 0;
  float altM = 0;
  bool hasAlt = false;
  uint8_t sats = 0;
  float hdop = 99;
  float speedKmh = 0, courseDeg = 0;
  uint32_t fixAgeMs = 0xFFFFFFFF;
  uint32_t baud = 0;
  uint32_t sentences = 0, failed = 0;
  bool timeSet = false;
};

namespace gps {
void begin(bool enabled);
void setEnabled(bool on);
void poll();               // lê a UART, actualiza o estado e o relógio
const GpsState& state();
}  // namespace gps
