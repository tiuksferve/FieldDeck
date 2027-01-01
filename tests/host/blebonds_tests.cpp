// hw/blebonds com a NVS simulada: cada app fica com os seus emparelhamentos.
#include <stdio.h>
#include <string>
#include "hw/blebonds.h"
#include "hw/blerpa.h"
#include <mbedtls/aes.h>

static int aesLe(const uint8_t* k, const uint8_t* in, uint8_t* out) {  // como ble_sm_alg_encrypt
  uint8_t kb[16], ib[16], ob[16];
  for (int i = 0; i < 16; i++) kb[i] = k[15 - i], ib[i] = in[15 - i];
  mbedtls_aes_context c;
  mbedtls_aes_init(&c);
  mbedtls_aes_setkey_enc(&c, kb, 128);
  const int rc = mbedtls_aes_crypt_ecb(&c, MBEDTLS_AES_ENCRYPT, ib, ob);
  mbedtls_aes_free(&c);
  for (int i = 0; i < 16; i++) out[i] = ob[15 - i];
  return rc;
}

static int g_ok = 0, g_bad = 0;
#define CHECK(c, w) do { if (c) g_ok++; else { g_bad++; printf("FALHOU: %s (linha %d)\n", w, __LINE__); } } while (0)

static void pair(const char* key) {  // o que o NimBLE grava ao emparelhar o telemóvel
  Preferences p;
  p.begin("nimble_bond", false);
  p.putBytes("our_sec_1", key, strlen(key));
  p.putBytes("peer_sec_1", key, strlen(key));
}
static std::string live(const char* k = "our_sec_1") {
  Preferences p;
  p.begin("nimble_bond", true);
  char b[160] = "";
  const size_t n = p.getBytes(k, b, sizeof(b));
  return std::string(b, n);
}

int main() {
  {  // exemplo da norma Bluetooth (Vol 3, Parte H, D.7)
    const uint8_t irk[16] = {0x9b, 0x7d, 0x39, 0x0a, 0xa6, 0x10, 0x10, 0x34, 0x05, 0xad, 0xc8, 0x57, 0xa3, 0x34, 0x02, 0xec};
    uint8_t a[6] = {0xaa, 0xfb, 0x0d, 0x94, 0x81, 0x70};
    CHECK(blerpa::isRpa(1, a) && !blerpa::isRpa(0, a), "endereço temporário");
    CHECK(blerpa::matches(a, irk, aesLe), "reconhece o telemóvel");
    a[0] ^= 1;
    CHECK(!blerpa::matches(a, irk, aesLe), "outro telemóvel não");
  }
  // Firmware anterior: o que está guardado continua a servir.
  pair("antiga");
  CHECK(blebonds::select(1) && live() == "antiga", "atualizar não perde o emparelhamento");
  CHECK(blebonds::borrowed(1), "chave antiga: pode ser da outra app");
  CHECK(blebonds::select(2) && live() == "antiga" && blebonds::borrowed(2), "e a MeshCore também a tem");
  CHECK(blebonds::select(1) && live() == "antiga", "de volta");
  pair("powered");
  CHECK(!blebonds::borrowed(1), "emparelhar de novo cria uma chave própria");
  CHECK(blebonds::select(1) && live() == "powered", "reiniciar a mesma app não mexe");
  CHECK(blebonds::saved() == 1, "um telemóvel gravado");
  // O mesmo telemóvel emparelha também com a app MeshCore.
  CHECK(blebonds::select(2), "passar para a MeshCore");
  pair("meshcore");
  { Preferences p; p.begin("nimble_bond", false); p.putBytes("cccd_sec_8", "c", 1); }
  CHECK(blebonds::select(1) && live() == "powered" && live("peer_sec_1") == "powered", "M-Powered recupera a chave dele");
  CHECK(live("cccd_sec_8").empty(), "sem restos da outra app");
  CHECK(blebonds::select(2) && live() == "meshcore" && live("cccd_sec_8") == "c", "MeshCore recupera a dela");
  CHECK(!blebonds::borrowed(2), "chaves diferentes");
  {  // app que nunca guardou nada: não herda a chave da outra
    const auto keep = fakeNvs();
    { Preferences p; p.begin("fd-bond", false); p.remove("has1"); }
    CHECK(blebonds::select(1) && live().empty() && blebonds::saved() == 0, "sem conjunto próprio começa vazia");
    fakeNvs() = keep;
  }
  // Esquecer numa app não mexe na outra.
  { Preferences p; p.begin("nimble_bond", false); blebonds::eachKey([&](const char* k) { p.remove(k); }); }
  CHECK(blebonds::select(1) && live() == "powered", "esquecer na MeshCore não afeta o M-Powered");
  CHECK(blebonds::select(2) && live().empty(), "e continua esquecido na MeshCore");
  // NVS cheia: não troca, mas também não perde o que está em uso.
  blebonds::select(1);
  fakeNvs().ns["fd-bond-1"].clear();
  fakeNvs().cap = fakeNvs().used();
  CHECK(!blebonds::select(2) && live() == "powered", "NVS cheia: fica tudo como estava");
  printf("blebonds: %d passaram, %d falharam\n", g_ok, g_bad);
  return g_bad != 0;
}
