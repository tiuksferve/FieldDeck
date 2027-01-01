// nvsroom.h — quanto lugar resta na NVS (20 KB, comum a todas as apps) e o que lá
// ficou do tempo em que o projeto se chamava MeshDeck.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#if __has_include(<nvs.h>)
#include <nvs.h>
#define MD_HAVE_NVS
#endif

namespace nvsroom {

constexpr uint32_t PAGE = 126;  // uma página fica sempre de reserva: não conta como livre

#ifdef MD_HAVE_NVS
// Nomes usados antes do FieldDeck. Nenhuma app de hoje os lê.
constexpr const char* OLD[] = {"meshdeck", "md-meshtastic", "md-meshcore", "md-mapper", "md-radio"};

inline void usable(uint32_t& freeN, uint32_t& total) {
  nvs_stats_t st;
  freeN = total = 0;
  if (nvs_get_stats(nullptr, &st) != ESP_OK || st.total_entries <= PAGE) return;
  total = uint32_t(st.total_entries) - PAGE;
  const uint32_t f = uint32_t(st.total_entries - st.used_entries);
  freeN = f > PAGE ? f - PAGE : 0;
}
inline uint32_t entriesOf(const char* ns) {
  nvs_handle_t h;
  size_t n = 0;
  if (nvs_open(ns, NVS_READONLY, &h) != ESP_OK) return 0;
  if (nvs_get_used_entry_count(h, &n) != ESP_OK) n = 0;
  nvs_close(h);
  return uint32_t(n);
}
inline uint32_t oldEntries() {
  uint32_t n = 0;
  for (const char* ns : OLD) n += entriesOf(ns);
  return n;
}
inline bool clearOld() {  // só a pedido: pode lá estar uma identidade antiga
  bool ok = true;
  for (const char* ns : OLD) {
    nvs_handle_t h;
    if (!entriesOf(ns)) continue;
    if (nvs_open(ns, NVS_READWRITE, &h) != ESP_OK) { ok = false; continue; }
    if (nvs_erase_all(h) != ESP_OK || nvs_commit(h) != ESP_OK) ok = false;
    nvs_close(h);
  }
  return ok;
}
#else  // simulador
inline uint32_t& simOld() { static uint32_t n = 115; return n; }
inline void usable(uint32_t& freeN, uint32_t& total) { freeN = 292, total = 504; }
inline uint32_t oldEntries() { return simOld(); }
inline bool clearOld() { simOld() = 0; return true; }
#endif

// Cada namespace e o que ocupa (fn(nome, entradas)), para o registo.
template <typename F>
void each(F fn) {
#if defined(MD_HAVE_NVS) && defined(ARDUINO)
  char seen[32][16];
  int n = 0;
  for (nvs_iterator_t it = nvs_entry_find("nvs", nullptr, NVS_TYPE_ANY); it; it = nvs_entry_next(it)) {
    nvs_entry_info_t e;
    nvs_entry_info(it, &e);
    bool dup = false;
    for (int i = 0; i < n && !dup; i++) dup = !strcmp(seen[i], e.namespace_name);
    if (!dup && n < 32) snprintf(seen[n++], 16, "%s", e.namespace_name);
  }
  for (int i = 0; i < n; i++) fn(seen[i], entriesOf(seen[i]));
#else
  (void)fn;
#endif
}
}  // namespace nvsroom
