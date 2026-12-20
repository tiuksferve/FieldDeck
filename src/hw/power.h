// power.h — bateria (ADC no GPIO 4, divisor 1:2).
#pragma once
#include <stdint.h>

namespace power {
void begin();
void update();      // de 5 em 5 s chega
float voltage();
int percent();      // 0–100; 101 = alimentado por USB (convenção Meshtastic)
}  // namespace power
