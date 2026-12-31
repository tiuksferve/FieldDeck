#include "voice/voice_config.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app/etsi.h"

namespace vcfg {

static Config g_cfg;
Config& get() { return g_cfg; }

static const ProfileInfo PROFILES[P_COUNT] = {
    // 869,4–869,65 MHz: 10 %/h e 500 mW (ERC/REC 70-03, banda g3) — a mesma do Meshtastic EU_868
    {"Europa 869,525 MHz \xC2\xB7 10 %", "Europe 869.525 MHz \xC2\xB7 10 %", 869.525f, 250, 22, false},
    // 868,0–868,6 MHz: 1 %/h e 25 mW — longe da rede Meshtastic, mas com pouco tempo no ar
    {"Europa 868,3 MHz \xC2\xB7 1 %", "Europe 868.3 MHz \xC2\xB7 1 %", 868.3f, 250, 14, false},
    // 70 cm (430–440 MHz): sem duty cycle, sem cifra, indicativo em cada pacote
    {"Radioamador 70 cm", "Amateur 70 cm", 433.650f, 125, 22, true},
    {"Personalizado", "Custom", 0, 0, 22, false},
};

const ProfileInfo& profile(uint8_t p) { return PROFILES[p < P_COUNT ? p : 0]; }
float freqOf(const Config& c) { return profile(c.profile).freqMHz > 0 ? profile(c.profile).freqMHz : c.freqMHz; }
uint16_t bwOf(const Config& c) { return profile(c.profile).bwKHz ? profile(c.profile).bwKHz : c.bwKHz; }

float dutyOf(const Config& c) {
  if (profile(c.profile).ham) return 100;
  return etsi::dutyPercent(freqOf(c), bwOf(c));
}

void toEngine(const Config& c, voice::Settings& s, const voice::Key& key) {
  s = voice::Settings();
  s.radio.freqMHz = freqOf(c);
  s.radio.bwKHz = bwOf(c);
  s.radio.sf = c.sf;
  s.radio.cr = c.cr;
  s.mode = c.mode;
  s.ham = profile(c.profile).ham;
  s.enc = c.enc && !s.ham;
  s.key = key;
  snprintf(s.name, sizeof(s.name), "%s", c.name);
  snprintf(s.call, sizeof(s.call), "%s", c.call);
  s.dutyPct = dutyOf(c);
  s.autoPlay = c.autoPlay;
  s.live = c.live;
  s.sharePos = c.sharePos;
  s.confirm = c.confirm;
}

}  // namespace vcfg

#ifdef ARDUINO
#include <Preferences.h>
#include <esp_random.h>

#include "app/appinfo.h"

namespace vcfg {

bool load() {
  Preferences p;
  if (!p.begin(MD_NVS_NS, true)) return false;
  bool ok = false;
  // A versão 2 acabava em screenOffS: o que vem depois fica com os valores de origem.
  constexpr size_t V2_SIZE = (offsetof(Config, sharePos) + alignof(Config) - 1) / alignof(Config) * alignof(Config);
  const size_t len = p.getBytesLength("cfg");
  if (len == sizeof(Config) || len == V2_SIZE) {
    Config tmp;
    ok = p.getBytes("cfg", &tmp, len) == len;
    const Config d;
    if (ok && tmp.version == 2) {
      tmp.sharePos = d.sharePos;
      tmp.compass = d.compass;
      tmp.version = 3;
    }
    if (ok && tmp.version == 3) {  // o byte da 4 era enchimento
      tmp.confirm = d.confirm;
      tmp.version = 4;
    }
    if (ok && tmp.version == 4) {  // o da 5 também
      tmp.sosMin = d.sosMin;
      tmp.version = VERSION;
    }
    ok = ok && tmp.version == VERSION;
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

uint32_t streamBase() {
  Preferences p;
  if (p.begin(MD_NVS_NS, false)) {
    const uint32_t boot = p.getUInt("boot", 0) + 1;  // 65 535 arranques, 65 536 falas em cada um
    const bool ok = boot <= 0xFFFF && p.putUInt("boot", boot) == sizeof(boot);
    p.end();
    if (ok) return boot << 16;
  }
  return esp_random() | 1;
}

}  // namespace vcfg
#endif
