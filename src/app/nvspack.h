// nvspack.h — guardar uma estrutura grande na NVS ocupando pouco.
//
// A NVS (20 KB) é comum a todas as apps, ao Launcher e aos emparelhamentos
// Bluetooth, e uma página fica sempre de reserva. As definições do M-Powered são
// quase só zeros (textos vazios) e ocupavam 120 das 504 entradas úteis; para as
// mudar era preciso ter outras 120 livres. Aqui cada sequência de zeros passa a
// dois bytes. "cfgz" = compacto, "cfg" = o formato antigo, inteiro.
#pragma once
#include <Preferences.h>
#include <stdint.h>
#include <stdlib.h>

namespace nvspack {

inline size_t pack(const uint8_t* in, size_t n, uint8_t* out) {  // out: até 2n
  size_t o = 0;
  for (size_t i = 0; i < n;) {
    out[o++] = in[i];
    if (in[i++]) continue;
    uint8_t run = 1;
    while (i < n && !in[i] && run < 255) i++, run++;
    out[o++] = run;
  }
  return o;
}
inline size_t unpack(const uint8_t* in, size_t n, uint8_t* out, size_t cap) {  // 0 = inválido
  size_t o = 0;
  for (size_t i = 0; i < n;) {
    const uint8_t b = in[i++];
    size_t run = 1;
    if (!b) {
      if (i >= n || !in[i]) return 0;
      run = in[i++];
    }
    if (o + run > cap) return 0;
    while (run--) out[o++] = b;
  }
  return o;
}

// O blob tal como estava em memória, do formato compacto ou do antigo; 0 = não há.
inline size_t read(Preferences& p, uint8_t* out, size_t cap) {
  if (const size_t z = p.isKey("cfgz") ? p.getBytesLength("cfgz") : 0) {
    uint8_t* t = (uint8_t*)malloc(z);
    size_t n = 0;
    if (t && p.getBytes("cfgz", t, z) == z) n = unpack(t, z, out, cap);
    free(t);
    if (n) return n;
  }
  const size_t n = p.isKey("cfg") ? p.getBytesLength("cfg") : 0;
  return n && n <= cap && p.getBytes("cfg", out, n) == n ? n : 0;
}

inline bool write(Preferences& p, const uint8_t* in, size_t n) {
  uint8_t* t = (uint8_t*)malloc(n * 2);
  if (!t) return false;
  const size_t z = pack(in, n, t);
  bool ok = p.putBytes("cfgz", t, z) == z;
  if (!ok) {
    // Sem lugar para a cópia nova ao lado da antiga: sai a antiga. Se mesmo
    // assim não couber, volta a pôr-se a que lá estava.
    const char* old = p.isKey("cfg") ? "cfg" : "cfgz";
    const size_t m = p.isKey(old) ? p.getBytesLength(old) : 0;
    uint8_t* keep = m ? (uint8_t*)malloc(m) : nullptr;
    if (keep && p.getBytes(old, keep, m) == m) {
      p.remove(old);
      ok = p.putBytes("cfgz", t, z) == z;
      if (!ok) p.putBytes(old, keep, m);
    }
    free(keep);
  }
  free(t);
  if (ok && p.isKey("cfg")) p.remove("cfg");
  return ok;
}

// Passa as definições de outra app para o formato compacto, sem as interpretar.
inline void shrink(const char* ns) {
  Preferences p;
  if (!p.begin(ns, false)) return;
  const size_t n = p.isKey("cfg") && !p.isKey("cfgz") ? p.getBytesLength("cfg") : 0;
  uint8_t* t = n ? (uint8_t*)malloc(n) : nullptr;
  if (t && p.getBytes("cfg", t, n) == n) write(p, t, n);
  free(t);
  p.end();
}

}  // namespace nvspack
