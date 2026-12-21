#include "hw/input.h"

#include <Arduino.h>
#include <Wire.h>

#include "board.h"

static volatile int16_t g_up = 0, g_down = 0, g_left = 0, g_right = 0;
static bool g_kbOk = false;
static uint32_t g_lastActivity = 0;
static uint32_t g_lastKbPoll = 0;
static bool g_clickDown = false;
static uint32_t g_clickChangedMs = 0;
// Pulsos do trackball por passo: o rolo dá vários por "clique" de movimento.
static constexpr int16_t STEP = 2;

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
uint32_t input::lastActivityMs() { return g_lastActivity; }
void input::noteActivity() { g_lastActivity = millis(); }

static bool take(volatile int16_t& counter) {
  noInterrupts();
  bool hit = counter >= STEP;
  if (hit) counter -= STEP;
  interrupts();
  return hit;
}

bool input::next(InputEvent& ev) {
  ev = InputEvent();
  const uint32_t now = millis();
  // Clique com debounce de 30 ms, evento ao carregar.
  bool down = digitalRead(PIN_TB_CLICK) == LOW;
  if (down != g_clickDown && now - g_clickChangedMs > 30) {
    g_clickDown = down;
    g_clickChangedMs = now;
    if (down) { ev.kind = IN_CLICK; g_lastActivity = now; return true; }
  }
  if (take(g_up)) ev.kind = IN_UP;
  else if (take(g_down)) ev.kind = IN_DOWN;
  else if (take(g_left)) ev.kind = IN_LEFT;
  else if (take(g_right)) ev.kind = IN_RIGHT;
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
