#include "app/config.h"

#include <ctype.h>

#include <stddef.h>
#include <stdio.h>
#include <strings.h>

#include "mesh/meshproto.h"

static Config g_config;

Config& config::get() { return g_config; }

// Erros da importação no idioma das definições.
#define TR(pt, en) (config::get().lang ? (en) : (pt))

void config::reset() { g_config = Config(); }

int config::importChannelUrl(const char* url, char* err, size_t errCap) {
  mesh::ChannelSet set;
  if (!mesh::decodeChannelUrl(url, set)) {
    snprintf(err, errCap, TR("URL inv\xC3\xA1lido", "Invalid URL"));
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
    snprintf(err, errCap, TR("Sem lugar: j\xC3\xA1 h\xC3\xA1 8 canais", "No room: 8 channels already"));
    return -1;
  }
  ChannelCfg& ch = g_config.channel[i];
  if (!ch.enabled || i != 0) {
    const bool existed = ch.enabled && strcmp(ch.name, name) == 0;
    if (!existed) {
      ch = ChannelCfg();
      g_config.setMqtt(i, false, false);
    }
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

// "updown"/"mqtt"/"sim" = enviar e receber; "up" = só enviar; "down" = só
// receber; "off"/"rf"/"nao" = nenhum. Vazio = não mexe.
static bool parseMqtt(const char* t, int& up, int& down) {
  char w[12];
  size_t n = 0;
  for (; *t && *t != ' ' && *t != '\r' && *t != '\n' && *t != '#' && n < sizeof(w) - 1; t++) w[n++] = char(tolower(*t));
  w[n] = 0;
  if (!w[0]) return true;
  if (!strcmp(w, "updown") || !strcmp(w, "mqtt") || !strcmp(w, "sim") || !strcmp(w, "both")) { up = down = 1; return true; }
  if (!strcmp(w, "up") || !strcmp(w, "uplink") || !strcmp(w, "enviar")) { up = 1; down = 0; return true; }
  if (!strcmp(w, "down") || !strcmp(w, "downlink") || !strcmp(w, "receber")) { up = 0; down = 1; return true; }
  if (!strcmp(w, "off") || !strcmp(w, "rf") || !strcmp(w, "nao") || !strcmp(w, "no")) { up = down = 0; return true; }
  return false;
}

int config::addChannel(const char* name, const char* pskText, char* err, size_t errCap) {
  char nm[12];
  size_t n = 0;
  while (*name == ' ' || *name == '#') name++;
  for (; *name && n < sizeof(nm) - 1; name++) nm[n++] = *name;
  while (n && nm[n - 1] == ' ') n--;
  nm[n] = 0;
  if (!nm[0]) {
    snprintf(err, errCap, TR("Canal sem nome", "Channel without a name"));
    return -1;
  }
  while (*pskText == ' ') pskText++;
  char pk[64];
  n = 0;
  for (; *pskText && *pskText != ' ' && *pskText != ';' && *pskText != ',' && *pskText != '\r' && *pskText != '\n' &&
         n < sizeof(pk) - 1;
       pskText++)
    pk[n++] = *pskText;
  pk[n] = 0;
  uint8_t key[32];
  int len;
  if (!pk[0] || strcasecmp(pk, "default") == 0) { key[0] = 1; len = 1; }
  else if (strcasecmp(pk, "none") == 0) len = 0;
  else len = mesh::base64Decode(pk, key, sizeof(key));
  if (len < 0 || (len > 1 && len != 16 && len != 32)) {
    snprintf(err, errCap, TR("PSK inv\xC3\xA1lida em %s (1, 16 ou 32 bytes)", "Invalid PSK in %s (1, 16 or 32 bytes)"), nm);
    return -1;
  }
  // terceiro campo opcional: MQTT (enviar/receber)
  const char* m = strchr(pskText, ';');
  if (!m) m = strchr(pskText, ',');
  int up = -1, down = -1;
  if (m) {
    m++;
    while (*m == ' ') m++;
    if (!parseMqtt(m, up, down)) {
      snprintf(err, errCap, TR("MQTT inv\xC3\xA1lido em %s (updown, up, down, off)", "Invalid MQTT in %s (updown, up, down, off)"), nm);
      return -1;
    }
  }
  int i = putChannel(nm, key, uint8_t(len), -1, err, errCap);
  if (i >= 0) {
    err[0] = 0;
    if (up >= 0) g_config.setMqtt(i, up, down);
  }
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
      if (!mesh::decodeChannelUrl(l, set)) { snprintf(err, errCap, TR("URL inv\xC3\xA1lido", "Invalid URL")); return -1; }
      for (int i = 0; i < set.count; i++) {
        const mesh::UrlChannel& u = set.ch[i];
        const int slot = putChannel(u.name, u.psk, u.pskLen, u.hasPrecision ? u.positionPrecision : 0, e, sizeof(e));
        if (slot < 0) {
          snprintf(err, errCap, "%s", e);
          return total ? total : -1;
        }
        g_config.setMqtt(slot, u.uplink, u.downlink);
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
  if (!total && !err[0]) snprintf(err, errCap, TR("Nenhum canal no ficheiro", "No channels in the file"));
  return total ? total : -1;
}

#if defined(ARDUINO) || defined(CFG_NVS_TEST)  // CFG_NVS_TEST: tests/host com um NVS simulado
#include <Preferences.h>

#include "app/appinfo.h"
#include "app/nvspack.h"

// Um blob só: a estrutura inteira, compactada. Quem diz a versão é o próprio
// blob: a chave "ver" podia ficar com a nova quando o blob novo não cabia, e as
// definições (que ainda lá estavam) passavam por inválidas. Se a versão e o
// tamanho não baterem certo, ficam os valores por defeito em vez de lixo.
bool config::load() {
  Preferences p;
  if (!p.begin(MD_MT_NVS_NS, true)) return false;
  Config* tmp = new Config();
  const size_t len = nvspack::read(p, (uint8_t*)tmp, sizeof(Config));
  p.end();
  const uint16_t ver = len ? tmp->version : 0;
  const bool ok = (ver == CONFIG_VERSION && len == sizeof(Config)) || (ver == 7 && len == offsetof(Config, mqtt)) ||
                  (ver == 6 && len <= offsetof(Config, theme)) || (ver == 5 && len == offsetof(Config, chUplink)) ||
                  (ver == 4 && len == offsetof(Config, ignoreMqtt));
  if (ok) {  // os campos novos estão no fim e ficam com o valor por defeito
    tmp->version = CONFIG_VERSION;
    g_config = *tmp;
  }
  delete tmp;
  return ok;
}

bool config::save() {
  Preferences p;
  if (!p.begin(MD_MT_NVS_NS, false)) return false;
  const bool ok = nvspack::write(p, (const uint8_t*)&g_config, sizeof(Config));
  if (ok) p.putUShort("ver", CONFIG_VERSION);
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
