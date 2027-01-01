// ui_mc.h — interface do FieldDeck MeshCore (mesmo kit visual do Meshtastic).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "hw/input.h"
#include "mc/mc_node.h"
#include "app/airledger.h"
#include "app/spectrum.h"

namespace ui {

// Contadores do rádio para a página "Receção" das métricas.
struct RadioStats {
  uint32_t rx = 0, crc = 0;   // pacotes lidos do rádio / com erro de CRC
  uint32_t queued = 0;        // lidos para a fila durante o cartão SD ou o mapa
  uint32_t late = 0;          // lidos mais de 100 ms depois de chegarem
  uint32_t maxDelayMs = 0;    // o maior desses atrasos
  uint32_t loopMaxMs = 0;     // o ciclo do programa mais lento (último minuto)
};

struct McDeps {
  mc::Node* node;
  void (*applyConfig)();        // guardar + reconfigurar o rádio e o nó
  void (*reboot)();
  bool (*rebootToLauncher)();   // false = não há Launcher instalado
  void (*saveContacts)();       // para MD_SD_DIR/contacts.bin
  bool (*radioOk)();
  bool (*sdOk)();
  // app MeshCore por Bluetooth (Companion)
  uint8_t (*bleState)();        // ble::State: 0 desligado, 1 à espera, 2 a emparelhar, 3 ligado
  void (*setBle)(bool on);
  uint32_t (*blePin)();
  void (*newBlePin)();
  const char* (*appName)();     // nome que a app deu ao ligar ("" = nenhuma)
  // ecrã tátil
  bool (*touchEnabled)();
  void (*setTouch)(bool on);
  void (*radioStats)(RadioStats& out);  // nullptr = sem dados
  // espectro: os dados e ligar/desligar o varrimento (a rede pára e volta)
  spec::Spectrum* spectrum = nullptr;
  bool (*scan)(bool on) = nullptr;
  bool (*dutyHeld)() = nullptr;  // duty cycle esgotado: DUTY na barra de cima
  void (*airInfo)(AirInfo& out) = nullptr;  // duty cycle da última hora (métricas)
};

void begin(const McDeps& deps);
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
