// input.h — teclado I2C (ESP32-C3, endereço 0x55) e trackball.
#pragma once
#include <stdint.h>

// IN_LOCK: trackball carregado ~1 s (bloquear). O IN_CLICK sai ao largar.
enum InputKind : uint8_t { IN_NONE, IN_KEY, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_CLICK, IN_LOCK };
struct InputEvent {
  InputKind kind = IN_NONE;
  char key = 0;  // IN_KEY: ASCII (0x0D Enter, 0x08 Backspace)
};

namespace input {
bool begin();          // false se o teclado não responder
bool keyboardOk();
bool next(InputEvent& ev);  // um evento de cada vez
uint32_t lastActivityMs();
void noteActivity();  // o ecrã tátil também conta (não apagar o ecrã)
void keyboardLight(bool on);  // luz do teclado (comando 0x01 do ESP32-C3)
// Carregar para falar (FieldDeck Voz): o trackball carregado não trava o ecrã
// e, se ficou carregado mais de HOLD_MS, o largar não é um clique.
void setHoldToTalk(bool on);
bool clickDown();             // o trackball está carregado agora (com debounce)
uint32_t clickDownMs();       // há quanto tempo (0 = não está)
}  // namespace input
