// blebonds.h — um conjunto de emparelhamentos Bluetooth por app.
//
// O NimBLE guarda as chaves no espaço "nimble_bond" da NVS, indexadas só pelo
// telemóvel. O M-Powered e o MeshCore aparecem ao telemóvel como aparelhos
// diferentes, mas aqui partilhavam esse espaço: emparelhar numa app apagava a
// chave da outra, e o telemóvel ficava com uma chave que o T-Deck já não tinha.
// Antes de arrancar o Bluetooth, guarda-se o conjunto da app anterior e repõe-se
// o desta.
#pragma once
#include <Preferences.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace blebonds {

constexpr const char* LIVE = "nimble_bond";
constexpr const char* OWNER_NS = "fd-bond";
constexpr size_t MAX_BLOB = 160;  // ble_store_value_sec anda pelos 90 bytes

// Nomes de ble_store_nvs.c (3 emparelhamentos, 8 subscrições).
template <typename F>
void eachKey(F fn) {
  char k[24];
  for (int i = 1; i <= 3; i++) { snprintf(k, sizeof(k), "our_sec_%d", i); fn(k); }
  for (int i = 1; i <= 3; i++) { snprintf(k, sizeof(k), "peer_sec_%d", i); fn(k); }
  for (int i = 1; i <= 8; i++) { snprintf(k, sizeof(k), "cccd_sec_%d", i); fn(k); }
}

inline bool copyAll(const char* from, const char* to) {
  Preferences a, b;
  if (!b.begin(to, false)) return false;
  const bool have = a.begin(from, true);  // false = ainda não existe: fica vazio
  bool ok = true;
  eachKey([&](const char* k) {
    uint8_t buf[MAX_BLOB];
    const size_t n = have ? a.getBytesLength(k) : 0;
    if (n && n <= sizeof(buf) && a.getBytes(k, buf, n) == n) ok = b.putBytes(k, buf, n) == n && ok;
    else if (b.isKey(k)) b.remove(k);
  });
  if (have) a.end();
  b.end();
  return ok;
}

// Quantos telemóveis estão mesmo gravados (o NimBLE pode tê-los só em memória).
inline int saved() {
  Preferences p;
  if (!p.begin(LIVE, true)) return 0;
  int n = 0;
  for (int i = 1; i <= 3; i++) {
    char k[16];
    snprintf(k, sizeof(k), "peer_sec_%d", i);
    n += p.isKey(k);
  }
  p.end();
  return n;
}

inline void clearLive() {
  Preferences p;
  if (!p.begin(LIVE, false)) return;
  eachKey([&](const char* k) { if (p.isKey(k)) p.remove(k); });
  p.end();
}

// Há chaves iguais nos conjuntos das duas apps? Cada emparelhamento cria uma
// chave nova, por isso uma delas foi só copiada e não serve numa das apps.
inline bool borrowed(uint8_t app) {
  Preferences a, b;
  if (!a.begin(LIVE, true)) return false;
  bool same = false;
  if (b.begin(app == 1 ? "fd-bond-2" : "fd-bond-1", true)) {
    for (int i = 1; i <= 3; i++)
      for (int j = 1; j <= 3; j++) {
        char ka[16], kb[16];
        snprintf(ka, sizeof(ka), "our_sec_%d", i);
        snprintf(kb, sizeof(kb), "our_sec_%d", j);
        uint8_t x[MAX_BLOB], y[MAX_BLOB];
        const size_t n = a.isKey(ka) ? a.getBytesLength(ka) : 0, m = b.isKey(kb) ? b.getBytesLength(kb) : 0;
        if (n && n == m && n <= MAX_BLOB && a.getBytes(ka, x, n) == n && b.getBytes(kb, y, n) == n && !memcmp(x, y, n)) same = true;
      }
    b.end();
  }
  a.end();
  return same;
}

// app: 1 = M-Powered, 2 = MeshCore. Chamar antes de NimBLEDevice::init().
inline bool select(uint8_t app) {
  Preferences p;
  if (!p.begin(OWNER_NS, false)) return false;
  const uint8_t owner = p.getUChar("own", 0);
  const bool saved = p.getBool(app == 1 ? "has1" : "has2", false);
  bool ok = true;
  if (owner && owner != app) {
    ok = copyAll(LIVE, owner == 1 ? "fd-bond-1" : "fd-bond-2");
    if (ok) {
      p.putBool(owner == 1 ? "has1" : "has2", true);
      p.putUChar("own", app);
      // Sem conjunto guardado, começa vazio: as chaves que lá estão são da outra
      // app, e com a chave errada o telemóvel nunca consegue ligar.
      if (saved) ok = copyAll(app == 1 ? "fd-bond-1" : "fd-bond-2", LIVE);
      else clearLive();
    }
  } else if (!owner) {
    // Firmware anterior: não se sabe de que app são as chaves. Ficam para as
    // duas; a que não as conseguir usar esquece-as (ver borrowed).
    ok = copyAll(LIVE, app == 1 ? "fd-bond-2" : "fd-bond-1");
    if (ok) {
      p.putBool(app == 1 ? "has2" : "has1", true);
      p.putUChar("own", app);
    }
  }
  p.end();
  return ok;
}

}  // namespace blebonds
