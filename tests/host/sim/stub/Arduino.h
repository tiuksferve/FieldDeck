// Arduino.h falso para desenhar o ui.cpp no Linux (simulador de capturas).
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
using std::max;
using std::min;

extern uint32_t g_simMs;
inline uint32_t millis() { return g_simMs; }
inline void delay(uint32_t) {}
inline void delayMicroseconds(uint32_t) {}
#define OUTPUT 1
#define LOW 0
#define HIGH 1
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
struct FakeEsp {
  uint32_t getFreeHeap() const { return 214 * 1024; }
  uint32_t getFreePsram() const { return 7650 * 1024; }
};
static FakeEsp ESP;
