// input.h — teclado I2C (ESP32-C3, endereço 0x55) e trackball.
#pragma once
#include <stdint.h>

enum InputKind : uint8_t { IN_NONE, IN_KEY, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_CLICK };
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
}  // namespace input
