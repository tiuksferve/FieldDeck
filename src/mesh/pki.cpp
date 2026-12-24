#include "mesh/pki.h"

#include <string.h>

#include "mbedtls/ccm.h"
#include "mbedtls/sha256.h"

extern "C" {
#include "fe.h"  // lib/ed25519: aritmética no corpo 2^255-19 (ref10)
}

namespace pki {

void clampPrivate(uint8_t k[32]) {
  k[0] &= 0xF8;
  k[31] = uint8_t((k[31] & 0x7F) | 0x40);
}

// Escada de Montgomery, a mesma do ed25519_key_exchange mas com o u dado.
bool x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]) {
  uint8_t e[32];
  memcpy(e, scalar, 32);
  clampPrivate(e);
  fe x1, x2, z2, x3, z3, tmp0, tmp1;
  fe_frombytes(x1, point);
  fe_1(x2);
  fe_0(z2);
  fe_copy(x3, x1);
  fe_1(z3);
  unsigned swap = 0;
  for (int pos = 254; pos >= 0; --pos) {
    unsigned b = (e[pos / 8] >> (pos & 7)) & 1;
    swap ^= b;
    fe_cswap(x2, x3, swap);
    fe_cswap(z2, z3, swap);
    swap = b;
    fe_sub(tmp0, x3, z3);
    fe_sub(tmp1, x2, z2);
    fe_add(x2, x2, z2);
    fe_add(z2, x3, z3);
    fe_mul(z3, tmp0, x2);
    fe_mul(z2, z2, tmp1);
    fe_sq(tmp0, tmp1);
    fe_sq(tmp1, x2);
    fe_add(x3, z3, z2);
    fe_sub(z2, z3, z2);
    fe_mul(x2, tmp1, tmp0);
    fe_sub(tmp1, tmp1, tmp0);
    fe_sq(z2, z2);
    fe_mul121666(z3, tmp1);
    fe_sq(x3, x3);
    fe_add(tmp0, tmp0, z3);
    fe_mul(z3, x1, z2);
    fe_mul(z2, tmp1, tmp0);
  }
  fe_cswap(x2, x3, swap);
  fe_cswap(z2, z3, swap);
  fe_invert(z2, z2);
  fe_mul(x2, x2, z2);
  fe_tobytes(out, x2);
  memset(e, 0, sizeof(e));
  uint8_t acc = 0;
  for (int i = 0; i < 32; i++) acc |= out[i];
  return acc != 0;
}

bool publicFromPrivate(const uint8_t priv[32], uint8_t pub[32]) {
  static const uint8_t BASE[32] = {9};
  return x25519(pub, priv, BASE) && looksValid(pub);
}

bool generate(uint8_t priv[32], uint8_t pub[32], const uint8_t random[32]) {
  memcpy(priv, random, 32);
  clampPrivate(priv);
  return publicFromPrivate(priv, pub);
}

bool looksValid(const uint8_t key[32]) {
  for (int i = 1; i < 32; i++)
    if (key[i] != key[0]) return true;
  return false;
}

static void sha256(const uint8_t* in, size_t n, uint8_t out[32]) {
  mbedtls_sha256_context c;
  mbedtls_sha256_init(&c);
  mbedtls_sha256_starts_ret(&c, 0);
  mbedtls_sha256_update_ret(&c, in, n);
  mbedtls_sha256_finish_ret(&c, out);
  mbedtls_sha256_free(&c);
}

bool sharedKey(const uint8_t ourPriv[32], const uint8_t theirPub[32], uint8_t key[32]) {
  uint8_t secret[32];
  if (!x25519(secret, ourPriv, theirPub)) return false;
  sha256(secret, 32, key);
  memset(secret, 0, sizeof(secret));
  return true;
}

// CryptoEngine::initNonce: id (8 bytes LE, o de cima a zero), depois o
// extraNonce por cima dos bytes 4–7 e o from nos bytes 8–11.
static void makeNonce(uint8_t nonce[13], uint32_t from, uint32_t packetId, uint32_t extraNonce) {
  memset(nonce, 0, 13);
  for (int i = 0; i < 4; i++) {
    nonce[i] = uint8_t(packetId >> (8 * i));
    nonce[4 + i] = uint8_t(extraNonce >> (8 * i));
    nonce[8 + i] = uint8_t(from >> (8 * i));
  }
}

bool encrypt(const uint8_t key[32], uint32_t from, uint32_t packetId, uint32_t extraNonce, const uint8_t* in,
             size_t n, uint8_t* out) {
  uint8_t nonce[13], tag[8];
  makeNonce(nonce, from, packetId, extraNonce);
  mbedtls_ccm_context c;
  mbedtls_ccm_init(&c);
  bool ok = mbedtls_ccm_setkey(&c, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
            mbedtls_ccm_encrypt_and_tag(&c, n, nonce, sizeof(nonce), nullptr, 0, in, out, tag, sizeof(tag)) == 0;
  mbedtls_ccm_free(&c);
  if (!ok) return false;
  memcpy(out + n, tag, 8);
  for (int i = 0; i < 4; i++) out[n + 8 + i] = uint8_t(extraNonce >> (8 * i));
  return true;
}

bool decrypt(const uint8_t key[32], uint32_t from, uint32_t packetId, const uint8_t* in, size_t n, uint8_t* out) {
  if (n <= OVERHEAD) return false;
  const size_t len = n - OVERHEAD;
  const uint8_t* tag = in + len;
  const uint32_t extraNonce = uint32_t(tag[8]) | uint32_t(tag[9]) << 8 | uint32_t(tag[10]) << 16 |
                              uint32_t(tag[11]) << 24;
  uint8_t nonce[13];
  makeNonce(nonce, from, packetId, extraNonce);
  mbedtls_ccm_context c;
  mbedtls_ccm_init(&c);
  bool ok = mbedtls_ccm_setkey(&c, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
            mbedtls_ccm_auth_decrypt(&c, len, nonce, sizeof(nonce), nullptr, 0, in, out, tag, 8) == 0;
  mbedtls_ccm_free(&c);
  return ok;
}

}  // namespace pki
