// O Ed25519 do rweather/Crypto refere o gerador RNG (só para gerar chaves,
// que o MeshCore não usa dele). No Linux basta isto para ligar.
#include <stdlib.h>
#include <RNG.h>
RNGClass::RNGClass() {}
RNGClass::~RNGClass() {}
void RNGClass::rand(uint8_t* data, size_t len) {
  for (size_t i = 0; i < len; i++) data[i] = uint8_t(::rand());
}
RNGClass RNG;
