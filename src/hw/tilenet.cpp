#include "hw/tilenet.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <SD.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>

#include "app/appinfo.h"
#include "hw/storage.h"

namespace tilenet {
namespace {

constexpr const char* NVS_NS = "fd-shared";  // comum a todas as apps
constexpr const char* URL = "https://tile.openstreetmap.org/%d/%u/%u.png";
constexpr const char* UA = "FieldDeck/" FIELDDECK_VERSION " (LILYGO T-Deck; tile cache on SD card)";
constexpr size_t BUF = 192 * 1024;         // o maior mosaico OSM ronda os 100 KB
constexpr uint32_t WANT_TTL_MS = 8000;     // um pedido que não se repete morre
constexpr uint32_t IDLE_OFF_MS = 90000;    // sem pedidos: desliga o Wi-Fi
constexpr uint32_t NO_WIFI_RETRY_MS = 60000;
constexpr uint32_t ERROR_RETRY_MS = 30000;
constexpr int QN = 12;

Prefs g_prefs;

struct Req {
  int8_t z = -1;
  uint32_t x = 0, y = 0;
  uint32_t ms = 0;  // último pedido
};
Req g_q[QN];
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

// Resultado: a tarefa enche e marca ready; o loop grava e limpa.
uint8_t* g_buf = nullptr;
volatile size_t g_len = 0;
volatile bool g_ready = false;
int g_rz = 0;
uint32_t g_rx = 0, g_ry = 0;

volatile State g_state = ST_OFF;
volatile uint32_t g_lastWantMs = 0;
volatile uint32_t g_retryAt = 0;
uint32_t g_saved = 0;
TaskHandle_t g_task = nullptr;

bool takeNewest(Req& out) {
  const uint32_t now = millis();
  bool got = false;
  portENTER_CRITICAL(&g_mux);
  int best = -1;
  for (int i = 0; i < QN; i++) {
    if (g_q[i].z < 0) continue;
    if (now - g_q[i].ms > WANT_TTL_MS) { g_q[i].z = -1; continue; }  // já não está no ecrã
    if (best < 0 || int32_t(g_q[i].ms - g_q[best].ms) > 0) best = i;
  }
  if (best >= 0) {
    out = g_q[best];
    g_q[best].z = -1;
    got = true;
  }
  portEXIT_CRITICAL(&g_mux);
  return got;
}

void wifiOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool wifiUp() {
  if (WiFi.status() == WL_CONNECTED) return true;
  g_state = ST_CONNECTING;
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);
  WiFi.begin(g_prefs.ssid, g_prefs.pass);
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) vTaskDelay(pdMS_TO_TICKS(100));
  if (WiFi.status() == WL_CONNECTED) return true;
  wifiOff();
  return false;
}

// Descarrega um mosaico para g_buf. Mantém a ligação TLS aberta entre pedidos
// (o aperto de mão demora mais do que o mosaico).
WiFiClientSecure* g_tls = nullptr;
HTTPClient* g_http = nullptr;

long fetch(int z, uint32_t x, uint32_t y) {
  if (!g_tls) {
    g_tls = new WiFiClientSecure();
    g_tls->setInsecure();  // dados públicos; o conteúdo é uma imagem que só se desenha
    g_http = new HTTPClient();
    g_http->setReuse(true);
    g_http->setUserAgent(UA);
    g_http->setTimeout(10000);
  }
  char url[80];
  snprintf(url, sizeof(url), URL, z, unsigned(x), unsigned(y));
  if (!g_http->begin(*g_tls, url)) return -1;
  const int code = g_http->GET();
  if (code != HTTP_CODE_OK) {
    g_http->end();
    return code == 404 ? 0 : -1;  // 404: não existe (fora do mapa); o resto é falha
  }
  const long total = g_http->getSize();
  if (total <= 0 || size_t(total) > BUF) {
    g_http->end();
    return total > 0 ? 0 : -1;
  }
  WiFiClient* s = g_http->getStreamPtr();
  size_t n = 0;
  uint32_t last = millis();
  while (n < size_t(total) && millis() - last < 8000) {
    const int avail = s->available();
    if (avail > 0) {
      n += s->readBytes(g_buf + n, min(size_t(avail), size_t(total) - n));
      last = millis();
    } else {
      if (!g_http->connected()) break;
      vTaskDelay(pdMS_TO_TICKS(2));
    }
  }
  g_http->end();
  return n == size_t(total) ? long(n) : -1;
}

void dropTls() {
  if (g_http) { g_http->end(); delete g_http; g_http = nullptr; }
  if (g_tls) { g_tls->stop(); delete g_tls; g_tls = nullptr; }
}

void task(void*) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(50));
    const uint32_t now = millis();
    const bool wanted = g_prefs.online && g_prefs.ssid[0];
    if (!wanted || now - g_lastWantMs > IDLE_OFF_MS) {
      if (WiFi.getMode() != WIFI_OFF) { dropTls(); wifiOff(); }
      g_state = wanted ? ST_IDLE : ST_OFF;
      continue;
    }
    if (g_ready) continue;  // o loop ainda não gravou o anterior
    if (int32_t(now - g_retryAt) < 0) continue;
    Req r;
    if (!takeNewest(r)) {
      if (g_state == ST_FETCHING || g_state == ST_CONNECTING) g_state = ST_IDLE;
      continue;
    }
    if (!wifiUp()) {
      g_state = ST_NO_WIFI;
      g_retryAt = millis() + NO_WIFI_RETRY_MS;
      continue;
    }
    g_state = ST_FETCHING;
    const long n = fetch(r.z, r.x, r.y);
    if (n < 0) {
      dropTls();
      g_state = ST_ERROR;
      g_retryAt = millis() + ERROR_RETRY_MS;
      continue;
    }
    if (n == 0) continue;
    g_rz = r.z;
    g_rx = r.x;
    g_ry = r.y;
    g_len = size_t(n);
    g_ready = true;
  }
}

void startTask() {
  if (g_task) return;
  if (!g_buf) g_buf = (uint8_t*)heap_caps_malloc(BUF, MALLOC_CAP_SPIRAM);
  if (!g_buf) return;
  // núcleo 0, com o Wi-Fi; o loop (interface e LoRa) fica no 1
  xTaskCreatePinnedToCore(task, "tilenet", 10240, nullptr, 1, &g_task, 0);
}

bool mkdirs(const char* path) {  // cria as pastas de um caminho de ficheiro
  char p[64];
  snprintf(p, sizeof(p), "%s", path);
  for (char* s = p + 1; *s; s++) {
    if (*s != '/') continue;
    *s = 0;
    if (!SD.exists(p) && !SD.mkdir(p)) return false;
    *s = '/';
  }
  return true;
}

}  // namespace

Prefs& prefs() { return g_prefs; }

void loadPrefs() {
  Preferences p;
  if (!p.begin(NVS_NS, true)) return;
  g_prefs.online = p.getBool("map_online", false);
  g_prefs.style = p.getUChar("map_style", STYLE_DARK) ? STYLE_LIGHT : STYLE_DARK;
  p.getString("wifi_ssid", g_prefs.ssid, sizeof(g_prefs.ssid));
  p.getString("wifi_pass", g_prefs.pass, sizeof(g_prefs.pass));
  p.end();
}

void savePrefs() {
  Preferences p;
  if (!p.begin(NVS_NS, false)) return;
  p.putBool("map_online", g_prefs.online);
  p.putUChar("map_style", g_prefs.style);
  p.putString("wifi_ssid", g_prefs.ssid);
  p.putString("wifi_pass", g_prefs.pass);
  p.end();
  g_retryAt = 0;  // rede nova: tenta já
}

State state() { return active() ? g_state : ST_OFF; }

const char* stateText(bool en) {
  static char b[40];
  const State s = state();
  if (s == ST_FETCHING || (s == ST_IDLE && pending())) {
    snprintf(b, sizeof(b), "%s (%d)", en ? "downloading" : "a descarregar", pending() + 1);
    return b;
  }
  return stateTextOf(s, en);
}

bool active() { return g_prefs.online && g_prefs.ssid[0]; }

void want(int z, uint32_t x, uint32_t y) {
  if (!active() || z < 1 || z > 19) return;
  startTask();
  const uint32_t now = millis();
  g_lastWantMs = now;
  portENTER_CRITICAL(&g_mux);
  int slot = -1, oldest = 0;
  for (int i = 0; i < QN; i++) {
    if (g_q[i].z == z && g_q[i].x == x && g_q[i].y == y) { slot = i; break; }
    if (g_q[i].z < 0 && slot < 0) slot = i;
    if (int32_t(g_q[i].ms - g_q[oldest].ms) < 0) oldest = i;
  }
  if (slot < 0) slot = oldest;  // cheio: o pedido mais antigo sai
  g_q[slot].z = int8_t(z);
  g_q[slot].x = x;
  g_q[slot].y = y;
  g_q[slot].ms = now;
  portEXIT_CRITICAL(&g_mux);
}

int pending() {
  const uint32_t now = millis();
  int n = 0;
  portENTER_CRITICAL(&g_mux);
  for (int i = 0; i < QN; i++)
    if (g_q[i].z >= 0 && now - g_q[i].ms <= WANT_TTL_MS) n++;
  portEXIT_CRITICAL(&g_mux);
  return n;
}

bool poll(int& z, uint32_t& x, uint32_t& y) {
  if (!g_ready) return false;
  char path[64];
  snprintf(path, sizeof(path), MD_TILES_DIR "/%d/%u/%u.png", g_rz, unsigned(g_rx), unsigned(g_ry));
  bool ok = storage::ok() && mkdirs(path) && storage::writeFile(path, g_buf, g_len);
  z = g_rz;
  x = g_rx;
  y = g_ry;
  g_ready = false;
  if (ok) g_saved++;
  return ok;
}

uint32_t savedThisSession() { return g_saved; }

}  // namespace tilenet
