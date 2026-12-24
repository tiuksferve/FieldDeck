// pki.h — DMs cifradas de ponta a ponta, como o Meshtastic 2.5+ (CryptoEngine).
//
// Cada nó tem um par de chaves Curve25519; a pública vai na NodeInfo (User.public_key).
// Uma DM para um nó cuja chave conhecemos sai com channelHash = 0 e o Data
// cifrado com AES-256-CCM (etiqueta de 8 bytes) com a chave
//   SHA-256( X25519(a nossa privada, a pública dele) )
// e o nonce (13 bytes) = id do pacote (8, LE) · extraNonce (4) sobrepostos · from (4).
// No fim do pacote vão a etiqueta (8) e o extraNonce aleatório (4): +12 bytes.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace pki {

constexpr size_t KEY_LEN = 32;
constexpr size_t OVERHEAD = 12;  // etiqueta CCM (8) + extraNonce (4)

// X25519 (RFC 7748). false se o resultado for zero (ponto fraco).
bool x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
// Chave privada "presa" (clamp) como o Curve25519::dh1 do firmware.
void clampPrivate(uint8_t priv[32]);
// Pública a partir da privada; false se a privada não servir.
bool publicFromPrivate(const uint8_t priv[32], uint8_t pub[32]);
// Par novo a partir de 32 bytes aleatórios (ficam em priv, já presos).
bool generate(uint8_t priv[32], uint8_t pub[32], const uint8_t random[32]);
// Uma chave com todos os bytes iguais (ex.: zeros) não é uma chave.
bool looksValid(const uint8_t key[32]);

// Chave partilhada = SHA-256 do segredo X25519.
bool sharedKey(const uint8_t ourPriv[32], const uint8_t theirPub[32], uint8_t key[32]);

// in (n bytes) → out (n + OVERHEAD bytes). out pode ser igual a in.
bool encrypt(const uint8_t key[32], uint32_t from, uint32_t packetId, uint32_t extraNonce, const uint8_t* in,
             size_t n, uint8_t* out);
// in (n bytes, com os 12 do fim) → out (n - OVERHEAD bytes); false se a etiqueta falhar.
bool decrypt(const uint8_t key[32], uint32_t from, uint32_t packetId, const uint8_t* in, size_t n, uint8_t* out);

}  // namespace pki
