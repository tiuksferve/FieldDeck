// ui_voice.h — interface do FieldDeck Voz.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "hw/input.h"
#include "voice/engine.h"

namespace ui {

struct VoiceDeps {
  voice::Engine* eng;
  // Começa ou acaba de falar (áudio + motor). Ao começar, false = não deu
  // (o motivo vem de eng->canTalk() ou de micOk()).
  bool (*talk)(bool on);
  void (*play)(uint32_t id);
  void (*stopPlay)();
  void (*remove)(uint32_t id);
  float (*micLevel)();   // 0 … 1
  float (*playLevel)();
  bool (*micOk)();
  bool (*radioOk)();
  void (*applyCfg)();    // rádio, codec ou senha mudaram
  void (*saveCfg)();
  void (*reboot)();
  bool (*rebootToLauncher)();
  bool (*sdOk)();
  int (*savedCount)();   // falas guardadas no cartão
  bool (*touchEnabled)();
  void (*setTouch)(bool on);
};

void begin(const VoiceDeps& deps);
void splash(const char* line);
void splashWait(uint32_t ms);
void splashDone();
void splashRedraw();
void handle(const InputEvent& ev);
void touch(uint8_t n, const int16_t* xs, const int16_t* ys);
// Estado do trackball a cada volta (carregar para falar no separador Falar).
void ptt(bool down, uint32_t heldMs);
bool holdToTalk();  // o trackball serve para falar (o main avisa o input)
void loop();
bool animating();
void toast(const char* text);
void busy(const char* text);

}  // namespace ui
