// chunked.h — desfaz o "Transfer-Encoding: chunked" de uma resposta HTTP.
//
// O HTTPClient do ESP32 não o desfaz quando se lê o corpo pelo stream: cada
// bloco vem precedido do tamanho em hexadecimal ("4000\r\n…\r\n"), o que
// estraga o JSON. Portátil (testa-se no PC).
#pragma once
#include <stddef.h>
#include <string.h>

namespace http {

// Junta os blocos no próprio buffer e devolve o tamanho do corpo; termina-o
// com 0 se houver espaço. Um último bloco cortado fica até onde chegou.
inline size_t dechunk(char* b, size_t n) {
  size_t r = 0, w = 0;
  while (r < n) {
    size_t len = 0, digits = 0;
    while (r < n) {
      const char c = b[r];
      int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
      if (v < 0) break;
      len = len * 16 + size_t(v);
      digits++;
      r++;
    }
    if (!digits) break;
    while (r < n && b[r] != '\n') r++;  // extensões e CRLF
    r++;
    if (len == 0 || r > n) break;      // último bloco
    if (len > n - r) len = n - r;
    memmove(b + w, b + r, len);
    w += len;
    r += len;
    if (r < n && b[r] == '\r') r++;
    if (r < n && b[r] == '\n') r++;
  }
  if (w < n) b[w] = 0;
  return w;
}

}  // namespace http
