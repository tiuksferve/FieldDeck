// fake_spectrum.h — banda dos 868 MHz inventada para as capturas do Espectro.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

// RSSI (dBm) em mhz no instante t (ms): ruído, uma portadora, pacotes das duas
// redes LoRa e de LoRaWAN, nos sítios onde costumam estar.
static float simBandRssi(float mhz, uint32_t t) {
  float v = -121.5f + float(rand() % 41 - 20) / 10.0f;
  auto on = [&](float f, float halfKHz) { return fabsf(mhz - f) * 1000 < halfKHz; };
  auto add = [&](float x) { if (x > v) v = x; };
  if (on(865.2f, 70)) add(-104.5f + float(rand() % 10) / 10.0f);   // portadora (alarme?)
  if (on(869.525f, 150) && t % 2700 < 420) add(-84);               // M-Powered LongFast
  if (on(869.525f, 260) && t % 2700 < 420) add(-97);               //   abas do filtro
  if (on(869.618f, 50) && (t + 900) % 3100 < 160) add(-91);        // MeshCore
  if (on(868.1f, 80) && (t + 300) % 1300 < 90) add(-99);           // LoRaWAN
  if (on(868.3f, 80) && (t + 700) % 1900 < 90) add(-103);
  if (on(868.5f, 80) && (t + 100) % 2300 < 70) add(-106);
  return v;
}
