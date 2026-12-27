#include "mc/mc_config.h"

#include <string.h>

#include <Utils.h>

#include "app/appinfo.h"

namespace mc {

static const RadioPreset PRESETS[] = {
    {"Portugal 868", 869.618f, 62.5f, 7, 6},
    {"EU/UK Narrow", 869.618f, 62.5f, 8, 8},
    {"EU/UK Wide", 869.525f, 250.0f, 11, 5},
    {"USA/Canada", 910.525f, 62.5f, 7, 5},
    {"Australia Narrow", 916.575f, 62.5f, 7, 7},
    {"New Zealand Narrow", 917.375f, 62.5f, 7, 5},
};
const RadioPreset* presetAt(int i) {
  return i >= 0 && i < int(sizeof(PRESETS) / sizeof(PRESETS[0])) ? &PRESETS[i] : nullptr;
}
int presetCount() { return int(sizeof(PRESETS) / sizeof(PRESETS[0])); }

static Config g_cfg;
Config& config() { return g_cfg; }

uint8_t pathHashSize() {
  const uint8_t s = g_cfg.pathHashSize;
  return s >= 1 && s <= 3 ? s : 1;
}

void defaults(Config& c) {
  c = Config();
  // Canal público do MeshCore: chave conhecida de todos.
  c.channel[0].enabled = true;
  strcpy(c.channel[0].name, "Public");
  base64Decode("izOH6cXN6mrJ5e26oRXNcg==", c.channel[0].secret, 16);
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t base64Decode(const char* in, uint8_t* out, size_t cap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t n = 0;
  for (; *in && *in != '='; in++) {
    const char* p = strchr(B64, *in == '-' ? '+' : *in == '_' ? '/' : *in);
    if (!p || !*in) continue;  // espaços, quebras de linha
    acc = (acc << 6) | uint32_t(p - B64);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (n >= cap) return 0;
      out[n++] = uint8_t(acc >> bits);
    }
  }
  return n;
}

size_t base64Encode(const uint8_t* in, size_t len, char* out, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = uint32_t(in[i]) << 16;
    if (i + 1 < len) v |= uint32_t(in[i + 1]) << 8;
    if (i + 2 < len) v |= in[i + 2];
    if (o + 5 > cap) break;
    out[o++] = B64[(v >> 18) & 63];
    out[o++] = B64[(v >> 12) & 63];
    out[o++] = i + 1 < len ? B64[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < len ? B64[v & 63] : '=';
  }
  if (o < cap) out[o] = 0;
  return o;
}

void hashtagKey(const char* name, uint8_t out[16]) {
  mesh::Utils::sha256(out, 16, (const uint8_t*)name, int(strlen(name)));
}

}  // namespace mc

#ifdef ARDUINO
#include <Preferences.h>
#include <stddef.h>

bool mc::load() {
  defaults(g_cfg);
  Preferences p;
  if (!p.begin(MD_MC_NVS_NS, true)) return false;
  bool ok = false;
  const uint16_t ver = p.getUShort("ver", 0);
  const size_t len = p.getBytesLength("cfg");
  if (ver == CONFIG_VERSION && len == sizeof(Config)) {
    Config tmp;
    ok = p.getBytes("cfg", &tmp, sizeof(Config)) == sizeof(Config) && tmp.version == CONFIG_VERSION;
    if (ok) g_cfg = tmp;
  } else if ((ver == 1 && len <= offsetof(Config, theme)) || (ver == 2 && len <= sizeof(Config))) {
    // versão anterior: os campos novos estão no fim e ficam com o valor por defeito
    // (na 2, o hash de rota ocupa o que era enchimento: repõe-se à mão)
    Config tmp = g_cfg;
    ok = p.getBytes("cfg", &tmp, len) == len && tmp.version == ver;
    if (ok) {
      tmp.version = CONFIG_VERSION;
      tmp.pathHashSize = Config().pathHashSize;
      if (ver == 1) tmp.theme = Config().theme, tmp.compass = Config().compass;
      g_cfg = tmp;
    }
  }
  p.end();
  return ok;
}

bool mc::save() {
  Preferences p;
  if (!p.begin(MD_MC_NVS_NS, false)) return false;
  p.putUShort("ver", CONFIG_VERSION);
  bool ok = p.putBytes("cfg", &g_cfg, sizeof(Config)) == sizeof(Config);
  p.end();
  return ok;
}

bool mc::loadIdentity(uint8_t* buf, size_t cap, size_t& len) {
  Preferences p;
  if (!p.begin(MD_MC_NVS_NS, true)) return false;
  len = p.getBytesLength("id");
  bool ok = len > 0 && len <= cap && p.getBytes("id", buf, len) == len;
  p.end();
  return ok;
}

bool mc::saveIdentity(const uint8_t* buf, size_t len) {
  Preferences p;
  if (!p.begin(MD_MC_NVS_NS, false)) return false;
  bool ok = p.putBytes("id", buf, len) == len;
  p.end();
  return ok;
}
#else
// No Linux (simulador e testes) as definições vivem só em memória.
bool mc::load() { defaults(g_cfg); return false; }
bool mc::save() { return true; }
bool mc::loadIdentity(uint8_t*, size_t, size_t& len) { len = 0; return false; }
bool mc::saveIdentity(const uint8_t*, size_t) { return true; }
#endif
