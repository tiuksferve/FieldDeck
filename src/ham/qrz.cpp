#include "ham/qrz.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

namespace qrz {
namespace {

bool encode(const char* s, char* out, size_t cap, size_t& at) {
  static const char* hex = "0123456789ABCDEF";
  for (; *s; s++) {
    const unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      if (at + 1 >= cap) return false;
      out[at++] = char(c);
    } else {
      if (at + 3 >= cap) return false;
      out[at++] = '%';
      out[at++] = hex[c >> 4];
      out[at++] = hex[c & 15];
    }
  }
  out[at] = 0;
  return true;
}

// Valor de "NOME=…" (até ao próximo &), descodificado de %XX e +.
bool value(const char* resp, const char* name, char* out, size_t cap) {
  const size_t n = strlen(name);
  for (const char* p = resp; p && *p;) {
    if (!strncasecmp(p, name, n) && p[n] == '=') {
      p += n + 1;
      size_t o = 0;
      while (*p && *p != '&' && *p != '\r' && *p != '\n' && o + 1 < cap) {
        char c = *p++;
        if (c == '+') c = ' ';
        else if (c == '%' && isxdigit((unsigned char)p[0]) && isxdigit((unsigned char)p[1])) {
          char h[3] = {p[0], p[1], 0};
          unsigned v;
          sscanf(h, "%x", &v);
          c = char(v);
          p += 2;
        }
        out[o++] = c;
      }
      out[o] = 0;
      return true;
    }
    p = strchr(p, '&');
    if (p) p++;
  }
  if (cap) out[0] = 0;
  return false;
}

}  // namespace

size_t insertBody(const char* key, const char* adifRecord, char* out, size_t cap) {
  size_t at = 0;
  if (cap < 32) return 0;
  out[0] = 0;
  auto lit = [&](const char* s) {
    const size_t n = strlen(s);
    if (at + n >= cap) return false;
    memcpy(out + at, s, n + 1);
    at += n;
    return true;
  };
  if (!lit("KEY=") || !encode(key, out, cap, at) || !lit("&ACTION=INSERT&ADIF=") || !encode(adifRecord, out, cap, at))
    return 0;
  return at;
}

Result parse(const char* resp, char* reason, size_t cap) {
  char result[16];
  value(resp, "REASON", reason, cap);
  if (!value(resp, "RESULT", result, sizeof(result))) return Q_FAIL;
  if (!strcasecmp(result, "OK") || !strcasecmp(result, "REPLACE")) return Q_OK;
  if (!strcasecmp(result, "AUTH")) return Q_AUTH;
  char low[96];
  snprintf(low, sizeof(low), "%s", reason);
  for (char* c = low; *c; c++) *c = char(tolower((unsigned char)*c));
  if (strstr(low, "duplicate")) return Q_DUPLICATE;
  if (strstr(low, "invalid api key") || strstr(low, "access denied")) return Q_AUTH;
  return Q_FAIL;
}

}  // namespace qrz
