// locator.h — Maidenhead (QTH locator): de coordenadas para "IN51ab" e de volta.
#pragma once
#include <stddef.h>

namespace loc {

// chars: 2, 4, 6, 8 ou 10. Devolve false se as coordenadas forem inválidas.
bool toLocator(double lat, double lon, int chars, char* out, size_t cap);
// Centro do quadrado. Aceita maiúsculas ou minúsculas, 2 a 10 caracteres (par).
bool fromLocator(const char* s, double& lat, double& lon);
bool valid(const char* s);

}  // namespace loc
