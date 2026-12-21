// ui_mc.h — interface do MeshDeck MeshCore (mesmo kit visual do Meshtastic).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "hw/input.h"
#include "mc/mc_node.h"

namespace ui {

struct McDeps {
  mc::Node* node;
  void (*applyConfig)();        // guardar + reconfigurar o rádio e o nó
  void (*reboot)();
  bool (*rebootToLauncher)();   // false = não há Launcher instalado
  void (*saveContacts)();       // para MD_SD_DIR/contacts.bin
  bool (*radioOk)();
  bool (*sdOk)();
};

void begin(const McDeps& deps);
void splash(const char* line);
void handle(const InputEvent& ev);
void loop();
void toast(const char* text);

}  // namespace ui
