// sound.h — avisos sonoros no altifalante do T-Deck (I2S → MAX98357A).
//
// Melodias curtas geradas na hora (sem ficheiros) numa tarefa própria, para o
// loop() não parar. Definições à parte da Config (NVS da app, chaves "snd_*"):
// geral, volume, diretas, rooms (MeshCore) e um bit por canal.
#pragma once
#include <stdint.h>

namespace sound {

enum Tone : uint8_t { TONE_CHANNEL, TONE_DM, TONE_TEST, TONE_OK, TONE_FAIL };  // OK/FAIL: sondas (Cobertura)

struct Settings {
  bool on = true;
  uint8_t volume = 6;     // 1 … 10
  bool dm = true;         // mensagens diretas
  bool room = true;       // rooms (só MeshCore)
  uint32_t channels = 0xFFFFFFFF;  // bit i = som no canal i (até 32 canais)
  bool channelOn(int i) const { return i >= 0 && i < 32 && (channels >> i) & 1; }
  void toggleChannel(int i) {
    if (i >= 0 && i < 32) channels ^= 1u << i;
  }
};
Settings& settings();
void loadSettings();
void saveSettings();

bool begin();       // false se o I2S não arrancar
void play(Tone t);  // não bloqueia; ignora se o som estiver desligado (excepto TEST)

// Sequência de tons (Morse, avisos): toca sempre, mesmo com os avisos
// desligados, e substitui o que estiver a tocar. hz = 0 é silêncio.
struct Beep {
  uint16_t hz, ms;
};
void playSequence(const Beep* seq, int n);
void stop();
bool busy();

}  // namespace sound
