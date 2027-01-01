#pragma once
#include "Preferences.h"
typedef int esp_err_t;
#define ESP_OK 0
struct nvs_stats_t { size_t used_entries, free_entries, total_entries, namespace_count; };
inline esp_err_t nvs_get_stats(const char*, nvs_stats_t* s) {
  s->used_entries = fakeNvs().used();
  s->total_entries = fakeNvs().cap + 126;  // com a página de reserva, como o verdadeiro
  s->free_entries = s->total_entries - s->used_entries;
  s->namespace_count = fakeNvs().ns.size();
  return ESP_OK;
}
