// Preferences/NVS simulados para mc_config_tests: chaves em memória e um limite
// de entradas como o NVS real (blob = 1 + ⌈len/32⌉; a cópia nova escreve-se
// antes de apagar a antiga, por isso precisa de lugar para as duas).
#pragma once
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>

struct FakeNvs {
  std::map<std::string, std::map<std::string, std::vector<uint8_t>>> ns;
  size_t cap = 100000;
  static size_t entries(size_t len) { return 1 + (len + 31) / 32; }
  size_t used() const {
    size_t u = 0;
    for (auto& n : ns)
      for (auto& k : n.second) u += entries(k.second.size());
    return u;
  }
};
inline FakeNvs& fakeNvs() {
  static FakeNvs f;
  return f;
}

class Preferences {
  std::string ns_;
  bool rw_ = false;
  std::map<std::string, std::vector<uint8_t>>& m() { return fakeNvs().ns[ns_]; }
  size_t put(const char* k, const void* b, size_t n) {
    if (!rw_) return 0;
    if (fakeNvs().used() + FakeNvs::entries(n) > fakeNvs().cap) return 0;
    m()[k] = std::vector<uint8_t>((const uint8_t*)b, (const uint8_t*)b + n);
    return n;
  }

 public:
  bool begin(const char* ns, bool ro) {
    ns_ = ns;
    rw_ = !ro;
    return true;
  }
  void end() {}
  bool isKey(const char* k) { return m().count(k) > 0; }
  bool remove(const char* k) { return rw_ && m().erase(k) > 0; }
  size_t getBytesLength(const char* k) { return isKey(k) ? m()[k].size() : 0; }
  size_t getBytes(const char* k, void* b, size_t n) {
    if (!isKey(k)) return 0;
    auto& v = m()[k];
    size_t c = v.size() < n ? v.size() : n;
    memcpy(b, v.data(), c);
    return c;
  }
  size_t putBytes(const char* k, const void* b, size_t n) { return put(k, b, n); }
  uint16_t getUShort(const char* k, uint16_t d) {
    uint16_t v;
    return getBytes(k, &v, 2) == 2 ? v : d;
  }
  size_t putUShort(const char* k, uint16_t v) { return put(k, &v, 2); }
  uint8_t getUChar(const char* k, uint8_t d) {
    uint8_t v;
    return getBytes(k, &v, 1) == 1 ? v : d;
  }
  size_t putUChar(const char* k, uint8_t v) { return put(k, &v, 1); }
  bool getBool(const char* k, bool d) { return getUChar(k, d) != 0; }
  size_t putBool(const char* k, bool v) { return putUChar(k, v); }
};

struct FakeSerial {
  int printf(const char* f, ...) { return 0; }
};
static FakeSerial Serial;
