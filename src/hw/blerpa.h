// blerpa.h — reconhecer o telemóvel pelo endereço Bluetooth que ele vai mudando.
//
// Os telemóveis ligam-se com um endereço temporário (RPA): 3 bytes ao acaso e 3
// calculados com a chave de identidade (IRK) que deram ao emparelhar.
#pragma once
#include <stdint.h>
#include <string.h>

namespace blerpa {

// addr, irk: como no NimBLE (byte menos significativo primeiro).
inline bool isRpa(uint8_t type, const uint8_t addr[6]) { return type == 1 && (addr[5] & 0xC0) == 0x40; }

// encrypt(key, in, out): AES-128 com tudo na mesma ordem (ble_sm_alg_encrypt); 0 = ok.
template <typename Enc>
bool matches(const uint8_t addr[6], const uint8_t irk[16], Enc encrypt) {
  uint8_t in[16] = {0}, out[16];
  memcpy(in, addr + 3, 3);
  return encrypt(irk, in, out) == 0 && !memcmp(out, addr, 3);
}

}  // namespace blerpa
