#include "app/config.h"

#include <stddef.h>
#include <stdio.h>
#include <strings.h>

#include "mesh/meshproto.h"

static Config g_config;

Config& config::get() { return g_config; }

void config::reset() { g_config = Config(); }

int config::importChannelUrl(const char* url, char* err, size_t errCap) {
  mesh::ChannelSet set;
  if (!mesh::decodeChannelUrl(url, set)) {
    snprintf(err, errCap, "URL inv\xC3\xA1lido");
    return -1;
  }
  Config& c = g_config;
  for (int i = 0; i < MAX_CHANNELS; i++) {
    ChannelCfg& ch = c.channel[i];
    ch = ChannelCfg();
    if (i >= set.count) continue;
    const mesh::UrlChannel& u = set.ch[i];
    ch.enabled = true;
    snprintf(ch.name, sizeof(ch.name), "%s", u.name);
    memcpy(ch.psk, u.psk, u.pskLen);
    ch.pskLen = u.pskLen;
    // Sem module_settings: o primário partilha (URLs antigos), os outros não.
    ch.positionPrecision = u.hasPrecision ? u.positionPrecision : (i == 0 ? 32 : 0);
  }
  if (set.hasLora) {
    if (mesh::regionByCode(set.region)) c.region = set.region;
    if (set.usePreset && mesh::presetByCode(set.modemPreset)) c.preset = set.modemPreset;
    if (set.hopLimit >= 1 && set.hopLimit <= 7) c.hopLimit = set.hopLimit;
    c.slot = set.channelNum;
    if (set.txPower > 0) c.txPower = set.txPower > 22 ? 22 : set.txPower;
  }
  err[0] = 0;
  return set.count;
}

static bool samePsk(const ChannelCfg& c, const uint8_t* psk, uint8_t len) {
  return c.pskLen == len && memcmp(c.psk, psk, len) == 0;
}

// Lugar para um canal com este nome: o que já o tem, senão o primeiro livre (1–7).
static int slotFor(const char* name) {
  Config& c = g_config;
  for (int i = 0; i < MAX_CHANNELS; i++)
    if ((i == 0 || c.channel[i].enabled) && strcmp(c.channel[i].name, name) == 0 && name[0]) return i;
  for (int i = 1; i < MAX_CHANNELS; i++)
    if (!c.channel[i].enabled) return i;
  return -1;
}

static int putChannel(const char* name, const uint8_t* psk, uint8_t pskLen, int precision, char* err, size_t errCap) {
  const int i = slotFor(name);
  if (i < 0) {
    snprintf(err, errCap, "Sem lugar: jÃ¡ hÃ¡ 8 canais");
    return -1;
  }
  ChannelCfg& ch = g_config.channel[i];
  if (!ch.enabled || i != 0) {
    const bool existed = ch.enabled && strcmp(ch.name, name) == 0;
    if (!existed) ch = ChannelCfg();
    ch.enabled = true;
  }
  snprintf(ch.name, sizeof(ch.name), "%s", name);
  if (!samePsk(ch, psk, pskLen)) {
    memcpy(ch.psk, psk, pskLen);
    ch.pskLen = pskLen;
  }
  if (precision >= 0) ch.positionPrecision = uint8_t(precision);
  return i;
}

int config::addChannel(const char* name, const char* pskText, char* err, size_t errCap) {
  char nm[12];
  size_t n = 0;
  while (*name == ' ' || *name == '#') name++;
  for (; *name && n < sizeof(nm) - 1; name++) nm[n++] = *name;
  while (n && nm[n - 1] == ' ') n--;
  nm[n] = 0;
  if (!nm[0]) {
    snprintf(err, errCap, "Canal sem nome");
    return -1;
  }
  while (*pskText == ' ') pskText++;
  char pk[64];
  n = 0;
  for (; *pskText && *pskText != ' ' && *pskText != '\r' && *pskText != '\n' && n < sizeof(pk) - 1; pskText++)
    pk[n++] = *pskText;
  pk[n] = 0;
  uint8_t key[32];
  int len;
  if (!pk[0] || strcasecmp(pk, "default") == 0) { key[0] = 1; len = 1; }
  else if (strcasecmp(pk, "none") == 0) len = 0;
  else len = mesh::base64Decode(pk, key, sizeof(key));
  if (len < 0 || (len > 1 && len != 16 && len != 32)) {
    snprintf(err, errCap, "PSK invÃ¡lida em %s (1, 16 ou 32 bytes)", nm);
    return -1;
  }
  int i = putChannel(nm, key, uint8_t(len), -1, err, errCap);
  if (i >= 0) err[0] = 0;
  return i;
}

int config::importChannelText(const char* text, char* err, size_t errCap) {
  int total = 0;
  bool replaced = false;
  char line[1100];
  err[0] = 0;
  while (*text) {
    size_t n = 0;
    while (*text && *text != '\n') {
      if (n < sizeof(line) - 1) line[n++] = *text;
      text++;
    }
    if (*text) text++;
    while (n && (line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t')) n--;
    line[n] = 0;
    const char* l = line;
    while (*l == ' ' || *l == '\t') l++;
    if (!*l || *l == '#') continue;
    char e[64];
    const bool isUrl = strstr(l, "meshtastic.org/") || strncmp(l, "http", 4) == 0 || strchr(l, '#');
    if (isUrl) {
      const bool add = strstr(l, "add=true") != nullptr;
      if (!add && !replaced) {
        int k = importChannelUrl(l, e, sizeof(e));
        if (k < 0) { snprintf(err, errCap, "%s", e); return -1; }
        replaced = true;
        total += k;
        continue;
      }
      mesh::ChannelSet set;
      if (!mesh::decodeChannelUrl(l, set)) { snprintf(err, errCap, "URL invÃ¡lido"); return -1; }
      for (int i = 0; i < set.count; i++) {
        const mesh::UrlChannel& u = set.ch[i];
        if (putChannel(u.name, u.psk, u.pskLen, u.hasPrecision ? u.positionPrecision : 0, e, sizeof(e)) < 0) {
          snprintf(err, errCap, "%s", e);
          return total ? total : -1;
        }
        total++;
      }
      continue;
    }
    // Nome;PSK  ou  Nome,PSK
    const char* sep = strchr(l, ';');
    if (!sep) sep = strchr(l, ',');
    char name[24];
    size_t k = sep ? size_t(sep - l) : strlen(l);
    if (k >= sizeof(name)) k = sizeof(name) - 1;
    memcpy(name, l, k);
    name[k] = 0;
    if (addChannel(name, sep ? sep + 1 : "", e, sizeof(e)) < 0) {
      snprintf(err, errCap, "%s", e);
      return total ? total : -1;
    }
    total++;
  }
  if (!total && !err[0]) snprintf(err, errCap, "Nenhum canal no ficheiro");
  return total ? total : -1;
}

#ifdef ARDUINO
#include <Preferences.h>

#include "app/appinfo.h"

// Um blob só: a estrutura inteira. Se a versão ou o tamanho mudarem
// (firmware novo), volta aos valores por defeito em vez de ler lixo.
bool config::load() {
  Preferences p;
  if (!p.begin(MD_MT_NVS_NS, true)) return false;
  bool ok = false;
  const uint16_t ver = p.getUShort("ver", 0);
  const size_t len = p.getBytesLength("cfg");
  if (ver == CONFIG_VERSION && len == sizeof(Config)) {
    Config tmp;
    ok = p.getBytes("cfg", &tmp, sizeof(Config)) == sizeof(Config) && tmp.version == CONFIG_VERSION;
    if (ok) g_config = tmp;
  } else if (ver == 4 && len == offsetof(Config, ignoreMqtt)) {
    // Firmware anterior: os campos novos estão no fim e ficam com o valor por defeito.
    Config tmp;
    ok = p.getBytes("cfg", &tmp, len) == len && tmp.version == 4;
    if (ok) {
      tmp.version = CONFIG_VERSION;
      g_config = tmp;
    }
  }
  p.end();
  return ok;
}

bool config::save() {
  Preferences p;
  if (!p.begin(MD_MT_NVS_NS, false)) return false;
  p.putUShort("ver", CONFIG_VERSION);
  bool ok = p.putBytes("cfg", &g_config, sizeof(Config)) == sizeof(Config);
  p.end();
  return ok;
}
bool config::loadPrivateKey(uint8_t key[32]) {
  Preferences p;
  if (!p.begin(MD_MT_NVS_NS, true)) return false;
  bool ok = p.getBytesLength("pki") == 32 && p.getBytes("pki", key, 32) == 32;
  p.end();
  return ok;
}

bool config::savePrivateKey(const uint8_t key[32]) {
  Preferences p;
  if (!p.begin(MD_MT_NVS_NS, false)) return false;
  bool ok = p.putBytes("pki", key, 32) == 32;
  p.end();
  return ok;
}
#else
static uint8_t g_hostKey[32];
static bool g_hostHasKey = false;
bool config::load() { return false; }
bool config::save() { return true; }
bool config::loadPrivateKey(uint8_t key[32]) {
  if (g_hostHasKey) memcpy(key, g_hostKey, 32);
  return g_hostHasKey;
}
bool config::savePrivateKey(const uint8_t key[32]) {
  memcpy(g_hostKey, key, 32);
  g_hostHasKey = true;
  return true;
}
#endif
