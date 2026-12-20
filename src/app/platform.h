// platform.h — o pouco que a lógica portátil precisa do sistema.
// No T-Deck vem de main.cpp; nos testes no Linux vem de tests/host.
#pragma once
#include <stdint.h>

namespace platform {
uint32_t millis32();      // ms desde o arranque (dá a volta aos 49 dias)
uint32_t epoch();         // hora UTC (s) do GPS; 0 enquanto não se sabe
uint32_t random32();
int16_t tzOffsetMin();    // fuso para mostrar horas (minutos)
}  // namespace platform
