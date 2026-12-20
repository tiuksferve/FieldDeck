#include "hw/gps.h"

#include <Arduino.h>
#include <TinyGPSPlus.h>
#include <sys/time.h>
#include <time.h>

#include "board.h"

static TinyGPSPlus g_tgps;
static GpsState g_state;
static bool g_enabled = true;
static uint32_t g_baudTriedMs = 0;
static const uint32_t BAUDS[] = {38400, 9600, 115200};
static int g_baudIdx = 0;

static void openAt(uint32_t baud) {
  Serial1.end();
  Serial1.begin(baud, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
  g_state.baud = baud;
  g_baudTriedMs = millis();
}

void gps::begin(bool enabled) {
  g_enabled = enabled;
  Serial1.setRxBufferSize(1024);
  if (enabled) openAt(BAUDS[0]);
}

void gps::setEnabled(bool on) {
  if (on == g_enabled) return;
  g_enabled = on;
  if (on) openAt(BAUDS[g_baudIdx]);
  else {
    Serial1.end();
    g_state.fix = false;
  }
}

const GpsState& gps::state() { return g_state; }

static bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
static uint32_t toEpoch(int y, int mo, int d, int h, int mi, int s) {
  static const int days[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  uint32_t t = 0;
  for (int yy = 1970; yy < y; yy++) t += isLeap(yy) ? 366 : 365;
  t += days[mo - 1] + (mo > 2 && isLeap(y) ? 1 : 0) + d - 1;
  return ((t * 24 + h) * 60 + mi) * 60 + s;
}

void gps::poll() {
  if (!g_enabled) return;
  while (Serial1.available()) g_tgps.encode(char(Serial1.read()));
  g_state.sentences = g_tgps.passedChecksum();
  g_state.failed = g_tgps.failedChecksum();
  if (g_state.sentences > 0) g_state.present = true;

  // Sem frases válidas em 4 s: experimenta a velocidade seguinte.
  if (!g_state.present && millis() - g_baudTriedMs > 4000) {
    g_baudIdx = (g_baudIdx + 1) % 3;
    openAt(BAUDS[g_baudIdx]);
  }

  if (g_tgps.location.isValid() && g_tgps.location.age() < 5000) {
    g_state.fix = true;
    g_state.lat = g_tgps.location.lat();
    g_state.lon = g_tgps.location.lng();
    g_state.fixAgeMs = g_tgps.location.age();
  } else {
    g_state.fix = false;
  }
  if (g_tgps.altitude.isValid()) { g_state.altM = float(g_tgps.altitude.meters()); g_state.hasAlt = true; }
  if (g_tgps.satellites.isValid()) g_state.sats = uint8_t(g_tgps.satellites.value());
  if (g_tgps.hdop.isValid()) g_state.hdop = float(g_tgps.hdop.hdop());
  if (g_tgps.speed.isValid()) g_state.speedKmh = float(g_tgps.speed.kmph());
  if (g_tgps.course.isValid()) g_state.courseDeg = float(g_tgps.course.deg());

  // Relógio do sistema a partir do GPS (de 10 em 10 min chega).
  static uint32_t lastSync = 0;
  if (g_tgps.date.isValid() && g_tgps.time.isValid() && g_tgps.date.year() >= 2024 &&
      g_tgps.time.age() < 1500 && (!g_state.timeSet || millis() - lastSync > 600000)) {
    struct timeval tv;
    tv.tv_sec = toEpoch(g_tgps.date.year(), g_tgps.date.month(), g_tgps.date.day(), g_tgps.time.hour(),
                        g_tgps.time.minute(), g_tgps.time.second());
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);
    g_state.timeSet = true;
    lastSync = millis();
  }
}
