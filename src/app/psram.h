// psram.h — dados grandes e pouco mexidos na PSRAM (8 MB) em vez da RAM interna.
//
// A RAM interna (~300 KB) é a única que serve ao Bluetooth, ao Wi-Fi, ao TLS e às
// pilhas das tarefas. Uso, no lugar de "static T nome[N]":
//   static T (&nome)[N] = psram::cold<T[N]>();
// Só dentro de funções: antes do setup() a PSRAM pode ainda não estar disponível.
// Não serve para o que é lido em interrupções nem para as tarefas do som.
#pragma once
#include <stdlib.h>
#include <new>
#if __has_include(<esp_heap_caps.h>)
#include <esp_heap_caps.h>
#endif

namespace psram {
template <typename T>
T& cold() {  // a zeros, ou com os valores por defeito do tipo; nunca se liberta
  struct Box { T v; };
  void* p = nullptr;
#ifdef MALLOC_CAP_SPIRAM
  p = heap_caps_malloc(sizeof(Box), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
  if (!p) p = malloc(sizeof(Box));
  if (!p) abort();
  return (new (p) Box())->v;
}
}  // namespace psram
