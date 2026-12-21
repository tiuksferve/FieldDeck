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
  // app MeshCore por Bluetooth (Companion)
  uint8_t (*bleState)();        // ble::State: 0 desligado, 1 à espera, 2 a emparelhar, 3 ligado
  void (*setBle)(bool on);
  uint32_t (*blePin)();
  void (*newBlePin)();
  const char* (*appName)();     // nome que a app deu ao ligar ("" = nenhuma)
};

void begin(const McDeps& deps);
void splash(const char* line);
void handle(const InputEvent& ev);
void loop();
void toast(const char* text);

}  // namespace ui
