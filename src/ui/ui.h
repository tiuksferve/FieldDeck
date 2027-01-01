// ui.h — interface no ecrã de 320×240 com teclado e trackball.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/airledger.h"
#include "app/automations.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "hw/input.h"
#include "mesh/router.h"
#include "app/spectrum.h"

namespace ui {

struct Deps {
  Mesh* mesh;
  NodeDB* nodes;
  MessageStore* msgs;
  Metrics* metrics;
  autom::Engine* bot;
  void (*applyConfig)();  // guardar + reconfigurar o rádio
  void (*reboot)();
  bool (*rebootToLauncher)();  // false = não há Launcher instalado
  int (*importChannels)(char* err, size_t cap);  // MD_SD_DIR/channels.txt
  bool (*radioOk)();
  bool (*sdOk)();
  // app Meshtastic por Bluetooth
  uint8_t (*bleState)();     // ble::State: 0 desligado, 1 à espera, 2 a emparelhar, 3 ligado
  void (*setBle)(bool on);
  uint32_t (*blePin)();
  void (*newBlePin)();
  // ecrã tátil
  bool (*touchEnabled)();
  void (*setTouch)(bool on);
  // chaves PKI
  bool (*newKeys)();                         // gera um par novo (muda a identidade)
  bool (*exportKeys)(char* msg, size_t cap); // MD_SD_DIR/keys.txt
  bool (*importKey)(char* msg, size_t cap);  // idem, linha "private:"
  // espectro: os dados e ligar/desligar o varrimento (a rede pára e volta)
  spec::Spectrum* spectrum = nullptr;
  bool (*scan)(bool on) = nullptr;
  bool (*dutyHeld)() = nullptr;  // duty cycle esgotado: DUTY na barra de cima
  void (*airInfo)(AirInfo& out) = nullptr;  // duty cycle da última hora (métricas)
};

void begin(const Deps& deps);
void splash(const char* line);  // mensagens de arranque
void splashWait(uint32_t ms);  // pausa no arranque, a animar
void splashDone();            // fim do arranque: anima até ao fim (uma tecla salta)
void splashRedraw();          // simulador: redesenha o quadro atual
void handle(const InputEvent& ev);
void touch(uint8_t n, const int16_t* xs, const int16_t* ys);  // leitura do ecrã tátil (n = 0: levantou)
void loop();        // redesenha quando há mudanças; desliga o ecrã
#ifdef UI_LAYOUT_CHECK
struct ChatProbe { float pos; bool free, typing; int sel, measured, at; };
int metricsShown();     // simuladores: a página das métricas
ChatProbe chatProbe();  // simuladores: a rolagem da conversa aberta
void layoutProbe();  // simuladores: a ajuda do ecrã atual, à procura de textos cortados
#endif
bool animating();   // uma lista ainda está a deslizar (o próximo loop() desenha)
bool screenIsOn();  // false = apagado (travado ou em repouso)
bool notifying();   // o aviso animado de mensagem direta está no ecrã
void toast(const char* text);

}  // namespace ui
