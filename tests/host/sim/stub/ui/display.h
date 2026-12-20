// display.h do simulador: o "ecrã" é um sprite 320×240 em memória.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "board.h"

class LGFX_TDeck : public lgfx::LGFX_Sprite {
 public:
  static LGFX_TDeck* instance;
  LGFX_TDeck() { instance = this; }
  void init() {
    setColorDepth(24);
    createSprite(TFT_W, TFT_H);
  }
  void setRotation(int) {}  // o sprite já está em paisagem
};

void backlightSet(uint8_t level16);
