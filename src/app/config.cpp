#include "app/config.h"

#include <stdio.h>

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

#ifdef ARDUINO
#include <Preferences.h>

#include "app/appinfo.h"

// Um blob só: a estrutura inteira. Se a versão ou o tamanho mudarem
// (firmware novo), volta aos valores por defeito em vez de ler lixo.
bool config::load() {
  Preferences p;
  if (!p.begin(MD_MT_NVS_NS, true)) return false;
  bool ok = false;
  if (p.getUShort("ver", 0) == CONFIG_VERSION && p.getBytesLength("cfg") == sizeof(Config)) {
    Config tmp;
    ok = p.getBytes("cfg", &tmp, sizeof(Config)) == sizeof(Config) && tmp.version == CONFIG_VERSION;
    if (ok) g_config = tmp;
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
#else
bool config::load() { return false; }
bool config::save() { return true; }
#endif
