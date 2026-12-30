// audio.h — microfone e altifalante do T-Deck para o FieldDeck Voz.
//
// Microfone: ES7210 (I2C 0x40) por I2S1 a 16 kHz → filtro e meia amostragem
// para 8 kHz → Codec2 numa tarefa própria; as tramas saem por uma fila.
// Altifalante: MAX98357A por I2S0; as tramas a tocar entram por outra fila e
// são descodificadas noutra tarefa (que dita o ritmo: o I2S bloqueia).
// Os bips (início, fim de fala, erro) também passam por aí.
#pragma once
#include <stdint.h>

namespace audio {

enum Beep : uint8_t { BEEP_START, BEEP_ROGER, BEEP_ERROR, BEEP_RX };

bool begin(uint8_t mode);  // false se o I2S não arrancar; micOk() diz se o ES7210 respondeu
bool micOk();
void setMode(uint8_t mode);  // muda o Codec2 (só parado)
void setVolume(uint8_t v);   // 1 … 10
void setMicGain(uint8_t g);  // 0 … 6

// gravação
void recStart();
void recStop();
bool recFrame(uint8_t* out);  // uma trama codificada (false = ainda não há)
#ifdef MIC_RAW
const int16_t* rawData(int& pairs);  // diagnóstico: o que o microfone deu (16 kHz, 2 canais)
#endif
float micLevel();             // 0 … 1, para o medidor

// reprodução
int playRoom();               // quantas tramas ainda cabem na fila
void playFrame(const uint8_t* frame);
void playGap();               // trama perdida: silêncio suave
bool playIdle();              // fila vazia e nada a tocar
float playLevel();            // 0 … 1
void playStop();              // esvazia a fila
void beep(Beep b);

}  // namespace audio
