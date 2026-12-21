#include "mapper/map_config.h"

#include <Preferences.h>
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
