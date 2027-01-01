#include "hw/airguard.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>

#include "hw/clock.h"

namespace airguard {

static AirLedger g_led;
static float g_pct = 100;
static bool g_begun = false;
static bool g_needShift = false;  // guardado com hora, arrancou sem ela: acerta quando houver
static uint32_t g_savedEpoch = 0;
static uint32_t g_unsavedMs = 0, g_lastSaveMs = 0, g_refusedMs = 0;

static constexpr uint32_t SAVE_AIR_MS = 3000;   // guarda logo com 3 s por guardar
static constexpr uint32_t SAVE_EVERY_MS = 60000;
static constexpr uint32_t SAVE_AGE_MS = 5 * 60000;  // sem emitir: só para a idade não se perder
static bool g_stored = false;                       // o que está na NVS tem emissões
static bool g_txSinceBoot = false;

// A hora a guardar. Sem hora de confiança e sem nada emitido neste arranque,
// a de quando se guardou mais o tempo ligado: passou pelo menos isso.
static uint32_t epochToSave() {
  if (const uint32_t e = clk::trustedEpoch()) return e;
  return g_needShift && !g_txSinceBoot ? g_savedEpoch + millis() / 1000 : 0;
}

static void save() {
  AirRecord r;
  r.fill(g_led, millis(), epochToSave());
  Preferences p;
  if (p.begin("airguard", false)) {
    p.putBytes("rec", &r, sizeof(r));
    p.end();
  }
  g_stored = !r.empty();
  g_unsavedMs = 0;
  g_lastSaveMs = millis();
}

static void onShutdown() {
  if (g_unsavedMs || g_stored) save();
}

void begin() {
  if (g_begun) return;
  g_begun = true;
  AirRecord r;
  Preferences p;
  bool have = false;
  if (p.begin("airguard", true)) {
    have = p.getBytesLength("rec") == sizeof(r) && p.getBytes("rec", &r, sizeof(r)) == sizeof(r) && r.valid();
    p.end();
  }
  if (have && !r.empty()) {
    const uint32_t e = clk::trustedEpoch();
    const uint32_t boot = e ? e - millis() / 1000 : 0;
    r.restoreInto(g_led, AirRecord::shiftMin(r.epoch, boot));
    g_savedEpoch = r.epoch;
    g_needShift = r.epoch && !boot;
    g_stored = true;
  }
  esp_register_shutdown_handler(onShutdown);
}

void setLimitPct(float pct) { g_pct = pct <= 0 ? 0 : pct > 100 ? 100 : pct; }
float limitPct() { return g_pct; }
uint32_t limitMs() { return g_pct >= 100 ? UINT32_MAX : uint32_t(g_pct * 36000.0f); }

bool allows(uint32_t airMs) {
  begin();
  const uint32_t lim = limitMs();
  return lim == UINT32_MAX || g_led.lastHourMs(millis()) + airMs <= lim;
}

void onTx(uint32_t airMs) {
  begin();
  g_led.add(millis(), airMs);
  g_txSinceBoot = true;
  g_unsavedMs += airMs ? airMs : 1;
  if (g_unsavedMs >= SAVE_AIR_MS) save();
}

void refused() { g_refusedMs = millis() ? millis() : 1; }

bool held() {
  if (g_refusedMs && millis() - g_refusedMs < 30000) return true;
  const uint32_t lim = limitMs();
  return lim != UINT32_MAX && g_led.lastHourMs(millis()) >= lim;
}

uint32_t usedMs() {
  begin();
  return g_led.lastHourMs(millis());
}

uint32_t waitMs(uint32_t needMs) {
  begin();
  return g_led.waitForMs(millis(), limitMs(), needMs);
}

void info(AirInfo& out, uint32_t biggestMs) {
  begin();
  out.from(g_led, millis(), g_pct, biggestMs);
}

AirLedger& ledger() {
  begin();
  return g_led;
}

void poll() {
  if (!g_begun) return;
  if (g_needShift) {
    if (const uint32_t e = clk::trustedEpoch()) {
      g_needShift = false;
      g_led.setShift(AirRecord::shiftMin(g_savedEpoch, e - millis() / 1000));
    }
  }
  const uint32_t since = millis() - g_lastSaveMs;
  if ((g_unsavedMs && since >= SAVE_EVERY_MS) || (g_stored && since >= SAVE_AGE_MS)) save();
}

void flush() {
  if (g_begun && (g_unsavedMs || g_stored)) save();
}

}  // namespace airguard
