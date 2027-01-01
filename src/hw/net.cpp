#include "hw/net.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <sys/time.h>
#include <time.h>

#include "app/appinfo.h"
#include "hw/chunked.h"
#include "hw/clock.h"

namespace net {
namespace {

char g_ssid[33] = "";
char g_pass[65] = "";
bool g_en = true;
WiFiClient g_tcp;

void setErr(char* err, size_t cap, const char* s) {
  if (err && cap) snprintf(err, cap, "%s", s);
}

const char* UA = "FieldDeck-Radio/" FIELDDECK_VERSION " (T-Deck)";

}  // namespace

void configure(const char* ssid, const char* pass, bool english) {
  g_en = english;
  snprintf(g_ssid, sizeof(g_ssid), "%s", ssid ? ssid : "");
  snprintf(g_pass, sizeof(g_pass), "%s", pass ? pass : "");
}

bool configured() { return g_ssid[0] != 0; }

bool up() { return WiFi.status() == WL_CONNECTED; }

bool connect(uint32_t timeoutMs, void (*tick)()) {
  if (!configured()) return false;
  if (up()) return true;
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);
  WiFi.begin(g_ssid, g_pass);
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) {
    if (tick) tick();
    delay(100);
  }
  if (!up()) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    return false;
  }
  return true;
}

void disconnect() {
  tcpClose();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

int rssi() { return up() ? WiFi.RSSI() : 0; }

void localIp(char* out, size_t cap) {
  if (!up()) { snprintf(out, cap, "-"); return; }
  snprintf(out, cap, "%s", WiFi.localIP().toString().c_str());
}

long get(const char* url, char* buf, size_t cap, char* err, size_t errCap, const char* ca) {
  if (!up()) { setErr(err, errCap, g_en ? "no Wi-Fi" : "sem Wi-Fi"); return -1; }
  WiFiClientSecure tls;
  WiFiClient plain;
  const bool https = !strncmp(url, "https://", 8);
  if (https) {
    if (ca) tls.setCACert(ca);
    else tls.setInsecure();
  }
  HTTPClient http;
  http.setUserAgent(UA);
  http.setTimeout(15000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  // HTTP/1.0: o servidor não pode responder em blocos ("chunked"), que o
  // stream do HTTPClient entrega por desfazer (repetidores.rep.pt fá-lo).
  http.useHTTP10(true);
  static const char* keys[] = {"Transfer-Encoding"};
  http.collectHeaders(keys, 1);
  if (!(https ? http.begin(tls, url) : http.begin(plain, url))) { setErr(err, errCap, g_en ? "invalid URL" : "URL inv\xC3\xA1lido"); return -1; }
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    char m[48];
    if (code < 0) snprintf(m, sizeof(m), "%s", http.errorToString(code).c_str());
    else snprintf(m, sizeof(m), "HTTP %d", code);
    setErr(err, errCap, m);
    http.end();
    return -1;
  }
  WiFiClient* s = http.getStreamPtr();
  long total = http.getSize();  // -1 = sem tamanho (chunked)
  size_t n = 0;
  uint32_t last = millis();
  // Lê até ao fim (o servidor fecha) ou ao tamanho dito; o que já chegou ao
  // buffer da ligação conta mesmo depois de ela fechar.
  while ((http.connected() || s->available()) && (total < 0 || long(n) < total) && n + 1 < cap) {
    const size_t avail = s->available();
    if (avail) {
      const size_t want = avail < cap - 1 - n ? avail : cap - 1 - n;
      n += s->readBytes(buf + n, want);
      last = millis();
    } else {
      if (millis() - last > 10000) break;
      delay(2);
    }
  }
  buf[n] = 0;
  const bool chunked = http.header("Transfer-Encoding").indexOf("chunked") >= 0;
  http.end();
  if (chunked) n = http::dechunk(buf, n);
  if (n + 1 >= cap && (total < 0 || long(n) < total)) { setErr(err, errCap, g_en ? "reply too large" : "resposta grande demais"); return -1; }
  if (total > 0 && long(n) < total) { setErr(err, errCap, g_en ? "connection lost" : "liga\xC3\xA7\xC3\xA3o interrompida"); return -1; }
  return long(n);
}

int post(const char* url, const char* body, const char* ca, char* resp, size_t cap, char* err, size_t errCap) {
  if (!up()) { setErr(err, errCap, g_en ? "no Wi-Fi" : "sem Wi-Fi"); return -1; }
  WiFiClientSecure tls;
  tls.setCACert(ca);
  HTTPClient http;
  http.setUserAgent(UA);
  http.setTimeout(15000);
  if (!http.begin(tls, url)) { setErr(err, errCap, g_en ? "invalid URL" : "URL inv\xC3\xA1lido"); return -1; }
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  const int code = http.POST((uint8_t*)body, strlen(body));
  if (code <= 0) {
    setErr(err, errCap, http.errorToString(code).c_str());
    http.end();
    return -1;
  }
  const String r = http.getString();
  snprintf(resp, cap, "%s", r.c_str());
  http.end();
  return code;
}

bool syncTime(uint32_t timeoutMs) {
  if (!up()) return false;
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  const uint32_t t0 = millis();
  struct tm t;
  while (millis() - t0 < timeoutMs) {
    if (getLocalTime(&t, 200) && time(nullptr) > 1700000000) {
      clk::markTrusted();
      return true;
    }
  }
  return false;
}

bool tcpOpen(const char* host, uint16_t port, uint32_t timeoutMs) {
  if (!up()) return false;
  g_tcp.stop();
  g_tcp.setTimeout(timeoutMs / 1000 ? timeoutMs / 1000 : 1);
  return g_tcp.connect(host, port, int32_t(timeoutMs));
}

void tcpClose() { g_tcp.stop(); }
bool tcpConnected() { return g_tcp.connected(); }

int tcpRead(char* buf, size_t cap) {
  if (!g_tcp.connected() && !g_tcp.available()) return -1;
  const int avail = g_tcp.available();
  if (avail <= 0) return 0;
  const size_t want = size_t(avail) < cap ? size_t(avail) : cap;
  return g_tcp.read((uint8_t*)buf, want);
}

bool tcpWrite(const char* s) { return g_tcp.connected() && g_tcp.print(s) == strlen(s); }

}  // namespace net
