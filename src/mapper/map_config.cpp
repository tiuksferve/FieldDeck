#include "mapper/map_config.h"

#include <Preferences.h>
#include <stddef.h>
#include <string.h>

#include "app/appinfo.h"

namespace mapcfg {

static Config g_cfg;

Config& get() { return g_cfg; }

bool load() {
  Preferences p;
  if (!p.begin(MD_NVS_NS, true)) return false;
  bool ok = false;
  if (p.getBytesLength("cfg") == sizeof(Config)) {
    Config tmp;
    ok = p.getBytes("cfg", &tmp, sizeof(Config)) == sizeof(Config) && tmp.version == VERSION;
    if (ok) g_cfg = tmp;
  } else if (p.getBytesLength("cfg") <= offsetof(Config, theme)) {
    // versão anterior: os campos novos estão no fim e ficam com o valor por defeito
    Config tmp;
    const size_t len = p.getBytesLength("cfg");
    ok = len > sizeof(uint16_t) && p.getBytes("cfg", &tmp, len) == len && tmp.version == 1;
    if (ok) {
      tmp.version = VERSION;
      g_cfg = tmp;
    }
  }
  p.end();
  return ok;
}

bool save() {
  Preferences p;
  if (!p.begin(MD_NVS_NS, false)) return false;
  const bool ok = p.putBytes("cfg", &g_cfg, sizeof(Config)) == sizeof(Config);
  p.end();
  return ok;
}

}  // namespace mapcfg
