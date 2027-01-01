#include "mc/mc_config.h"

#include <stdio.h>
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

void regionKey(const char* name, uint8_t out[16]) {
  memset(out, 0, 16);
  if (*name == '#') name++;
  if (!*name) return;
  char tmp[34];
  snprintf(tmp, sizeof(tmp), "#%s", name);
  hashtagKey(tmp, out);  // a mesma regra dos canais #hashtag
}

void setRegion(Config& c, const char* name) {
  if (*name == '#') name++;
  snprintf(c.scopeName, sizeof(c.scopeName), "%s", name);
  regionKey(c.scopeName, c.scopeKey);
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

#if defined(ARDUINO) || defined(MC_NVS_TEST)  // MC_NVS_TEST: tests/host com um NVS simulado
#include <Preferences.h>
#include <stddef.h>

// Lugar para um canal vindo de uma versão com outro número de lugares: o mesmo
// se couber e estiver livre, senão o primeiro livre (-1 = não há).
static int slotFor(const mc::Config& c, int want) {
  if (want >= 0 && want < mc::CHANNELS && !c.channel[want].enabled) return want;
  for (int i = 0; i < mc::CHANNELS; i++)
    if (!c.channel[i].enabled) return i;
  return -1;
}

// Versões antigas (8 ou 20 lugares) → atual: os mesmos campos; os canais em uso
// ficam no seu lugar se couberem, os outros vão para os lugares livres.
template <int N>
static void migrate(const mc::ConfigT<N>& o, mc::Config& c) {
  c.version = mc::CONFIG_VERSION;
  memcpy(c.name, o.name, sizeof(c.name));
  c.preset = o.preset;
  c.freqMHz = o.freqMHz;
  c.bwKHz = o.bwKHz;
  c.sf = o.sf;
  c.cr = o.cr;
  c.txPower = o.txPower;
  c.boostedGain = o.boostedGain;
  c.gpsEnabled = o.gpsEnabled;
  c.shareLocation = o.shareLocation;
  c.advertHours = o.advertHours;
  c.autoAdd = o.autoAdd;
  c.lang = o.lang;
  c.tzMin = o.tzMin;
  c.euDst = o.euDst;
  c.brightness = o.brightness;
  c.screenOffS = o.screenOffS;
  c.sdLog = o.sdLog;
  for (int i = 0; i < mc::CHANNELS; i++) c.channel[i] = mc::ChannelCfg();
  for (int pass = 0; pass < 2; pass++)  // primeiro os que cabem no mesmo lugar
    for (int i = 0; i < N; i++) {
      if (!o.channel[i].enabled || (pass == 0) != (i < mc::CHANNELS)) continue;
      const int s = slotFor(c, i);
      if (s >= 0) c.channel[s] = o.channel[i];
    }
  c.theme = o.theme;
  c.compass = o.compass;
  c.pathHashSize = o.pathHashSize;
  memcpy(c.scopeName, o.scopeName, sizeof(c.scopeName));
  memcpy(c.scopeKey, o.scopeKey, sizeof(c.scopeKey));
}

bool mc::load() {
  defaults(g_cfg);
  Preferences p;
  if (!p.begin(MD_MC_NVS_NS, true)) return false;
  bool ok = false;
  const uint16_t ver = p.getUShort("ver", 0);
  const size_t len = p.getBytesLength("cfg");
  if (ver == 6 || ver == CONFIG_VERSION) {
    // Sem os canais: o início da estrutura e o fim (do tema em diante). A 6 tinha
    // 20 lugares e a 7 tem 8, mas o início e o fim são iguais.
    constexpr size_t HEAD = offsetof(Config, channel), TAIL = offsetof(Config, theme);
    static_assert(offsetof(ConfigV5, channel) == HEAD, "início igual");
    static_assert(sizeof(ConfigV5) - offsetof(ConfigV5, theme) == sizeof(Config) - TAIL, "fim igual");
    uint8_t h[HEAD + sizeof(Config) - TAIL];
    Config* tmp = new Config();
    ok = p.getBytesLength("cfgh") == sizeof(h) && p.getBytes("cfgh", h, sizeof(h)) == sizeof(h);
    if (ok) {
      memcpy(tmp, h, HEAD);
      memcpy((uint8_t*)tmp + TAIL, h + HEAD, sizeof(Config) - TAIL);
      ok = tmp->version == ver;
      tmp->version = CONFIG_VERSION;
      for (int i = 0; i < CHANNELS; i++) tmp->channel[i] = ChannelCfg();
    }
    // Canais: [lugar][ChannelCfg] por cada canal em uso (lugar < 20).
    constexpr size_t REC = 1 + sizeof(ChannelCfg);
    const size_t clen = p.getBytesLength("cfgc");
    if (ok && clen % REC == 0 && clen <= REC * 20) {
      static uint8_t c[REC * 20];
      if (clen) ok = p.getBytes("cfgc", c, clen) == clen;
      for (int pass = 0; ok && pass < 2; pass++)  // primeiro os que cabem no mesmo lugar
        for (size_t i = 0; i < clen / REC; i++) {
          const int slot = c[i * REC];
          if ((pass == 0) != (slot < CHANNELS)) continue;
          const int s = slotFor(*tmp, slot);
          if (s >= 0) memcpy(&tmp->channel[s], &c[i * REC + 1], sizeof(ChannelCfg));
        }
    } else {
      ok = false;
    }
    if (ok) g_cfg = *tmp;
    delete tmp;
  } else if (ver == 5 && len == sizeof(ConfigV5)) {  // 20 lugares numa só chave
    ConfigV5* o = new ConfigV5();
    ok = p.getBytes("cfg", o, len) == len && o->version == 5;
    if (ok) migrate(*o, g_cfg);
    delete o;
  } else if ((ver == 1 && len <= offsetof(ConfigV4, theme)) || (ver >= 2 && ver <= 4 && len <= sizeof(ConfigV4))) {
    // versão anterior (8 canais): os campos novos estavam no fim e ficam com o
    // valor por defeito (podem ocupar o que era enchimento: repõem-se à mão)
    ConfigV4* o = new ConfigV4();
    ok = p.getBytes("cfg", o, len) == len && o->version == ver;
    if (ok) {
      const ConfigV4 d;
      if (ver < 2) o->theme = d.theme, o->compass = d.compass;
      if (ver < 3) o->pathHashSize = d.pathHashSize;
      if (ver < 4) {
        memcpy(o->scopeName, d.scopeName, sizeof(o->scopeName));
        memcpy(o->scopeKey, d.scopeKey, sizeof(o->scopeKey));
      }
      migrate(*o, g_cfg);
    }
    delete o;
  }
  p.end();
  if (ok && ver != CONFIG_VERSION) save();  // converte já para o formato novo (e liberta o antigo)
  return ok;
}

static bool g_saveOk = true;
bool mc::lastSaveOk() { return g_saveOk; }

// Grava uma chave; com o NVS quase cheio (o NVS escreve a cópia nova antes de
// apagar a antiga e pode não haver lugar para as duas) apaga a antiga e tenta
// outra vez: as definições estão na memória e voltam a gravar-se à próxima.
// Só se apaga a antiga se isso chegar para a nova: senão perdia-se a única cópia.
static size_t nvsEntries(size_t len) { return 2 + (len + 31) / 32; }  // índice + dados (por excesso)
static bool roomIfRemoved(Preferences& p, const char* old, size_t newLen) {
  uint32_t used = 0, total = 0;
  mc::nvsStats(used, total);
  constexpr uint32_t RESERVE = 126;  // a página de reserva aparece como livre mas não se usa
  const size_t freed = p.isKey(old) ? nvsEntries(p.getBytesLength(old)) : 0;
  return total > used && total - used + freed >= RESERVE + nvsEntries(newLen) + 1;
}
static bool putBlob(Preferences& p, const char* key, const void* buf, size_t len) {
  if (!len) return p.isKey(key) ? p.remove(key) : true;
  if (p.putBytes(key, buf, len) == len) return true;
  if (!p.isKey(key) || !roomIfRemoved(p, key, len)) return false;
  p.remove(key);
  return p.putBytes(key, buf, len) == len;
}

bool mc::save() {
  Preferences p;
  if (!p.begin(MD_MC_NVS_NS, false)) return g_saveOk = false;
  constexpr size_t HEAD = offsetof(Config, channel), TAIL = offsetof(Config, theme);
  uint8_t h[HEAD + sizeof(Config) - TAIL];
  memcpy(h, &g_cfg, HEAD);
  memcpy(h + HEAD, (const uint8_t*)&g_cfg + TAIL, sizeof(Config) - TAIL);
  constexpr size_t REC = 1 + sizeof(ChannelCfg);
  static uint8_t c[REC * CHANNELS];
  size_t clen = 0;
  for (int i = 0; i < CHANNELS; i++) {
    if (!g_cfg.channel[i].enabled) continue;  // lugares vazios não se gravam
    c[clen] = uint8_t(i);
    memcpy(&c[clen + 1], &g_cfg.channel[i], sizeof(ChannelCfg));
    clen += REC;
  }
  bool ok = putBlob(p, "cfgh", h, sizeof(h)) && putBlob(p, "cfgc", c, clen);
  if (!ok && p.isKey("cfg") && roomIfRemoved(p, "cfg", sizeof(h) + clen)) {
    // sem espaço: sai primeiro o formato antigo (até à versão 5, numa só chave)
    p.remove("cfg");
    ok = putBlob(p, "cfgh", h, sizeof(h)) && putBlob(p, "cfgc", c, clen);
  }
  if (ok) ok = p.putUShort("ver", CONFIG_VERSION) == sizeof(uint16_t);
  if (ok && p.isKey("cfg")) p.remove("cfg");  // já não é preciso: liberta o espaço
  p.end();
  if (!ok) {
    uint32_t u, t;
    nvsStats(u, t);
    Serial.printf("NVS: erro ao guardar as definições (%u de %u entradas usadas)\n", unsigned(u), unsigned(t));
  }
  return g_saveOk = ok;
}

#include <nvs.h>
void mc::nvsStats(uint32_t& used, uint32_t& total) {
  nvs_stats_t st;
  if (nvs_get_stats(nullptr, &st) == ESP_OK) {
    used = uint32_t(st.used_entries);
    total = uint32_t(st.total_entries);
  } else {
    used = total = 0;
  }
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
bool mc::lastSaveOk() { return true; }
void mc::nvsStats(uint32_t& used, uint32_t& total) { used = 212, total = 630; }  // simulador
bool mc::loadIdentity(uint8_t*, size_t, size_t& len) { len = 0; return false; }
bool mc::saveIdentity(const uint8_t*, size_t) { return true; }
#endif
