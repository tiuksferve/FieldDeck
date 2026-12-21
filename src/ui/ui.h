// ui.h — interface no ecrã de 320×240 com teclado e trackball.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/automations.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "hw/input.h"
#include "mesh/router.h"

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
};

void begin(const Deps& deps);
void splash(const char* line);  // mensagens de arranque
void handle(const InputEvent& ev);
void loop();                    // redesenha quando há mudanças; desliga o ecrã
void toast(const char* text);

}  // namespace ui
