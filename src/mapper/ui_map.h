// ui_map.h — interface da Cobertura (mapa das amostras, medição ao vivo, lista e definições).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "hw/input.h"
#include "mapper/engine.h"
#include "app/airledger.h"
#include "app/spectrum.h"

namespace ui {

struct MapDeps {
  cov::Engine* eng;
  cov::Store* store;
  void (*saveCfg)();                          // guarda (motor → NVS)
  bool (*exportKml)(char* msg, size_t cap);   // /fielddeck/mapper/cobertura.kml
  void (*clearSamples)();                     // memória e CSV
  void (*reboot)();
  bool (*rebootToLauncher)();
  bool (*radioOk)();
  bool (*sdOk)();
  bool (*touchEnabled)();
  void (*setTouch)(bool on);
  void (*radioInfo)(uint8_t net, char* out, size_t cap);  // "869,525 MHz · LongFast"
  // Espectro: os dados, e ligar/desligar o varrimento (pára as redes e prepara
  // o rádio; ao desligar, a rede volta). Devolve se está a varrer.
  spec::Spectrum* spectrum;
  bool (*scan)(bool on);
  float (*netFreq)(uint8_t net);
  bool (*dutyHeld)() = nullptr;  // duty cycle esgotado: DUTY na barra de cima
  void (*airInfo)(AirInfo& out) = nullptr;  // duty cycle da última hora (métricas)
};

void begin(const MapDeps& deps);
void splash(const char* line);
void splashWait(uint32_t ms);  // pausa no arranque, a animar
void splashDone();            // fim do arranque: anima até ao fim (uma tecla salta)
void splashRedraw();          // simulador: redesenha o quadro atual
void handle(const InputEvent& ev);
void touch(uint8_t n, const int16_t* xs, const int16_t* ys);
void loop();
bool animating();   // uma lista ainda está a deslizar (o próximo loop() desenha)
void toast(const char* text);

}  // namespace ui
