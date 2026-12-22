#include "ham/morse.h"

#include <ctype.h>
#include <string.h>

namespace morse {
namespace {

struct Entry {
  char c;
  const char* code;
};
const Entry TABLE[] = {
    {'A', ".-"},     {'B', "-..."},   {'C', "-.-."},   {'D', "-.."},    {'E', "."},      {'F', "..-."},
    {'G', "--."},    {'H', "...."},   {'I', ".."},     {'J', ".---"},   {'K', "-.-"},    {'L', ".-.."},
    {'M', "--"},     {'N', "-."},     {'O', "---"},    {'P', ".--."},   {'Q', "--.-"},   {'R', ".-."},
    {'S', "..."},    {'T', "-"},      {'U', "..-"},    {'V', "...-"},   {'W', ".--"},    {'X', "-..-"},
    {'Y', "-.--"},   {'Z', "--.."},   {'0', "-----"},  {'1', ".----"},  {'2', "..---"},  {'3', "...--"},
    {'4', "....-"},  {'5', "....."},  {'6', "-...."},  {'7', "--..."},  {'8', "---.."},  {'9', "----."},
    {'.', ".-.-.-"}, {',', "--..--"}, {'?', "..--.."}, {'/', "-..-."},  {'=', "-...-"},  {'+', ".-.-."},
    {'-', "-....-"}, {'@', ".--.-."}, {'(', "-.--."},  {')', "-.--.-"}, {'\'', ".----."}, {':', "---..."},
    {'!', "-.-.--"}, {'"', ".-..-."},
};

}  // namespace

const char* const KOCH = "KMURESNAPTLWI.JZ=FOY,VG5/Q92H38B?47C1D60X";

const char* code(char c) {
  c = char(toupper((unsigned char)c));
  for (const Entry& e : TABLE)
    if (e.c == c) return e.code;
  return nullptr;
}

Timing timing(int wpm, int fwpm) {
  if (wpm < 5) wpm = 5;
  if (wpm > 50) wpm = 50;
  if (fwpm <= 0 || fwpm > wpm) fwpm = wpm;
  Timing t;
  t.dot = uint16_t(1200 / wpm);
  t.dash = uint16_t(3 * t.dot);
  t.gap = t.dot;
  if (fwpm == wpm) {
    t.charGap = uint16_t(3 * t.dot);
    t.wordGap = uint16_t(7 * t.dot);
  } else {
    // ARRL: atraso total por palavra ta = (60c − 37,2s)/(c·s) segundos
    const double ta = (60.0 * wpm - 37.2 * fwpm) / (double(wpm) * fwpm);
    t.charGap = uint16_t(3 * ta / 19 * 1000);
    t.wordGap = uint16_t(7 * ta / 19 * 1000);
  }
  return t;
}

int toSegments(const char* text, const Timing& t, Seg* out, int cap) {
  int n = 0;
  bool pendingChar = false, pendingWord = false;
  for (const char* p = text; *p && n < cap; p++) {
    if (*p == ' ') {
      if (n) pendingWord = true;
      continue;
    }
    const char* c = code(*p);
    if (!c) continue;
    if (pendingWord) out[n++] = {t.wordGap, false};
    else if (pendingChar) out[n++] = {t.charGap, false};
    pendingWord = false;
    for (const char* e = c; *e && n < cap; e++) {
      if (e != c && n < cap) out[n++] = {t.gap, false};
      if (n < cap) out[n++] = {*e == '.' ? t.dot : t.dash, true};
    }
    pendingChar = true;
  }
  return n;
}

void kochGroup(int level, int len, uint32_t (*rnd)(), char* out, size_t cap) {
  const int max = int(strlen(KOCH));
  if (level < 2) level = 2;
  if (level > max) level = max;
  size_t o = 0;
  for (int i = 0; i < len && o + 1 < cap; i++) out[o++] = KOCH[(rnd() >> 8) % uint32_t(level)];  // bits altos: melhores em geradores simples
  out[o] = 0;
}

int score(const char* sent, const char* typed) {
  int ok = 0;
  for (size_t i = 0; sent[i] && typed[i]; i++)
    if (toupper((unsigned char)sent[i]) == toupper((unsigned char)typed[i])) ok++;
  return ok;
}

}  // namespace morse
