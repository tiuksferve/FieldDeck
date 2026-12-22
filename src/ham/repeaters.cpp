#include "ham/repeaters.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace rpt {
namespace {

// Copia sem ";" nem mudanças de linha (separadores do CSV) e sem cortar UTF-8.
void copyClean(char* dst, size_t cap, const char* src) {
  size_t o = 0;
  while (*src) {
    const uint8_t c = uint8_t(*src);
    const size_t len = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (o + len >= cap) break;
    size_t k = 0;
    while (k < len && src[k]) k++;
    if (k < len) break;  // sequência incompleta no fim
    if (len == 1) dst[o] = (c == ';' || c == '\n' || c == '\r' || c == '\t') ? ' ' : char(c);
    else memcpy(dst + o, src, len);
    o += len;
    src += len;
  }
  dst[o] = 0;
  while (o && dst[o - 1] == ' ') dst[--o] = 0;
}

// Leitor JSON mínimo para uma lista de objectos planos.
struct Json {
  const char* p;
  const char* end;
  void ws() {
    while (p < end && isspace((unsigned char)*p)) p++;
  }
  bool eat(char c) {
    ws();
    if (p < end && *p == c) { p++; return true; }
    return false;
  }
  // Lê uma string para out (UTF-8, \uXXXX incluído).
  bool str(char* out, size_t cap) {
    ws();
    if (p >= end || *p != '"') return false;
    p++;
    size_t o = 0;
    auto put = [&](uint32_t cp) {
      char b[4];
      int n;
      if (cp < 0x80) { b[0] = char(cp); n = 1; }
      else if (cp < 0x800) { b[0] = char(0xC0 | (cp >> 6)); b[1] = char(0x80 | (cp & 0x3F)); n = 2; }
      else if (cp < 0x10000) {
        b[0] = char(0xE0 | (cp >> 12)); b[1] = char(0x80 | ((cp >> 6) & 0x3F)); b[2] = char(0x80 | (cp & 0x3F)); n = 3;
      } else {
        b[0] = char(0xF0 | (cp >> 18)); b[1] = char(0x80 | ((cp >> 12) & 0x3F));
        b[2] = char(0x80 | ((cp >> 6) & 0x3F)); b[3] = char(0x80 | (cp & 0x3F)); n = 4;
      }
      if (o + size_t(n) < cap) { memcpy(out + o, b, size_t(n)); o += size_t(n); }
    };
    auto hex4 = [&](uint32_t& v) {
      if (end - p < 4) return false;
      v = 0;
      for (int i = 0; i < 4; i++) {
        const char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= uint32_t(c - '0');
        else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10);
        else return false;
      }
      p += 4;
      return true;
    };
    while (p < end && *p != '"') {
      if (*p == '\\' && p + 1 < end) {
        p++;
        const char e = *p++;
        switch (e) {
          case 'n': put('\n'); break;
          case 't': put('\t'); break;
          case 'r': put('\r'); break;
          case 'b': case 'f': break;
          case 'u': {
            uint32_t cp;
            if (!hex4(cp)) return false;
            if (cp >= 0xD800 && cp < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
              p += 2;
              uint32_t lo;
              if (!hex4(lo)) return false;
              cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            }
            put(cp);
            break;
          }
          default: put(uint8_t(e)); break;
        }
      } else {
        if (o + 1 < cap) out[o++] = *p;
        p++;
      }
    }
    if (p >= end) return false;
    p++;
    out[o] = 0;
    return true;
  }
  // Valor qualquer: string, número, true/false/null. Texto em out.
  bool value(char* out, size_t cap, bool& isNull) {
    ws();
    isNull = false;
    if (p >= end) return false;
    if (*p == '"') return str(out, cap);
    if (*p == '{' || *p == '[') return false;  // não esperado aqui
    size_t o = 0;
    while (p < end && *p != ',' && *p != '}' && *p != ']' && !isspace((unsigned char)*p)) {
      if (o + 1 < cap) out[o++] = *p;
      p++;
    }
    out[o] = 0;
    isNull = !strcmp(out, "null");
    return o > 0;
  }
};

bool yes(const char* v) { return !strcasecmp(v, "Yes") || !strcasecmp(v, "true") || !strcmp(v, "1"); }

}  // namespace

const char* modeName(int bit) {
  static const char* n[] = {"FM", "DMR", "D-STAR", "C4FM", "NXDN", "P25", "M17", "TETRA"};
  return bit >= 0 && bit < MODE_COUNT ? n[bit] : "?";
}

int parseRepJson(const char* json, size_t len, Repeater* out, int cap) {
  Json j{json, json + len};
  if (!j.eat('[')) return 0;
  int n = 0;
  char key[48], val[160];
  while (n < cap) {
    if (!j.eat('{')) break;
    Repeater r;
    bool any = false;
    if (!j.eat('}')) {
      for (;;) {
        bool isNull;
        if (!j.str(key, sizeof(key)) || !j.eat(':') || !j.value(val, sizeof(val), isNull)) return n;
        if (!isNull) {
          any = true;
          if (!strcmp(key, "Callsign")) copyClean(r.call, sizeof(r.call), val);
          else if (!strcmp(key, "Frequency")) r.outMHz = float(atof(val));
          else if (!strcmp(key, "Input Freq")) r.inMHz = float(atof(val));
          else if (!strcmp(key, "PL")) r.pl = !strcasecmp(val, "Restricted") ? -1.0f : float(atof(val));
          else if (!strcmp(key, "Nearest City")) copyClean(r.city, sizeof(r.city), val);
          else if (!strcmp(key, "Landmark")) copyClean(r.site, sizeof(r.site), val);
          else if (!strcmp(key, "Lat")) r.latE7 = int32_t(lround(atof(val) * 1e7));
          else if (!strcmp(key, "Long")) r.lonE7 = int32_t(lround(atof(val) * 1e7));
          else if (!strcmp(key, "Operational Status")) r.onAir = strcasecmp(val, "Off-air") != 0;
          else if (!strcmp(key, "FM Analog")) { if (yes(val)) r.modes |= M_FM; }
          else if (!strcmp(key, "DMR")) { if (yes(val)) r.modes |= M_DMR; }
          else if (!strcmp(key, "DMR Color Code")) r.dmrCC = uint8_t(atoi(val));
          else if (!strcmp(key, "D-Star")) { if (yes(val)) r.modes |= M_DSTAR; }
          else if (!strcmp(key, "System Fusion")) { if (yes(val)) r.modes |= M_C4FM; }
          else if (!strcmp(key, "NXDN")) { if (yes(val)) r.modes |= M_NXDN; }
          else if (!strcmp(key, "APCO P-25")) { if (yes(val)) r.modes |= M_P25; }
          else if (!strcmp(key, "M17")) { if (yes(val)) r.modes |= M_M17; }
          else if (!strcmp(key, "Tetra")) { if (yes(val)) r.modes |= M_TETRA; }
          else if (!strcmp(key, "Emergency Power") || !strcmp(key, "emergency_agreement")) {
            if (yes(val)) r.emergency = true;
          } else if (!strcmp(key, "Last Update")) copyClean(r.updated, sizeof(r.updated), val);
        }
        if (j.eat(',')) continue;
        if (j.eat('}')) break;
        return n;
      }
    }
    if (any && r.call[0] && r.outMHz > 0) out[n++] = r;
    if (!j.eat(',')) break;
  }
  return n;
}

const char* const CSV_HEADER = "call;out_mhz;in_mhz;pl;modes;cc;on_air;emerg;lat;lon;city;site;updated";

size_t toCsv(const Repeater& r, char* out, size_t cap) {
  const int n = snprintf(out, cap, "%s;%.5f;%.5f;%.1f;%u;%u;%d;%d;%.6f;%.6f;%s;%s;%s", r.call, double(r.outMHz),
                         double(r.inMHz), double(r.pl), r.modes, r.dmrCC, r.onAir ? 1 : 0, r.emergency ? 1 : 0, r.lat(),
                         r.lon(), r.city, r.site, r.updated);
  return n < 0 ? 0 : size_t(n) < cap ? size_t(n) : cap - 1;
}

bool fromCsv(const char* line, Repeater& r) {
  if (!line || !line[0] || !strncmp(line, "call;", 5) || line[0] == '#') return false;
  char buf[256];
  snprintf(buf, sizeof(buf), "%s", line);
  char* f[13] = {};
  int n = 0;
  char* p = buf;
  while (n < 13) {
    f[n++] = p;
    char* e = strchr(p, ';');
    if (!e) break;
    *e = 0;
    p = e + 1;
  }
  if (n < 10) return false;
  for (int i = 0; i < n; i++) {  // fim de linha
    char* c = f[i] + strlen(f[i]);
    while (c > f[i] && (c[-1] == '\r' || c[-1] == '\n')) *--c = 0;
  }
  r = Repeater();
  copyClean(r.call, sizeof(r.call), f[0]);
  r.outMHz = float(atof(f[1]));
  r.inMHz = float(atof(f[2]));
  r.pl = float(atof(f[3]));
  r.modes = uint8_t(atoi(f[4]));
  r.dmrCC = uint8_t(atoi(f[5]));
  r.onAir = atoi(f[6]) != 0;
  r.emergency = atoi(f[7]) != 0;
  r.latE7 = int32_t(lround(atof(f[8]) * 1e7));
  r.lonE7 = int32_t(lround(atof(f[9]) * 1e7));
  if (n > 10) copyClean(r.city, sizeof(r.city), f[10]);
  if (n > 11) copyClean(r.site, sizeof(r.site), f[11]);
  if (n > 12) copyClean(r.updated, sizeof(r.updated), f[12]);
  return r.call[0] && r.outMHz > 0;
}

}  // namespace rpt
