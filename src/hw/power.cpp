#include "hw/power.h"

#include <Arduino.h>

#include "board.h"

static float g_v = 0;
static uint32_t g_last = 0;

void power::begin() {
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);
  g_last = 0;
  update();
}

void power::update() {
  if (g_last && millis() - g_last < 5000) return;
  g_last = millis();
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(PIN_BAT_ADC);
  float v = mv / 8.0f * 2.0f / 1000.0f;
  g_v = g_v == 0 ? v : g_v * 0.7f + v * 0.3f;  // filtro: o ADC do ESP32 é ruidoso
}

float power::voltage() { return g_v; }

int power::percent() {
  // Sem bateria ou a carregar por USB o divisor lê acima de ~4,25 V.
  if (g_v > 4.25f) return 101;
  static const float curve[][2] = {{4.15f, 100}, {4.05f, 90}, {3.97f, 80}, {3.90f, 70}, {3.83f, 60}, {3.78f, 50},
                                   {3.74f, 40},  {3.70f, 30}, {3.66f, 20}, {3.60f, 10}, {3.40f, 0}};
  if (g_v >= curve[0][0]) return 100;
  for (size_t i = 1; i < sizeof(curve) / sizeof(curve[0]); i++) {
    if (g_v >= curve[i][0]) {
      float f = (g_v - curve[i][0]) / (curve[i - 1][0] - curve[i][0]);
      return int(curve[i][1] + f * (curve[i - 1][1] - curve[i][1]) + 0.5f);
    }
  }
  return 0;
}
