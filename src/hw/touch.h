// touch.h — ecrã tátil GT911 do T-Deck (I2C partilhado com o teclado).
// Só lê pontos e passa-os para as coordenadas do ecrã (320×240, rotação 1);
// os gestos (toque, arrastar, pinça) estão em ui/gesture.h.
#pragma once
#include <stdint.h>

namespace touch {

struct Report {
  uint8_t n = 0;  // dedos (0 = levantou)
  int16_t x[2] = {0, 0}, y[2] = {0, 0};
};

bool begin();
bool ok();
bool poll(Report& r);  // true quando há leitura nova (incluindo n = 0 ao levantar)
bool rawDebug(int16_t& rx, int16_t& ry);  // última leitura em bruto (consola série)

bool enabled();
void setEnabled(bool on);  // guarda no NVS da app ("touch_on")
void loadSettings();

}  // namespace touch
