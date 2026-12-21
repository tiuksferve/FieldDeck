#include "hw/touch.h"

#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>

#include "app/appinfo.h"
#include "board.h"

namespace touch {
namespace {

uint8_t g_addr = 0;
bool g_enabled = true;
bool g_down = false;
uint32_t g_lastPoll = 0;
int16_t g_rawX = 0, g_rawY = 0;

bool readReg(uint16_t reg, uint8_t* buf, uint8_t len) {
  Wire.beginTransmission(g_addr);
  Wire.write(uint8_t(reg >> 8));
  Wire.write(uint8_t(reg & 0xFF));
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(g_addr, len) != len) return false;
  for (uint8_t i = 0; i < len; i++) buf[i] = uint8_t(Wire.read());
  return true;
}

void writeReg(uint16_t reg, uint8_t v) {
  Wire.beginTransmission(g_addr);
  Wire.write(uint8_t(reg >> 8));
  Wire.write(uint8_t(reg & 0xFF));
  Wire.write(v);
  Wire.endTransmission();
}

bool probe(uint8_t a) {
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}

// O GT911 do T-Deck está em retrato (240×320). Com o ecrã em rotação 1
// (paisagem), como nos exemplos da LilyGO: x = y_bruto, y = 240 − x_bruto.
void toScreen(int16_t rx, int16_t ry, int16_t& x, int16_t& y) {
  x = ry;
  y = int16_t(TFT_H - 1 - rx);
  if (x < 0) x = 0;
  if (x >= TFT_W) x = TFT_W - 1;
  if (y < 0) y = 0;
  if (y >= TFT_H) y = TFT_H - 1;
}

}  // namespace

bool begin() {
  pinMode(PIN_TOUCH_INT, INPUT);
  if (probe(TOUCH_I2C_ADDR)) g_addr = TOUCH_I2C_ADDR;
  else if (probe(TOUCH_I2C_ADDR2)) g_addr = TOUCH_I2C_ADDR2;
  if (!g_addr) return false;
  uint8_t id[4] = {0};
  readReg(0x8140, id, 4);  // "911\0"
  return id[0] == '9';
}

bool ok() { return g_addr != 0; }

bool poll(Report& r) {
  if (!g_addr || !g_enabled) return false;
  const uint32_t now = millis();
  if (now - g_lastPoll < 15) return false;
  g_lastPoll = now;
  uint8_t st;
  if (!readReg(0x814E, &st, 1) || !(st & 0x80)) return false;  // bit 7: leitura pronta
  const uint8_t n = st & 0x0F;
  r = Report();
  if (n > 0 && n <= 5) {
    uint8_t p[16];
    const uint8_t take = n > 1 ? 2 : 1;
    if (readReg(0x814F, p, uint8_t(8 * take))) {
      for (uint8_t i = 0; i < take; i++) {
        const int16_t rx = int16_t(p[8 * i + 1] | (p[8 * i + 2] << 8));
        const int16_t ry = int16_t(p[8 * i + 3] | (p[8 * i + 4] << 8));
        if (i == 0) { g_rawX = rx; g_rawY = ry; }
        toScreen(rx, ry, r.x[i], r.y[i]);
      }
      r.n = take;
    }
  }
  writeReg(0x814E, 0);
  if (!r.n && !g_down) return false;  // nada de novo
  g_down = r.n > 0;
  return true;
}

bool rawDebug(int16_t& rx, int16_t& ry) {
  rx = g_rawX;
  ry = g_rawY;
  return g_addr != 0;
}

bool enabled() { return g_enabled; }

void setEnabled(bool on) {
  g_enabled = on;
  Preferences p;
  if (!p.begin(MD_NVS_NS, false)) return;
  p.putBool("touch_on", on);
  p.end();
}

void loadSettings() {
  Preferences p;
  if (!p.begin(MD_NVS_NS, true)) return;
  g_enabled = p.getBool("touch_on", true);
  p.end();
}

}  // namespace touch
