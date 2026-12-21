// Funções do Arduino/ESP32 que o MeshCore usa e o Linux não tem.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#ifdef __cplusplus
inline char* ltoa(long v, char* buf, int base) {
  if (base == 16) sprintf(buf, "%lx", v);
  else sprintf(buf, "%ld", v);
  return buf;
}
#endif
