// morse.h — código Morse: tabela, tempos (Farnsworth) e treino pelo método Koch.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace morse {

const char* code(char c);  // ".-" ou nullptr se não houver
extern const char* const KOCH;  // ordem de Koch (K M U R E S N A P T L W I . J Z = F O Y , V G 5 / Q 9 2 H 3 8 B ? 4 7 C 1 D 6 0 X)

struct Timing {
  uint16_t dot, dash, gap;  // elemento, traço, intervalo dentro da letra (ms)
  uint16_t charGap, wordGap;
};
// wpm: velocidade das letras; fwpm: velocidade efectiva (Farnsworth, <= wpm).
Timing timing(int wpm, int fwpm);

// Sequência de tons (ms; on = tom, off = silêncio). Devolve quantos escreveu.
struct Seg {
  uint16_t ms;
  bool on;
};
int toSegments(const char* text, const Timing& t, Seg* out, int cap);

// Grupo aleatório de `len` letras das primeiras `level` (>= 2) da ordem de Koch.
void kochGroup(int level, int len, uint32_t (*rnd)(), char* out, size_t cap);
// Acertos entre o enviado e o escrito (posição a posição, maiúsculas ignoradas).
int score(const char* sent, const char* typed);

}  // namespace morse
