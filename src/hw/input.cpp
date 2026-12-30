#include "hw/input.h"

#include <Arduino.h>
#include <Wire.h>

#include "board.h"
#include "hw/trackball.h"

static volatile int16_t g_up = 0, g_down = 0, g_left = 0, g_right = 0;
static bool g_kbOk = false;
static uint32_t g_lastActivity = 0;
static uint32_t g_lastKbPoll = 0;
static bool g_clickDown = false;
static uint32_t g_clickChangedMs = 0;
static bool g_lockSent = false;  // o carregar longo já deu IN_LOCK: o largar não é clique
static constexpr uint32_t LOCK_HOLD_MS = 900;
static constexpr uint32_t TALK_HOLD_MS = 250;  // carregar para falar: a partir daqui não é clique
static bool g_holdToTalk = false;
static TrackballFilter g_tb;  // passos e eixo dominante (hw/trackball.h)

static void IRAM_ATTR isrUp() { g_up++; }
static void IRAM_ATTR isrDown() { g_down++; }
static void IRAM_ATTR isrLeft() { g_left++; }
static void IRAM_ATTR isrRight() { g_right++; }

bool input::begin() {
  pinMode(PIN_TB_UP, INPUT_PULLUP);
  pinMode(PIN_TB_DOWN, INPUT_PULLUP);
  pinMode(PIN_TB_LEFT, INPUT_PULLUP);
  pinMode(PIN_TB_RIGHT, INPUT_PULLUP);
  pinMode(PIN_TB_CLICK, INPUT_PULLUP);
  attachInterrupt(PIN_TB_UP, isrUp, FALLING);
  attachInterrupt(PIN_TB_DOWN, isrDown, FALLING);
  attachInterrupt(PIN_TB_LEFT, isrLeft, FALLING);
  attachInterrupt(PIN_TB_RIGHT, isrRight, FALLING);
  Wire.beginTransmission(KB_I2C_ADDR);
  g_kbOk = Wire.endTransmission() == 0;
  g_lastActivity = millis();
  return g_kbOk;
}

bool input::keyboardOk() { return g_kbOk; }

void input::keyboardLight(bool on) {
  if (!g_kbOk) return;
  Wire.beginTransmission(KB_I2C_ADDR);
  Wire.write(0x01);  // brilho da luz do teclado (firmware LILYGO do C3)
  Wire.write(on ? 127 : 0);
  Wire.endTransmission();
}
uint32_t input::lastActivityMs() { return g_lastActivity; }
void input::noteActivity() { g_lastActivity = millis(); }

// Recolhe os impulsos das interrupções para o filtro.
static void collect(uint32_t now) {
  int16_t p[4];
  noInterrupts();
  p[0] = g_up;
  p[1] = g_down;
  p[2] = g_left;
  p[3] = g_right;
  g_up = g_down = g_left = g_right = 0;
  interrupts();
  g_tb.add(p, now);
}

bool input::next(InputEvent& ev) {
  ev = InputEvent();
  const uint32_t now = millis();
  // Clique com debounce de 30 ms. Sai ao largar; se ficar carregado
  // LOCK_HOLD_MS, sai IN_LOCK (bloquear) e o largar já não conta.
  bool down = digitalRead(PIN_TB_CLICK) == LOW;
  if (down != g_clickDown && now - g_clickChangedMs > 30) {
    g_clickDown = down;
    const uint32_t held = now - g_clickChangedMs;
    g_clickChangedMs = now;
    if (down) g_lockSent = false;
    else if (!g_lockSent && !(g_holdToTalk && held >= TALK_HOLD_MS)) { ev.kind = IN_CLICK; g_lastActivity = now; return true; }
    g_lastActivity = now;
  }
  if (g_clickDown && !g_lockSent && !g_holdToTalk && now - g_clickChangedMs >= LOCK_HOLD_MS) {
    g_lockSent = true;
    ev.kind = IN_LOCK;
    return true;
  }
  collect(now);
  ev.kind = g_tb.next(now);
  if (ev.kind != IN_NONE) { g_lastActivity = now; return true; }

  if (g_kbOk && now - g_lastKbPoll >= 10) {
    g_lastKbPoll = now;
    if (Wire.requestFrom(uint8_t(KB_I2C_ADDR), uint8_t(1)) == 1) {
      char c = char(Wire.read());
      if (c) {
        ev.kind = IN_KEY;
        ev.key = c;
        g_lastActivity = now;
        return true;
      }
    }
  }
  return false;
}

void input::setHoldToTalk(bool on) { g_holdToTalk = on; }
bool input::clickDown() { return g_clickDown; }
uint32_t input::clickDownMs() { return g_clickDown ? millis() - g_clickChangedMs : 0; }
