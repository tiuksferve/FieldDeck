#pragma once
#include <map>
#include <string>
typedef int esp_err_t;
#define ESP_OK 0
enum { NVS_READONLY, NVS_READWRITE };
typedef std::string nvs_handle_t;
struct nvs_stats_t { size_t used_entries, free_entries, total_entries, namespace_count; };
inline std::map<std::string, size_t>& sim() { static std::map<std::string, size_t> m; return m; }
inline esp_err_t nvs_get_stats(const char*, nvs_stats_t* s) {
  s->used_entries = 0;
  for (auto& k : sim()) s->used_entries += k.second;
  s->total_entries = 630;
  s->free_entries = 630 - s->used_entries;
  return ESP_OK;
}
inline esp_err_t nvs_open(const char* ns, int mode, nvs_handle_t* h) {
  *h = ns;
  return mode == NVS_READONLY && !sim().count(ns) ? 1 : ESP_OK;
}
inline esp_err_t nvs_get_used_entry_count(const nvs_handle_t& h, size_t* n) { *n = sim()[h]; return ESP_OK; }
inline esp_err_t nvs_erase_all(const nvs_handle_t& h) { sim()[h] = 0; return ESP_OK; }
inline esp_err_t nvs_commit(const nvs_handle_t&) { return ESP_OK; }
inline void nvs_close(const nvs_handle_t&) {}
