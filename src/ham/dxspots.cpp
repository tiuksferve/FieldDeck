#include "ham/dxspots.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "ham/bands.h"

namespace dx {
namespace {

const char* skipWs(const char* p) {
  while (*p == ' ' || *p == '\t') p++;
  return p;
}

// Palavra até ao próximo espaço.
const char* word(const char* p, char* out, size_t cap) {
  size_t o = 0;
  while (*p && *p != ' ' && *p != '\t') {
    if (o + 1 < cap) out[o++] = *p;
    p++;
  }
  out[o] = 0;
  return p;
}

bool isTime(const char* w) {  // "1405Z"
  return strlen(w) == 5 && isdigit((unsigned char)w[0]) && isdigit((unsigned char)w[1]) && isdigit((unsigned char)w[2]) &&
         isdigit((unsigned char)w[3]) && (w[4] == 'Z' || w[4] == 'z');
}

void trim(char* s) {
  size_t n = strlen(s);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == '\a' || s[n - 1] == '\t'))
    s[--n] = 0;
  size_t lead = 0;
  while (s[lead] == ' ') lead++;
  if (lead) memmove(s, s + lead, strlen(s + lead) + 1);
}

bool validCall(const char* c) {
  int l = 0, d = 0;
  for (; *c; c++) {
    if (isalpha((unsigned char)*c)) l++;
    else if (isdigit((unsigned char)*c)) d++;
    else if (*c != '/') return false;
  }
  return l && d;
}

}  // namespace

bool parseLine(const char* line, Spot& s) {
  s = Spot();
  char buf[160];
  snprintf(buf, sizeof(buf), "%s", line);
  trim(buf);
  char w[32];
  if (!strncasecmp(buf, "DX de ", 6)) {
    // DX de EA4XYZ:     14025.0  CT7BRA       CW 599                       1405Z IN80
    const char* p = buf + 6;
    const char* colon = strchr(p, ':');
    if (!colon) return false;
    size_t n = size_t(colon - p);
    if (n >= sizeof(s.spotter)) n = sizeof(s.spotter) - 1;
    memcpy(s.spotter, p, n);
    s.spotter[n] = 0;
    trim(s.spotter);
    p = skipWs(colon + 1);
    p = word(p, w, sizeof(w));
    s.kHz = atof(w);
    p = skipWs(p);
    p = word(p, s.call, sizeof(s.call));
    p = skipWs(p);
    // comentário até à hora
    char rest[120];
    snprintf(rest, sizeof(rest), "%s", p);
    char* t = nullptr;
    for (char* q = rest; (q = strpbrk(q, "0123456789")) != nullptr; q++) {
      const bool hhmmz = isdigit((unsigned char)q[1]) && isdigit((unsigned char)q[2]) && isdigit((unsigned char)q[3]) &&
                         (q[4] == 'Z' || q[4] == 'z') && (q[5] == 0 || q[5] == ' ');
      if (hhmmz && (q == rest || q[-1] == ' ')) {
        t = q;
        break;
      }
    }
    if (t) {
      s.hhmm = uint16_t((t[0] - '0') * 1000 + (t[1] - '0') * 100 + (t[2] - '0') * 10 + (t[3] - '0'));
      *t = 0;
    }
    trim(rest);
    snprintf(s.comment, sizeof(s.comment), "%.31s", rest);
    trim(s.comment);
  } else {
    // sh/dx:  14025.0 CT7BRA      22-Dec-2026 1405Z CW 599          <EA4XYZ>
    const char* p = word(buf, w, sizeof(w));
    if (!strchr(w, '.') || !isdigit((unsigned char)w[0])) return false;
    s.kHz = atof(w);
    p = skipWs(p);
    p = word(p, s.call, sizeof(s.call));
    p = skipWs(p);
    p = word(p, w, sizeof(w));  // data
    if (strlen(w) < 9 || w[2] != '-') return false;
    p = skipWs(p);
    p = word(p, w, sizeof(w));
    if (!isTime(w)) return false;
    s.hhmm = uint16_t(atoi(w));
    p = skipWs(p);
    char rest[120];
    snprintf(rest, sizeof(rest), "%s", p);
    char* lt = strrchr(rest, '<');
    char* gt = lt ? strchr(lt, '>') : nullptr;
    if (lt && gt) {
      *gt = 0;
      snprintf(s.spotter, sizeof(s.spotter), "%s", lt + 1);
      *lt = 0;
    }
    trim(rest);
    snprintf(s.comment, sizeof(s.comment), "%.31s", rest);
    trim(s.comment);
  }
  for (char* c = s.call; *c; c++) *c = char(toupper((unsigned char)*c));
  return s.kHz > 100 && validCall(s.call);
}

const char* guessMode(const Spot& s) {
  static const char* modes[] = {"FT8", "FT4", "CW", "RTTY", "SSB", "FM", "PSK31", "SSTV", "JT65", "Q65", "MSK144"};
  char up[40];
  snprintf(up, sizeof(up), "%s", s.comment);
  for (char* c = up; *c; c++) *c = char(toupper((unsigned char)*c));
  for (const char* m : modes)
    if (strstr(up, m)) return m;
  if (strstr(up, "USB") || strstr(up, "LSB")) return "SSB";
  if (strstr(up, "PSK")) return "PSK31";
  const double mhz = s.kHz / 1000.0;
  static const double ft8[] = {1.840, 3.573, 5.357, 7.074, 10.136, 14.074, 18.100, 21.074, 24.915, 28.074, 50.313, 144.174};
  for (double f : ft8)
    if (fabs(mhz - f) < 0.0035) return "FT8";
  const bands::Segment* seg = bands::segment(mhz);
  if (seg && !strncmp(seg->en, "CW", 2)) return "CW";
  if (seg && !strncmp(seg->en, "Narrow digital", 14)) return "FT8";
  if (mhz >= 29.5 && mhz < 30) return "FM";
  if (mhz >= 144 && seg && strstr(seg->en, "FM")) return "FM";
  return "SSB";
}

const Spot& List::at(int i) const {
  int k = head_ - 1 - i;
  while (k < 0) k += CAP;
  return s_[k % CAP];
}

void List::add(const Spot& s) {
  for (int i = 0; i < n_; i++) {  // o mesmo DX na mesma frequência: fica só o novo
    int k = head_ - 1 - i;
    while (k < 0) k += CAP;
    Spot& o = s_[k % CAP];
    if (!strcasecmp(o.call, s.call) && fabs(o.kHz - s.kHz) < 1.0) {
      // tira-o e volta a pôr à frente
      for (int j = i; j > 0; j--) {
        int a = head_ - 1 - j, b = head_ - j;
        while (a < 0) a += CAP;
        while (b < 0) b += CAP;
        s_[a % CAP] = s_[b % CAP];
      }
      int h = head_ - 1;
      while (h < 0) h += CAP;
      s_[h % CAP] = s;
      version_++;
      return;
    }
  }
  s_[head_] = s;
  head_ = (head_ + 1) % CAP;
  if (n_ < CAP) n_++;
  version_++;
}

}  // namespace dx
