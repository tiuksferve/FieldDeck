// ui.cpp — os ecrãs do MeshDeck no T-Deck.
//
// Separadores (trackball ← →, ou Alt+número): Nós · Mensagens · Mapa ·
// Navegação · Traceroute · Métricas · Automações · Sniffer · Configuração.
// ↑ ↓ escolhe, clique abre/confirma, Backspace volta atrás.
#include "ui/ui.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app/config.h"
#include "app/platform.h"
#include "hw/gps.h"
#include "hw/power.h"
#include "ui/display.h"

namespace ui {

// ── aparência ───────────────────────────────────────────────────────────────
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
static constexpr uint16_t C_BG = rgb(15, 18, 22);
static constexpr uint16_t C_PANEL = rgb(28, 33, 41);
static constexpr uint16_t C_LINE = rgb(48, 56, 68);
static constexpr uint16_t C_TEXT = rgb(230, 233, 238);
static constexpr uint16_t C_DIM = rgb(138, 148, 163);
static constexpr uint16_t C_ACCENT = rgb(103, 234, 148);  // verde Meshtastic
static constexpr uint16_t C_BLUE = rgb(74, 163, 255);
static constexpr uint16_t C_GOLD = rgb(245, 197, 66);
static constexpr uint16_t C_RED = rgb(255, 92, 92);
static constexpr uint16_t C_ORANGE = rgb(255, 169, 77);
static constexpr uint16_t C_CYAN = rgb(77, 216, 230);
static constexpr uint16_t C_PURPLE = rgb(180, 140, 255);
static constexpr uint16_t C_SEL = rgb(36, 64, 52);
static constexpr uint16_t C_MINE = rgb(30, 58, 92);

static const lgfx::IFont* const F_SMALL = &fonts::efontJA_10;
static const lgfx::IFont* const F_BODY = &fonts::efontJA_12;
static const lgfx::IFont* const F_TITLE = &fonts::efontJA_16;
static const lgfx::IFont* const F_BIG = &fonts::FreeSansBold18pt7b;

static constexpr int W = TFT_W, H = TFT_H;
static constexpr int TOP = 18, BOTTOM = H - 14;  // área útil: TOP … BOTTOM
static constexpr int ROW = 15;

#define L(pt, en) (config::get().lang ? (en) : (pt))

static LGFX_TDeck tft;
static LGFX_Sprite cv(&tft);
static Deps D;

enum Tab : uint8_t { T_NODES, T_MSGS, T_MAP, T_NAV, T_TRACE, T_METRICS, T_BOT, T_SNIFFER, T_CONFIG, T_COUNT };
static const char* tabName(int t) {
  static const char* pt[] = {"N\xC3\xB3s", "Mensagens", "Mapa", "Navega\xC3\xA7\xC3\xA3o", "Traceroute",
                             "M\xC3\xA9tricas", "Automa\xC3\xA7\xC3\xB5" "es", "Sniffer", "Configura\xC3\xA7\xC3\xA3o"};
  static const char* en[] = {"Nodes", "Messages", "Map", "Navigation", "Traceroute",
                             "Metrics", "Automations", "Sniffer", "Settings"};
  return (config::get().lang ? en : pt)[t];
}

// ── estado ──────────────────────────────────────────────────────────────────
static Tab tab = T_NODES;
static bool dirty = true;
static uint32_t lastDraw = 0;
static bool screenOn = true;
static char toastText[64] = "";
static uint32_t toastUntil = 0;
static uint32_t focusNode = 0;  // nó escolhido: navegação, traceroute, mapa

// Nós
static int nodeSel = 0, nodeTop = 0;
static NodeDB::Sort nodeSort = NodeDB::BY_LAST_HEARD;
static bool nodeDetail = false;
static int nodeMenuSel = 0;
static uint16_t nodeOrder[MAX_NODES];
static size_t nodeOrderN = 0;

// Mensagens
static bool inChat = false;
static int convSel = 0;
static ConvKey chatKey;
static char compose[MAX_TEXT] = "";
static int msgSel = -1;  // -1 = nenhuma; 0 = a mais recente da conversa
static uint32_t replyTo = 0;

// Mapa
static float mapKmPerPx = 0;  // 0 = automático

// Métricas
static int metricsPage = 0;
static constexpr int METRICS_PAGES = 8;

// Automações / Configuração / Sniffer
static int botSel = 0, botTop = 0;
static int cfgSel = 0, cfgTop = 0;
static bool editing = false;
static char editBuf[AUTO_TPL_LEN + 30] = "";
static int snifSel = 0;
static bool snifDetail = false;
static int navSel = 0;

// ── utilidades ──────────────────────────────────────────────────────────────

static uint32_t localEpoch() {
  uint32_t e = platform::epoch();
  return e ? e + platform::tzOffsetMin() * 60 : 0;
}

static void fmtClock(uint32_t localEp, char* out, size_t cap, bool withDate = false) {
  if (!localEp) { snprintf(out, cap, "--:--"); return; }
  time_t t = time_t(localEp);
  struct tm tmv;
  gmtime_r(&t, &tmv);
  strftime(out, cap, withDate ? "%d/%m %H:%M" : "%H:%M", &tmv);
}

static void fmtAge(uint32_t ageMs, char* out, size_t cap) {
  uint32_t s = ageMs / 1000;
  if (s < 60) snprintf(out, cap, "%s", L("agora", "now"));
  else if (s < 3600) snprintf(out, cap, "%um", unsigned(s / 60));
  else if (s < 86400) snprintf(out, cap, "%uh", unsigned(s / 3600));
  else snprintf(out, cap, "%ud", unsigned(s / 86400));
}

static void fmtDist(double km, char* out, size_t cap) {
  if (km < 1) snprintf(out, cap, "%.0f m", km * 1000);
  else if (km < 100) snprintf(out, cap, "%.1f km", km);
  else snprintf(out, cap, "%.0f km", km);
}

static uint16_t freshColor(uint32_t ageMs) {
  if (ageMs < 15UL * 60000) return C_ACCENT;
  if (ageMs < 2UL * 3600000) return C_GOLD;
  return C_DIM;
}

static uint16_t snrColor(float snr) {
  if (snr >= 0) return C_ACCENT;
  if (snr >= -7) return C_GOLD;
  if (snr >= -13) return C_ORANGE;
  return C_RED;
}

static const char* nodeLabel(uint32_t num) {
  const Node* n = D.nodes->get(num);
  if (n) return n->label();
  static char buf[10];
  snprintf(buf, sizeof(buf), "%04x", unsigned(num & 0xFFFF));
  return buf;
}

static const char* nodeLong(uint32_t num) {
  const Node* n = D.nodes->get(num);
  if (n && n->longName[0]) return n->longName;
  static char buf[12];
  mesh::nodeIdString(num, buf);
  return buf;
}

static bool isFav(uint32_t num) { return config::get().isFavorite(num); }

// O efont não tem emoji: tira-os (e os selectores de variação) para mostrar.
static void displayText(const char* in, char* out, size_t cap) {
  size_t o = 0;
  const uint8_t* p = (const uint8_t*)in;
  while (*p && o + 4 < cap) {
    uint32_t cp;
    int n;
    if (*p < 0x80) { cp = *p; n = 1; }
    else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; n = 2; }
    else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; n = 3; }
    else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; n = 4; }
    else { p++; continue; }
    for (int i = 1; i < n; i++) {
      if ((p[i] & 0xC0) != 0x80) { n = i; cp = '?'; break; }
      cp = (cp << 6) | (p[i] & 0x3F);
    }
    bool drop = cp >= 0x1F000 || (cp >= 0x2600 && cp <= 0x27BF) || cp == 0xFE0F || cp == 0x200D || cp == '\r';
    if (!drop) {
      if (cp == '\n' || cp == '\t') out[o++] = ' ';
      else for (int i = 0; i < n; i++) out[o++] = char(p[i]);
    }
    p += n;
  }
  out[o] = 0;
  // espaço inicial deixado por um emoji retirado
  size_t lead = 0;
  while (out[lead] == ' ') lead++;
  if (lead) memmove(out, out + lead, strlen(out + lead) + 1);
}

static void txt(int x, int y, const char* s, uint16_t color, const lgfx::IFont* f = F_BODY,
                textdatum_t datum = textdatum_t::top_left) {
  cv.setFont(f);
  cv.setTextDatum(datum);
  cv.setTextColor(color);
  cv.drawString(s, x, y);
}

static int txtW(const char* s, const lgfx::IFont* f = F_BODY) {
  cv.setFont(f);
  return cv.textWidth(s);
}

// Corta com "…" para caber em maxW.
static void fit(const char* in, int maxW, char* out, size_t cap, const lgfx::IFont* f = F_BODY) {
  char clean[256];
  displayText(in, clean, sizeof(clean));
  snprintf(out, cap, "%s", clean);
  if (txtW(out, f) <= maxW) return;
  size_t n = strlen(out);
  while (n > 0) {
    n--;
    while (n > 0 && (uint8_t(out[n]) & 0xC0) == 0x80) n--;
    out[n] = 0;
    char tmp[260];
    snprintf(tmp, sizeof(tmp), "%s\xE2\x80\xA6", out);
    if (txtW(tmp, f) <= maxW) { snprintf(out, cap, "%s", tmp); return; }
  }
}

// Quebra de linhas por palavras (UTF-8). Devolve o número de linhas.
static int wrap(const char* in, int maxW, char lines[][120], int maxLines, const lgfx::IFont* f = F_BODY) {
  char clean[300];
  displayText(in, clean, sizeof(clean));
  cv.setFont(f);
  int nl = 0;
  const char* p = clean;
  while (*p && nl < maxLines) {
    char line[120] = "";
    size_t len = 0;
    const char* lastBreak = nullptr;
    size_t lenAtBreak = 0;
    const char* q = p;
    while (*q) {
      int n = 1;
      uint8_t c = uint8_t(*q);
      if (c >= 0xF0) n = 4; else if (c >= 0xE0) n = 3; else if (c >= 0xC0) n = 2;
      if (len + n >= sizeof(line) - 1) break;
      memcpy(line + len, q, n);
      line[len + n] = 0;
      if (cv.textWidth(line) > maxW) { line[len] = 0; break; }
      if (*q == ' ') { lastBreak = q; lenAtBreak = len; }
      len += n;
      q += n;
    }
    if (*q && lastBreak && lastBreak > p) {
      line[lenAtBreak] = 0;
      q = lastBreak + 1;
    }
    if (q == p) q += 1;  // carácter mais largo que a linha: evita ciclo
    snprintf(lines[nl++], 120, "%s", line);
    p = q;
  }
  return nl;
}

void toast(const char* text) {
  snprintf(toastText, sizeof(toastText), "%s", text);
  toastUntil = millis() + 2500;
  dirty = true;
}

// Ciclo de acentos: o teclado do T-Deck só escreve ASCII.
static bool cycleAccent(char* buf, size_t cap) {
  static const char* const groups[] = {
      "a\xC3\xA1\xC3\xA0\xC3\xA2\xC3\xA3", "e\xC3\xA9\xC3\xAA", "i\xC3\xAD", "o\xC3\xB3\xC3\xB4\xC3\xB5", "u\xC3\xBA\xC3\xBC",
      "c\xC3\xA7", "n\xC3\xB1", "A\xC3\x81\xC3\x80\xC3\x82\xC3\x83", "E\xC3\x89\xC3\x8A", "I\xC3\x8D",
      "O\xC3\x93\xC3\x94\xC3\x95", "U\xC3\x9A", "C\xC3\x87", "?\xC2\xBF", "!\xC2\xA1", "o\xC2\xBA"};
  size_t n = strlen(buf);
  if (!n) return false;
  // último carácter (1 ou 2 bytes)
  size_t start = n - 1;
  while (start > 0 && (uint8_t(buf[start]) & 0xC0) == 0x80) start--;
  const char* last = buf + start;
  size_t lastLen = n - start;
  for (const char* g : groups) {
    // percorre os caracteres do grupo
    const char* p = g;
    while (*p) {
      size_t cl = (uint8_t(*p) >= 0xC0) ? 2 : 1;
      if (cl == lastLen && !memcmp(p, last, cl)) {
        const char* nx = p + cl;
        if (!*nx) nx = g;
        size_t nl = (uint8_t(*nx) >= 0xC0) ? 2 : 1;
        if (start + nl >= cap) return false;
        memcpy(buf + start, nx, nl);
        buf[start + nl] = 0;
        return true;
      }
      p += cl;
    }
  }
  return false;
}

static void backspaceUtf8(char* buf) {
  size_t n = strlen(buf);
  if (!n) return;
  n--;
  while (n > 0 && (uint8_t(buf[n]) & 0xC0) == 0x80) n--;
  buf[n] = 0;
}

static bool appendKey(char* buf, size_t cap, char c, size_t maxBytes) {
  size_t n = strlen(buf);
  if (c < 0x20 || c > 0x7E || n + 1 >= cap || n + 1 > maxBytes) return false;
  buf[n] = c;
  buf[n + 1] = 0;
  return true;
}

// ── moldura ─────────────────────────────────────────────────────────────────
static void drawTopBar() {
  cv.fillRect(0, 0, W, TOP, C_PANEL);
  char buf[48];
  snprintf(buf, sizeof(buf), "\xE2\x97\x80 %s \xE2\x96\xB6", tabName(tab));  // ◀ ▶
  txt(4, 3, buf, C_ACCENT, F_BODY);
  int x = W - 4;
  // bateria
  int pct = power::percent();
  if (pct > 100) snprintf(buf, sizeof(buf), "USB");
  else snprintf(buf, sizeof(buf), "%d%%", pct);
  txt(x, 3, buf, pct <= 15 ? C_RED : C_TEXT, F_BODY, textdatum_t::top_right);
  x -= txtW(buf) + 8;
  fmtClock(localEpoch(), buf, sizeof(buf));
  txt(x, 3, buf, C_TEXT, F_BODY, textdatum_t::top_right);
  x -= txtW(buf) + 8;
  const GpsState& g = gps::state();
  snprintf(buf, sizeof(buf), "GPS %u", g.sats);
  txt(x, 3, buf, g.fix ? C_ACCENT : (g.present ? C_GOLD : C_DIM), F_BODY, textdatum_t::top_right);
  x -= txtW(buf) + 8;
  size_t unread = D.msgs->unreadTotal(D.mesh->localNum());
  if (unread) {
    snprintf(buf, sizeof(buf), "\xE2\x9C\x89%u", unsigned(unread));  // ✉
    txt(x, 3, buf, C_GOLD, F_BODY, textdatum_t::top_right);
    x -= txtW(buf) + 8;
  }
  if (!D.radioOk()) txt(x, 3, "LoRa!", C_RED, F_BODY, textdatum_t::top_right);
  else if (D.mesh->dutyCycleBlocked()) txt(x, 3, "DUTY", C_ORANGE, F_BODY, textdatum_t::top_right);
}

static void drawHint(const char* s) {
  cv.fillRect(0, BOTTOM, W, H - BOTTOM, C_PANEL);
  char buf[96];
  fit(s, W - 8, buf, sizeof(buf), F_SMALL);
  txt(4, BOTTOM + 2, buf, C_DIM, F_SMALL);
}

static void drawToast() {
  if (!toastText[0] || millis() > toastUntil) return;
  int w = txtW(toastText) + 16;
  int x = (W - w) / 2, y = BOTTOM - 26;
  cv.fillRoundRect(x, y, w, 20, 6, C_LINE);
  txt(W / 2, y + 4, toastText, C_TEXT, F_BODY, textdatum_t::top_center);
}

static void scrollbar(int top, int visible, int total, int y0, int y1) {
  if (total <= visible) return;
  int h = y1 - y0;
  int bh = h * visible / total;
  if (bh < 8) bh = 8;
  int by = y0 + (h - bh) * top / (total - visible);
  cv.fillRect(W - 3, y0, 3, h, C_PANEL);
  cv.fillRect(W - 3, by, 3, bh, C_DIM);
}

static void keepVisible(int sel, int& top, int visible) {
  if (sel < top) top = sel;
  if (sel >= top + visible) top = sel - visible + 1;
  if (top < 0) top = 0;
}

// ── Nós ─────────────────────────────────────────────────────────────────────
static const char* sortName() {
  switch (nodeSort) {
    case NodeDB::BY_SNR: return "SNR";
    case NodeDB::BY_DISTANCE: return L("dist\xC3\xA2ncia", "distance");
    case NodeDB::BY_NAME: return L("nome", "name");
    default: return L("recentes", "recent");
  }
}

static void refreshNodeOrder() {
  const GpsState& g = gps::state();
  nodeOrderN = D.nodes->sorted(nodeOrder, MAX_NODES, nodeSort, isFav, g.lat, g.lon, g.fix);
  if (nodeSel >= int(nodeOrderN)) nodeSel = nodeOrderN ? int(nodeOrderN) - 1 : 0;
}

static const Node* selectedNode() {
  if (!nodeOrderN) return nullptr;
  return &D.nodes->at(nodeOrder[nodeSel]);
}

static const char* const NODE_MENU_PT[] = {"Mensagem directa", "Traceroute", "Navegar at\xC3\xA9", "Mostrar no mapa",
                                          "Pedir posi\xC3\xA7\xC3\xA3o", "Pedir NodeInfo", "Favorito"};
static const char* const NODE_MENU_EN[] = {"Direct message", "Traceroute", "Navigate to", "Show on map",
                                          "Request position", "Request NodeInfo", "Favourite"};
static constexpr int NODE_MENU_N = 7;

static void drawNodeDetail(const Node& n) {
  const uint32_t now = millis();
  char buf[96], a[24];
  int y = TOP + 4;
  snprintf(buf, sizeof(buf), "%s%s", isFav(n.num) ? "\xE2\x98\x85 " : "", n.longName[0] ? n.longName : n.label());
  char f[96];
  fit(buf, W - 8, f, sizeof(f), F_TITLE);
  txt(4, y, f, C_TEXT, F_TITLE);
  y += 20;
  char id[12];
  mesh::nodeIdString(n.num, id);
  fmtAge(now - n.lastHeardMs, a, sizeof(a));
  snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s \xC2\xB7 %s %s", id, n.shortName, L("ouvido", "heard"), a);
  txt(4, y, buf, C_DIM);
  y += ROW;
  if (n.hops >= 0) snprintf(a, sizeof(a), "%d", n.hops);
  else snprintf(a, sizeof(a), "?");
  snprintf(buf, sizeof(buf), "SNR %.1f dB \xC2\xB7 RSSI %d dBm \xC2\xB7 %s %s%s", n.snr, n.rssi, L("saltos", "hops"), a,
           n.viaMqtt ? " \xC2\xB7 MQTT" : "");
  txt(4, y, buf, snrColor(n.snr));
  y += ROW;
  if (n.hasMetrics) {
    if (n.metrics.batteryLevel > 100) snprintf(a, sizeof(a), "USB");
    else snprintf(a, sizeof(a), "%u%%", unsigned(n.metrics.batteryLevel));
    snprintf(buf, sizeof(buf), "%s %s %.2fV \xC2\xB7 ChU %.1f%% \xC2\xB7 TX %.1f%% \xC2\xB7 up %uh", L("Bat", "Bat"), a,
             n.metrics.voltage, n.metrics.channelUtilization, n.metrics.airUtilTx,
             unsigned(n.metrics.uptimeSeconds / 3600));
    txt(4, y, buf, C_TEXT);
    y += ROW;
  }
  if (n.hasPos) {
    const GpsState& g = gps::state();
    if (g.fix) {
      double km = haversineKm(g.lat, g.lon, n.lat(), n.lon());
      fmtDist(km, a, sizeof(a));
      snprintf(buf, sizeof(buf), "%.5f, %.5f \xC2\xB7 %s \xC2\xB7 %.0f\xC2\xB0", n.lat(), n.lon(), a,
               bearingDeg(g.lat, g.lon, n.lat(), n.lon()));
    } else {
      snprintf(buf, sizeof(buf), "%.5f, %.5f \xC2\xB7 alt %d m", n.lat(), n.lon(), int(n.alt));
    }
    txt(4, y, buf, C_TEXT);
    y += ROW;
  }
  if (n.hasEnv) {
    snprintf(buf, sizeof(buf), "%.1f\xC2\xB0" "C \xC2\xB7 %.0f%% \xC2\xB7 %.0f hPa", n.env.temperature, n.env.humidity,
             n.env.pressure);
    txt(4, y, buf, C_CYAN);
    y += ROW;
  }
  y += 4;
  for (int i = 0; i < NODE_MENU_N; i++) {
    bool sel = i == nodeMenuSel;
    if (sel) cv.fillRoundRect(2, y - 1, W - 4, ROW, 3, C_SEL);
    const char* label = (config::get().lang ? NODE_MENU_EN : NODE_MENU_PT)[i];
    if (i == 6) snprintf(buf, sizeof(buf), "%s: %s", label, isFav(n.num) ? L("sim", "yes") : L("n\xC3\xA3o", "no"));
    else snprintf(buf, sizeof(buf), "%s", label);
    txt(10, y, buf, sel ? C_ACCENT : C_TEXT);
    y += ROW;
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93 escolher \xC2\xB7 clique executar \xC2\xB7 \xE2\x8C\xAB voltar",
             "\xE2\x86\x91\xE2\x86\x93 choose \xC2\xB7 click run \xC2\xB7 \xE2\x8C\xAB back"));
}

static void drawNodes() {
  refreshNodeOrder();
  if (nodeDetail && selectedNode()) { drawNodeDetail(*selectedNode()); return; }
  nodeDetail = false;
  const uint32_t now = millis();
  const GpsState& g = gps::state();
  char buf[96];
  // cabeçalho: nó local
  const Node* me = D.nodes->get(D.mesh->localNum());
  snprintf(buf, sizeof(buf), "\xE2\x8C\x82 %s \xC2\xB7 %.3f MHz %s \xC2\xB7 %u %s \xC2\xB7 %s", me ? me->label() : "?",
           D.mesh->frequency(), D.mesh->preset().name, unsigned(nodeOrderN), L("n\xC3\xB3s", "nodes"), sortName());
  char f[96];
  fit(buf, W - 8, f, sizeof(f), F_SMALL);
  txt(4, TOP + 2, f, C_GOLD, F_SMALL);
  const int y0 = TOP + 16;
  const int visible = (BOTTOM - y0) / ROW;
  keepVisible(nodeSel, nodeTop, visible);
  if (!nodeOrderN) {
    txt(W / 2, 100, L("Ainda n\xC3\xA3o ouvimos ningu\xC3\xA9m.", "No nodes heard yet."), C_DIM, F_BODY,
        textdatum_t::top_center);
    txt(W / 2, 118, L("A NodeInfo sai 30 s depois de arrancar.", "Our NodeInfo goes out 30 s after boot."), C_DIM,
        F_SMALL, textdatum_t::top_center);
  }
  for (int i = 0; i < visible && nodeTop + i < int(nodeOrderN); i++) {
    const Node& n = D.nodes->at(nodeOrder[nodeTop + i]);
    const int y = y0 + i * ROW;
    const bool sel = nodeTop + i == nodeSel;
    if (sel) cv.fillRect(0, y - 1, W - 4, ROW, C_SEL);
    const uint32_t age = now - n.lastHeardMs;
    cv.fillCircle(6, y + 6, 3, freshColor(age));
    snprintf(buf, sizeof(buf), "%s%s", isFav(n.num) ? "\xE2\x98\x85" : "", n.label());
    fit(buf, 44, f, sizeof(f));
    txt(13, y, f, n.num == focusNode ? C_CYAN : C_TEXT);
    fit(n.longName, 92, f, sizeof(f), F_SMALL);
    txt(60, y + 1, f, C_DIM, F_SMALL);
    snprintf(buf, sizeof(buf), "%.1f", n.snr);
    txt(186, y, buf, n.viaMqtt ? C_PURPLE : snrColor(n.snr), F_BODY, textdatum_t::top_right);
    if (n.hops >= 0) snprintf(buf, sizeof(buf), "%dh", n.hops);
    else snprintf(buf, sizeof(buf), "-");
    txt(208, y, buf, n.hops == 0 ? C_ACCENT : C_TEXT, F_BODY, textdatum_t::top_right);
    if (n.hasMetrics && n.metrics.hasBattery) {
      if (n.metrics.batteryLevel > 100) snprintf(buf, sizeof(buf), "USB");
      else snprintf(buf, sizeof(buf), "%u%%", unsigned(n.metrics.batteryLevel));
      txt(242, y, buf, n.metrics.batteryLevel < 20 ? C_RED : C_TEXT, F_BODY, textdatum_t::top_right);
    }
    if (n.hasPos && g.fix) {
      fmtDist(haversineKm(g.lat, g.lon, n.lat(), n.lon()), buf, sizeof(buf));
      txt(286, y + 1, buf, C_DIM, F_SMALL, textdatum_t::top_right);
    }
    fmtAge(age, buf, sizeof(buf));
    txt(W - 6, y, buf, freshColor(age), F_BODY, textdatum_t::top_right);
  }
  scrollbar(nodeTop, visible, int(nodeOrderN), y0, BOTTOM);
  drawHint(L("clique a\xC3\xA7\xC3\xB5" "es \xC2\xB7 s ordenar \xC2\xB7 f favorito \xC2\xB7 d DM \xC2\xB7 t trace \xC2\xB7 n navegar",
             "click actions \xC2\xB7 s sort \xC2\xB7 f fav \xC2\xB7 d DM \xC2\xB7 t trace \xC2\xB7 n navigate"));
}

static void openChat(const ConvKey& k);

static void nodeAction(int action, const Node& n) {
  switch (action) {
    case 0: {
      ConvKey k;
      k.dm = true;
      k.peer = n.num;
      tab = T_MSGS;
      openChat(k);
      break;
    }
    case 1:
      focusNode = n.num;
      if (D.mesh->startTraceroute(n.num)) toast(L("Traceroute enviado", "Traceroute sent"));
      else toast(L("Espera 30 s entre traceroutes", "Wait 30 s between traceroutes"));
      tab = T_TRACE;
      break;
    case 2: focusNode = n.num; tab = T_NAV; break;
    case 3: focusNode = n.num; tab = T_MAP; break;
    case 4: D.mesh->requestPosition(n.num); toast(L("Pedido de posi\xC3\xA7\xC3\xA3o enviado", "Position requested")); break;
    case 5: D.mesh->requestNodeInfo(n.num); toast(L("Pedido de NodeInfo enviado", "NodeInfo requested")); break;
    case 6:
      config::get().toggleFavorite(n.num);
      config::save();
      break;
  }
  dirty = true;
}

static void handleNodes(const InputEvent& ev) {
  refreshNodeOrder();
  const Node* n = selectedNode();
  if (nodeDetail) {
    if (ev.kind == IN_UP) nodeMenuSel = (nodeMenuSel + NODE_MENU_N - 1) % NODE_MENU_N;
    else if (ev.kind == IN_DOWN) nodeMenuSel = (nodeMenuSel + 1) % NODE_MENU_N;
    else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) nodeAction(nodeMenuSel, *n);
    else if (ev.kind == IN_KEY && ev.key == 0x08) nodeDetail = false;
    return;
  }
  if (ev.kind == IN_UP && nodeSel > 0) nodeSel--;
  else if (ev.kind == IN_DOWN && nodeSel + 1 < int(nodeOrderN)) nodeSel++;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) {
    nodeDetail = true;
    nodeMenuSel = 0;
  } else if (ev.kind == IN_KEY && n) {
    switch (ev.key) {
      case 'd': nodeAction(0, *n); break;
      case 't': nodeAction(1, *n); break;
      case 'n': nodeAction(2, *n); break;
      case 'm': nodeAction(3, *n); break;
      case 'p': nodeAction(4, *n); break;
      case 'i': nodeAction(5, *n); break;
      case 'f': nodeAction(6, *n); break;
    }
  }
  if (ev.kind == IN_KEY && ev.key == 's') nodeSort = NodeDB::Sort((nodeSort + 1) % 4);
}

// ── Mensagens ───────────────────────────────────────────────────────────────
static size_t buildConvList(ConvKey* out, size_t cap) {
  size_t n = 0;
  const Config& c = config::get();
  for (int i = 0; i < MAX_CHANNELS && n < cap; i++) {
    if (!c.channel[i].enabled) continue;
    ConvKey k;
    k.channel = int8_t(i);
    out[n++] = k;
  }
  ConvKey recent[32];
  size_t r = D.msgs->conversations(recent, 32, D.mesh->localNum());
  for (size_t i = 0; i < r && n < cap; i++)
    if (recent[i].dm) out[n++] = recent[i];
  return n;
}

static void convTitle(const ConvKey& k, char* out, size_t cap) {
  if (k.dm) snprintf(out, cap, "@ %s", nodeLong(k.peer));
  else snprintf(out, cap, "# %s", D.mesh->channelName(k.channel));
}

static void openChat(const ConvKey& k) {
  chatKey = k;
  inChat = true;
  msgSel = -1;
  replyTo = 0;
  D.msgs->markRead(k, D.mesh->localNum());
  dirty = true;
}

static const Message* lastOf(const ConvKey& k) {
  for (size_t i = D.msgs->count(); i-- > 0;) {
    const Message& m = D.msgs->at(i);
    if (D.msgs->keyOf(m, D.mesh->localNum()) == k) return &m;
  }
  return nullptr;
}

static void drawConvList() {
  ConvKey list[40];
  size_t n = buildConvList(list, 40);
  if (convSel >= int(n)) convSel = int(n) - 1;
  if (convSel < 0) convSel = 0;
  char buf[96], f[96];
  const int rowH = 30;
  const int visible = (BOTTOM - TOP - 2) / rowH;
  int top = 0;
  keepVisible(convSel, top, visible);
  for (int i = 0; i < visible && top + i < int(n); i++) {
    const ConvKey& k = list[top + i];
    const int y = TOP + 2 + i * rowH;
    const bool sel = top + i == convSel;
    if (sel) cv.fillRoundRect(2, y, W - 6, rowH - 2, 4, C_SEL);
    convTitle(k, buf, sizeof(buf));
    fit(buf, 230, f, sizeof(f));
    txt(8, y + 2, f, k.dm ? C_BLUE : C_ACCENT);
    size_t un = D.msgs->unread(k, D.mesh->localNum());
    if (un) {
      snprintf(buf, sizeof(buf), "%u", unsigned(un));
      int w = txtW(buf) + 10;
      cv.fillRoundRect(W - 12 - w, y + 2, w, 13, 6, C_GOLD);
      txt(W - 12 - w / 2, y + 3, buf, C_BG, F_BODY, textdatum_t::top_center);
    }
    const Message* last = lastOf(k);
    if (last) {
      snprintf(buf, sizeof(buf), "%s: %s", last->from == D.mesh->localNum() ? L("eu", "me") : nodeLabel(last->from),
               last->text);
      fit(buf, W - 60, f, sizeof(f), F_SMALL);
      txt(8, y + 16, f, C_DIM, F_SMALL);
      fmtAge(millis() - last->ms, buf, sizeof(buf));
      txt(W - 10, y + 16, buf, C_DIM, F_SMALL, textdatum_t::top_right);
    } else {
      txt(8, y + 16, L("sem mensagens", "no messages"), C_DIM, F_SMALL);
    }
  }
  drawHint(L("clique abrir \xC2\xB7 nos N\xC3\xB3s: d = mensagem directa", "click open \xC2\xB7 in Nodes: d = direct message"));
}

static const char* statusLabel(const Message& m) {
  switch (m.status) {
    case MSG_QUEUED: return L("na fila", "queued");
    case MSG_SENT: return m.isDm ? L("enviada", "sent") : L("\xE2\x9A\xA0 enviada, n\xC3\xA3o confirmada", "\xE2\x9A\xA0 sent, not confirmed");
    case MSG_RELAYED: return m.isDm ? L("retransmitida", "relayed") : L("confirmada", "confirmed");
    case MSG_DELIVERED: return L("entregue \xE2\x9C\x93", "delivered \xE2\x9C\x93");
    case MSG_FAILED: return L("falhou \xE2\x9C\x97", "failed \xE2\x9C\x97");
    default: return "";
  }
}

static void drawChat() {
  const uint32_t local = D.mesh->localNum();
  char buf[160], f[160];
  // título
  convTitle(chatKey, buf, sizeof(buf));
  fit(buf, W - 8, f, sizeof(f));
  cv.fillRect(0, TOP, W, 16, C_BG);
  txt(4, TOP + 1, f, chatKey.dm ? C_BLUE : C_ACCENT);
  // índices das mensagens desta conversa (mais recente primeiro)
  static uint16_t idx[MAX_MESSAGES];
  int n = 0;
  for (size_t i = D.msgs->count(); i-- > 0;)
    if (D.msgs->keyOf(D.msgs->at(i), local) == chatKey) idx[n++] = uint16_t(i);
  if (msgSel >= n) msgSel = n - 1;
  // área de escrita
  const int composeH = replyTo ? 30 : 18;
  const int bottom = BOTTOM - composeH;
  // de baixo para cima, a partir da seleccionada (ou da mais recente)
  int y = bottom;
  const int start = msgSel > 0 ? msgSel : 0;
  char lines[8][120];
  for (int k = start; k < n && y > TOP + 18; k++) {
    const Message& m = D.msgs->at(idx[k]);
    const bool mine = m.from == local;
    const int maxW = W - 60;
    int nl = wrap(m.text, maxW, lines, 8);
    int bw = 0;
    cv.setFont(F_BODY);
    for (int i = 0; i < nl; i++) bw = max(bw, int(cv.textWidth(lines[i])));
    // linha de metadados
    char meta[96], clock[16];
    fmtClock(m.epoch ? m.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    if (mine) snprintf(meta, sizeof(meta), "%s%s \xC2\xB7 %s", m.bot ? "\xE2\x9A\x99 " : "", clock, statusLabel(m));
    else {
      char hops[16] = "";
      if (m.hops == 0) snprintf(hops, sizeof(hops), " \xC2\xB7 %s", L("directo", "direct"));
      else if (m.hops > 0) snprintf(hops, sizeof(hops), " \xC2\xB7 %dh", m.hops);
      snprintf(meta, sizeof(meta), "%s \xC2\xB7 %s \xC2\xB7 %.1f dB%s%s", nodeLabel(m.from), clock, m.snr, hops,
               m.viaMqtt ? " \xC2\xB7 MQTT" : "");
    }
    int mw = txtW(meta, F_SMALL);
    bw = max(bw, mw);
    const int bh = nl * 13 + 14 + (m.replyId ? 11 : 0);
    y -= bh + 4;
    if (y < TOP + 18) break;
    const int bx = mine ? W - bw - 16 : 4;
    const bool sel = k == msgSel;
    cv.fillRoundRect(bx, y, bw + 10, bh, 5, mine ? C_MINE : C_PANEL);
    if (sel) cv.drawRoundRect(bx, y, bw + 10, bh, 5, C_ACCENT);
    if (m.id == replyTo && replyTo) cv.drawRoundRect(bx - 1, y - 1, bw + 12, bh + 2, 6, C_GOLD);
    int ty = y + 2;
    if (m.replyId) {
      const Message* orig = D.msgs->findById(m.replyId, 0);
      snprintf(buf, sizeof(buf), "\xE2\x86\xA9 %s", orig ? orig->text : "\xE2\x80\xA6");
      fit(buf, bw, f, sizeof(f), F_SMALL);
      txt(bx + 5, ty, f, C_DIM, F_SMALL);
      ty += 11;
    }
    for (int i = 0; i < nl; i++, ty += 13) txt(bx + 5, ty, lines[i], C_TEXT);
    uint16_t mc = C_DIM;
    if (mine && m.status == MSG_FAILED) mc = C_RED;
    else if (mine && (m.status == MSG_DELIVERED || m.status == MSG_RELAYED)) mc = C_ACCENT;
    else if (mine && m.status == MSG_SENT && !m.isDm) mc = C_ORANGE;
    txt(bx + 5, ty, meta, mc, F_SMALL);
  }
  if (!n) txt(W / 2, 100, L("Sem mensagens. Escreve e carrega Enter.", "No messages. Type and press Enter."), C_DIM,
              F_BODY, textdatum_t::top_center);
  // escrita
  cv.fillRect(0, bottom, W, composeH, C_PANEL);
  int cy = bottom + 2;
  if (replyTo) {
    const Message* orig = D.msgs->findById(replyTo, 0);
    snprintf(buf, sizeof(buf), "\xE2\x86\xA9 %s: %s", orig ? nodeLabel(orig->from) : "?", orig ? orig->text : "");
    fit(buf, W - 10, f, sizeof(f), F_SMALL);
    txt(4, cy, f, C_GOLD, F_SMALL);
    cy += 12;
  }
  // mostra o fim do texto se for comprido
  const char* show = compose;
  while (txtW(show) > W - 60 && *show) {
    show++;
    while ((uint8_t(*show) & 0xC0) == 0x80) show++;
  }
  snprintf(buf, sizeof(buf), "> %s_", show);
  txt(4, cy, buf, C_TEXT);
  snprintf(buf, sizeof(buf), "%u/200", unsigned(strlen(compose)));
  txt(W - 4, cy + 1, buf, strlen(compose) > 200 ? C_RED : C_DIM, F_SMALL, textdatum_t::top_right);
  drawHint(L("Enter enviar \xC2\xB7 clique: acento/responder \xC2\xB7 \xE2\x86\x91\xE2\x86\x93 escolher \xC2\xB7 \xE2\x8C\xAB vazio = voltar",
             "Enter send \xC2\xB7 click: accent/reply \xC2\xB7 \xE2\x86\x91\xE2\x86\x93 select \xC2\xB7 \xE2\x8C\xAB empty = back"));
}

static void handleMsgs(const InputEvent& ev) {
  if (!inChat) {
    ConvKey list[40];
    size_t n = buildConvList(list, 40);
    if (ev.kind == IN_UP && convSel > 0) convSel--;
    else if (ev.kind == IN_DOWN && convSel + 1 < int(n)) convSel++;
    else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) openChat(list[convSel]);
    return;
  }
  const uint32_t local = D.mesh->localNum();
  int total = 0;
  for (size_t i = 0; i < D.msgs->count(); i++)
    if (D.msgs->keyOf(D.msgs->at(i), local) == chatKey) total++;
  switch (ev.kind) {
    case IN_UP:
      if (msgSel + 1 < total) msgSel++;
      break;
    case IN_DOWN:
      if (msgSel >= 0) msgSel--;
      break;
    case IN_CLICK:
      if (compose[0] && cycleAccent(compose, sizeof(compose))) break;
      if (msgSel >= 0) {
        // responder à mensagem seleccionada
        int k = 0;
        for (size_t i = D.msgs->count(); i-- > 0;) {
          const Message& m = D.msgs->at(i);
          if (!(D.msgs->keyOf(m, local) == chatKey)) continue;
          if (k++ == msgSel) {
            replyTo = replyTo == m.id ? 0 : m.id;
            break;
          }
        }
      }
      break;
    case IN_KEY:
      if (ev.key == '\r') {
        if (!compose[0]) break;
        if (strlen(compose) > 200) { toast(L("Demasiado comprida (200 bytes)", "Too long (200 bytes)")); break; }
        if (D.mesh->sendText(chatKey, compose, replyTo)) {
          compose[0] = 0;
          replyTo = 0;
          msgSel = -1;
        } else {
          toast(L("Fila cheia, tenta j\xC3\xA1", "Queue full, try again"));
        }
      } else if (ev.key == 0x08) {
        if (compose[0]) backspaceUtf8(compose);
        else if (replyTo) replyTo = 0;
        else if (msgSel >= 0) msgSel = -1;
        else inChat = false;
      } else {
        appendKey(compose, sizeof(compose), ev.key, 220);
      }
      break;
    default:
      break;
  }
  D.msgs->markRead(chatKey, local);
}

// ── Mapa (radar sem mosaicos: nós à volta da nossa posição) ─────────────────
static void drawMap() {
  const GpsState& g = gps::state();
  const uint32_t now = millis();
  const int cx = W / 2, cy = (TOP + BOTTOM) / 2;
  const int radiusPx = (BOTTOM - TOP) / 2 - 6;
  double clat = 0, clon = 0;
  bool center = false;
  if (g.fix) { clat = g.lat; clon = g.lon; center = true; }
  else if (const Node* f = D.nodes->get(focusNode)) {
    if (f->hasPos) { clat = f->lat(); clon = f->lon(); center = true; }
  }
  if (!center) {
    int k = 0;
    for (size_t i = 0; i < D.nodes->count(); i++) {
      const Node& n = D.nodes->at(i);
      if (n.hasPos) { clat += n.lat(); clon += n.lon(); k++; }
    }
    if (k) { clat /= k; clon /= k; center = true; }
  }
  if (!center) {
    txt(W / 2, 100, L("Nenhum n\xC3\xB3 com posi\xC3\xA7\xC3\xA3o.", "No node has a position."), C_DIM, F_BODY,
        textdatum_t::top_center);
    txt(W / 2, 118, L("Espera pelo GPS ou por posi\xC3\xA7\xC3\xB5" "es da rede.", "Wait for GPS or mesh positions."), C_DIM,
        F_SMALL, textdatum_t::top_center);
    drawHint(L("\xE2\x86\x91\xE2\x86\x93 zoom \xC2\xB7 clique pr\xC3\xB3ximo n\xC3\xB3", "\xE2\x86\x91\xE2\x86\x93 zoom \xC2\xB7 click next node"));
    return;
  }
  const double kx = 111.32 * cos(clat * M_PI / 180.0), ky = 110.57;
  // escala automática: o nó mais distante (até 80 km) fica na borda
  double maxKm = 0.5;
  for (size_t i = 0; i < D.nodes->count(); i++) {
    const Node& n = D.nodes->at(i);
    if (!n.hasPos) continue;
    double km = haversineKm(clat, clon, n.lat(), n.lon());
    if (km < 80 && km > maxKm) maxKm = km;
  }
  float kmpp = mapKmPerPx > 0 ? mapKmPerPx : float(maxKm * 1.1 / radiusPx);
  // anéis de distância
  for (int r = 1; r <= 3; r++) {
    int rp = radiusPx * r / 3;
    cv.drawCircle(cx, cy, rp, C_LINE);
    char buf[16];
    fmtDist(rp * kmpp, buf, sizeof(buf));
    txt(cx + 3, cy - rp + 1, buf, C_DIM, F_SMALL);
  }
  cv.drawFastHLine(cx - radiusPx, cy, radiusPx * 2, C_PANEL);
  cv.drawFastVLine(cx, cy - radiusPx, radiusPx * 2, C_PANEL);
  txt(cx, TOP + 1, "N", C_RED, F_SMALL, textdatum_t::top_center);
  auto proj = [&](double lat, double lon, int& x, int& y) {
    x = cx + int((lon - clon) * kx / kmpp);
    y = cy - int((lat - clat) * ky / kmpp);
  };
  // ligações NeighborInfo
  const Metrics& mt = *D.metrics;
  for (uint8_t i = 0; i < mt.linkCount; i++) {
    const Node* a = D.nodes->get(mt.links[i].a);
    const Node* b = D.nodes->get(mt.links[i].b);
    if (!a || !b || !a->hasPos || !b->hasPos) continue;
    int x1, y1, x2, y2;
    proj(a->lat(), a->lon(), x1, y1);
    proj(b->lat(), b->lon(), x2, y2);
    cv.drawLine(x1, y1, x2, y2, C_LINE);
  }
  // último traceroute
  const TraceState& tr = D.mesh->trace();
  if (tr.phase == TraceState::DONE) {
    uint32_t path[mesh::MAX_ROUTE + 2];
    int pn = 0;
    path[pn++] = D.mesh->localNum();
    for (int i = 0; i < tr.rd.routeLen; i++) path[pn++] = tr.rd.route[i];
    path[pn++] = tr.target;
    for (int i = 0; i + 1 < pn; i++) {
      const Node* a = D.nodes->get(path[i]);
      const Node* b = D.nodes->get(path[i + 1]);
      if (!a || !b || !a->hasPos || !b->hasPos) continue;
      int x1, y1, x2, y2;
      proj(a->lat(), a->lon(), x1, y1);
      proj(b->lat(), b->lon(), x2, y2);
      cv.drawLine(x1, y1, x2, y2, C_CYAN);
    }
  }
  // nós
  for (size_t i = 0; i < D.nodes->count(); i++) {
    const Node& n = D.nodes->at(i);
    if (!n.hasPos || n.num == D.mesh->localNum()) continue;
    int x, y;
    proj(n.lat(), n.lon(), x, y);
    if (x < -20 || x > W + 20 || y < TOP || y > BOTTOM) continue;
    char lab[16];
    displayText(n.label(), lab, sizeof(lab));
    int w = txtW(lab, F_SMALL) + 6;
    uint16_t col = n.viaMqtt ? C_PURPLE : freshColor(now - n.lastHeardMs);
    if (now - n.lastHeardMs < 5000) col = C_CYAN;  // pacote acabado de chegar
    cv.fillRoundRect(x - w / 2, y - 6, w, 12, 3, n.num == focusNode ? C_TEXT : col);
    txt(x, y - 5, lab, C_BG, F_SMALL, textdatum_t::top_center);
  }
  // nós local
  if (g.fix) {
    int x, y;
    proj(g.lat, g.lon, x, y);
    cv.fillRoundRect(x - 9, y - 6, 18, 12, 3, C_GOLD);
    txt(x, y - 5, "\xE2\x8C\x82", C_BG, F_SMALL, textdatum_t::top_center);
  }
  if (const Node* f = D.nodes->get(focusNode)) {
    char buf[96], d[16] = "";
    if (f->hasPos && g.fix) fmtDist(haversineKm(g.lat, g.lon, f->lat(), f->lon()), d, sizeof(d));
    snprintf(buf, sizeof(buf), "%s %s", f->longName[0] ? f->longName : f->label(), d);
    txt(4, TOP + 2, buf, C_TEXT, F_SMALL);
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93 zoom \xC2\xB7 0 autom\xC3\xA1tico \xC2\xB7 clique pr\xC3\xB3ximo n\xC3\xB3 \xC2\xB7 Enter detalhes",
             "\xE2\x86\x91\xE2\x86\x93 zoom \xC2\xB7 0 auto \xC2\xB7 click next node \xC2\xB7 Enter details"));
}

static void focusNextWithPos() {
  size_t n = D.nodes->count();
  if (!n) return;
  size_t start = 0;
  for (size_t i = 0; i < n; i++)
    if (D.nodes->at(i).num == focusNode) start = i + 1;
  for (size_t k = 0; k < n; k++) {
    const Node& c = D.nodes->at((start + k) % n);
    if (c.hasPos && c.num != D.mesh->localNum()) { focusNode = c.num; return; }
  }
}

static void handleMap(const InputEvent& ev) {
  const int radiusPx = (BOTTOM - TOP) / 2 - 6;
  if (mapKmPerPx <= 0 && (ev.kind == IN_UP || ev.kind == IN_DOWN)) mapKmPerPx = 10.0f / radiusPx;
  if (ev.kind == IN_UP) mapKmPerPx /= 1.5f;
  else if (ev.kind == IN_DOWN) mapKmPerPx *= 1.5f;
  else if (ev.kind == IN_CLICK) focusNextWithPos();
  else if (ev.kind == IN_KEY && ev.key == '0') mapKmPerPx = 0;
  else if (ev.kind == IN_KEY && ev.key == '\r' && focusNode) {
    refreshNodeOrder();
    for (size_t i = 0; i < nodeOrderN; i++)
      if (D.nodes->at(nodeOrder[i]).num == focusNode) { nodeSel = int(i); nodeDetail = true; tab = T_NODES; }
  }
  if (mapKmPerPx > 0 && mapKmPerPx < 0.0005f) mapKmPerPx = 0.0005f;
}

// ── Navegação ───────────────────────────────────────────────────────────────
static void drawNav() {
  const GpsState& g = gps::state();
  char buf[96];
  const int cx = 78, cy = TOP + 82, r = 64;
  // rumo para cima: o curso GPS quando nos mexemos, senão o norte
  const bool moving = g.fix && g.speedKmh > 3;
  const float up = moving ? g.courseDeg : 0;
  cv.drawCircle(cx, cy, r, C_LINE);
  cv.drawCircle(cx, cy, r - 1, C_LINE);
  static const char* pts[] = {"N", "E", "S", "O"};
  static const char* ptsEn[] = {"N", "E", "S", "W"};
  for (int i = 0; i < 4; i++) {
    float a = (i * 90 - up) * M_PI / 180.0f;
    int x = cx + int(sinf(a) * (r - 10)), y = cy - int(cosf(a) * (r - 10));
    txt(x, y - 6, (config::get().lang ? ptsEn : pts)[i], i == 0 ? C_RED : C_DIM, F_BODY, textdatum_t::top_center);
  }
  for (int d = 0; d < 360; d += 30) {
    float a = (d - up) * M_PI / 180.0f;
    cv.drawLine(cx + int(sinf(a) * (r - 4)), cy - int(cosf(a) * (r - 4)), cx + int(sinf(a) * r), cy - int(cosf(a) * r),
                C_DIM);
  }
  const Node* t = D.nodes->get(focusNode);
  int y = TOP + 4;
  const int rx = 160;
  if (t && t->hasPos && g.fix) {
    double km = haversineKm(g.lat, g.lon, t->lat(), t->lon());
    double brg = bearingDeg(g.lat, g.lon, t->lat(), t->lon());
    float rel = float(brg) - up;
    float a = rel * M_PI / 180.0f;
    bool ahead = fabsf(fmodf(rel + 540.0f, 360.0f) - 180.0f) < 15;
    uint16_t col = ahead ? C_ACCENT : C_GOLD;
    int tx = cx + int(sinf(a) * (r - 18)), ty = cy - int(cosf(a) * (r - 18));
    int lx = cx + int(sinf(a + 2.6f) * 14), ly = cy - int(cosf(a + 2.6f) * 14);
    int rx2 = cx + int(sinf(a - 2.6f) * 14), ry2 = cy - int(cosf(a - 2.6f) * 14);
    cv.fillTriangle(tx, ty, lx, ly, rx2, ry2, col);
    cv.fillCircle(cx, cy, 3, C_TEXT);
    char f[64];
    fit(t->longName[0] ? t->longName : t->label(), W - rx - 4, f, sizeof(f), F_TITLE);
    txt(rx, y, f, C_TEXT, F_TITLE);
    y += 22;
    fmtDist(km, buf, sizeof(buf));
    txt(rx, y, buf, col, F_BIG);
    y += 30;
    static const char* cp[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
    static const char* cpEn[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    snprintf(buf, sizeof(buf), "%s %.0f\xC2\xB0 %s", L("rumo", "bearing"), brg,
             (config::get().lang ? cpEn : cp)[int((brg + 22.5) / 45) % 8]);
    txt(rx, y, buf, C_TEXT);
    y += ROW;
    char age[16];
    fmtAge(millis() - t->posMs, age, sizeof(age));
    snprintf(buf, sizeof(buf), "%s %s \xC2\xB7 SNR %.1f", L("posi\xC3\xA7\xC3\xA3o", "position"), age, t->snr);
    txt(rx, y, buf, C_DIM, F_SMALL);
    y += 12;
    txt(rx, y, moving ? L("cima = curso GPS", "up = GPS course") : L("cima = norte", "up = north"), C_DIM, F_SMALL);
  } else {
    txt(rx, y, t ? t->label() : L("Nenhum n\xC3\xB3 escolhido", "No node chosen"), C_TEXT, F_TITLE);
    y += 22;
    const char* why = !g.fix ? L("\xC3\x80 espera de posi\xC3\xA7\xC3\xA3o GPS", "Waiting for GPS fix")
                             : L("O n\xC3\xB3 n\xC3\xA3o tem posi\xC3\xA7\xC3\xA3o", "Node has no position");
    txt(rx, y, t ? why : L("Escolhe na lista em baixo", "Pick one below"), C_DIM);
  }
  // GPS
  y = TOP + 152;
  cv.drawFastHLine(0, y - 3, W, C_LINE);
  if (g.fix) {
    snprintf(buf, sizeof(buf), "%.5f, %.5f \xC2\xB7 %.0f m \xC2\xB7 %u sat \xC2\xB7 HDOP %.1f \xC2\xB7 %.0f km/h", g.lat, g.lon,
             g.altM, g.sats, g.hdop, g.speedKmh);
    txt(4, y, buf, C_ACCENT, F_SMALL);
  } else if (g.present) {
    snprintf(buf, sizeof(buf), "GPS: %s \xC2\xB7 %u sat \xC2\xB7 %u baud", L("sem fix", "no fix"), g.sats, unsigned(g.baud));
    txt(4, y, buf, C_GOLD, F_SMALL);
  } else {
    snprintf(buf, sizeof(buf), "GPS: %s (%u baud)", L("sem dados", "no data"), unsigned(g.baud));
    txt(4, y, buf, C_RED, F_SMALL);
  }
  y += 13;
  // nós com GPS por distância
  uint16_t order[MAX_NODES];
  size_t n = D.nodes->sorted(order, MAX_NODES, NodeDB::BY_DISTANCE, nullptr, g.lat, g.lon, g.fix);
  int shown = 0;
  int count = 0;
  for (size_t i = 0; i < n; i++) count += D.nodes->at(order[i]).hasPos;
  if (navSel >= count) navSel = count - 1;
  if (navSel < 0) navSel = 0;
  int k = 0;
  const int rows = (BOTTOM - y) / 13;
  int top = navSel >= rows ? navSel - rows + 1 : 0;
  for (size_t i = 0; i < n && shown < rows; i++) {
    const Node& nd = D.nodes->at(order[i]);
    if (!nd.hasPos) continue;
    if (k++ < top) continue;
    bool sel = k - 1 == navSel;
    if (sel) cv.fillRect(0, y - 1, W, 13, C_SEL);
    char d[16] = "-";
    if (g.fix) fmtDist(haversineKm(g.lat, g.lon, nd.lat(), nd.lon()), d, sizeof(d));
    snprintf(buf, sizeof(buf), "%s", nd.label());
    txt(6, y, buf, nd.num == focusNode ? C_CYAN : C_TEXT, F_SMALL);
    txt(120, y, d, C_TEXT, F_SMALL, textdatum_t::top_right);
    if (g.fix) {
      snprintf(buf, sizeof(buf), "%.0f\xC2\xB0", bearingDeg(g.lat, g.lon, nd.lat(), nd.lon()));
      txt(160, y, buf, C_DIM, F_SMALL, textdatum_t::top_right);
    }
    fmtAge(millis() - nd.lastHeardMs, buf, sizeof(buf));
    txt(200, y, buf, freshColor(millis() - nd.lastHeardMs), F_SMALL, textdatum_t::top_right);
    y += 13;
    shown++;
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93 escolher \xC2\xB7 clique navegar at\xC3\xA9 este n\xC3\xB3", "\xE2\x86\x91\xE2\x86\x93 choose \xC2\xB7 click navigate to node"));
}

static void handleNav(const InputEvent& ev) {
  const GpsState& g = gps::state();
  if (ev.kind == IN_UP && navSel > 0) navSel--;
  else if (ev.kind == IN_DOWN) navSel++;
  else if (ev.kind == IN_CLICK) {
    uint16_t order[MAX_NODES];
    size_t n = D.nodes->sorted(order, MAX_NODES, NodeDB::BY_DISTANCE, nullptr, g.lat, g.lon, g.fix);
    int k = 0;
    for (size_t i = 0; i < n; i++) {
      const Node& nd = D.nodes->at(order[i]);
      if (!nd.hasPos) continue;
      if (k++ == navSel) { focusNode = nd.num; break; }
    }
  }
}

// ── Traceroute ──────────────────────────────────────────────────────────────
static void drawTrace() {
  const TraceState& tr = D.mesh->trace();
  char buf[120];
  int y = TOP + 4;
  const Node* f = D.nodes->get(focusNode);
  snprintf(buf, sizeof(buf), "%s: %s", L("Destino", "Target"), f ? nodeLong(f->num) : L("(escolhe nos N\xC3\xB3s)", "(pick in Nodes)"));
  txt(4, y, buf, C_TEXT, F_BODY);
  y += 18;
  switch (tr.phase) {
    case TraceState::IDLE:
      txt(4, y, L("Nenhum traceroute ainda.", "No traceroute yet."), C_DIM);
      break;
    case TraceState::WAITING:
      snprintf(buf, sizeof(buf), "%s %s\xE2\x80\xA6 %us", L("\xC3\x80 espera de", "Waiting for"), nodeLabel(tr.target),
               unsigned((millis() - tr.startedMs) / 1000));
      txt(4, y, buf, C_GOLD);
      break;
    case TraceState::TIMEOUT:
      snprintf(buf, sizeof(buf), "%s %s", L("Sem resposta de", "No reply from"), nodeLabel(tr.target));
      txt(4, y, buf, C_RED);
      break;
    case TraceState::DONE: {
      snprintf(buf, sizeof(buf), "%s \xE2\x86\x92 %s  (%.1fs)", L("Ida", "Forward"), nodeLabel(tr.target),
               (tr.doneMs - tr.startedMs) / 1000.0f);
      txt(4, y, buf, C_ACCENT, F_TITLE);
      y += 20;
      // ida: nós, rota…, destino; SNR de cada salto
      auto drawHop = [&](uint32_t num, int8_t snrQ, bool hasSnr, int yy, bool first) {
        char s[64];
        if (first) snprintf(s, sizeof(s), "\xE2\x8C\x82 %s", nodeLabel(num));
        else if (hasSnr) snprintf(s, sizeof(s), "\xE2\x86\x92 %s  %.1f dB", num == 0xFFFFFFFF ? "?" : nodeLabel(num), snrQ / 4.0f);
        else snprintf(s, sizeof(s), "\xE2\x86\x92 %s", nodeLabel(num));
        txt(12, yy, s, first ? C_GOLD : (hasSnr ? snrColor(snrQ / 4.0f) : C_TEXT));
      };
      drawHop(D.mesh->localNum(), 0, false, y, true);
      y += ROW;
      for (int i = 0; i < tr.rd.routeLen; i++, y += ROW)
        drawHop(tr.rd.route[i], tr.rd.snrTowards[i], i < tr.rd.snrTowardsLen, y, false);
      drawHop(tr.target, tr.rd.snrTowardsLen ? tr.rd.snrTowards[tr.rd.snrTowardsLen - 1] : 0,
              tr.rd.snrTowardsLen > tr.rd.routeLen, y, false);
      y += ROW + 4;
      txt(4, y, L("Volta", "Back"), C_ACCENT, F_TITLE);
      y += 20;
      drawHop(tr.target, 0, false, y, true);
      y += ROW;
      for (int i = 0; i < tr.rd.routeBackLen && y < BOTTOM - ROW; i++, y += ROW)
        drawHop(tr.rd.routeBack[i], tr.rd.snrBack[i], i < tr.rd.snrBackLen, y, false);
      drawHop(D.mesh->localNum(), int8_t(lroundf(tr.snrBackLocal * 4)), true, y, false);
      break;
    }
  }
  drawHint(L("clique: traceroute ao destino (30 s entre cada) \xC2\xB7 escolhe nos N\xC3\xB3s com t",
             "click: trace the target (30 s apart) \xC2\xB7 pick in Nodes with t"));
}

static void handleTrace(const InputEvent& ev) {
  if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) {
    if (!focusNode) { toast(L("Escolhe um n\xC3\xB3 primeiro", "Pick a node first")); return; }
    if (D.mesh->startTraceroute(focusNode)) toast(L("Traceroute enviado", "Traceroute sent"));
    else toast(L("Espera 30 s entre traceroutes", "Wait 30 s between traceroutes"));
  }
}

// ── Métricas ────────────────────────────────────────────────────────────────
static void bars(int x, int y, int w, int h, const float* v, int n, float maxV, uint16_t color, float limit = -1) {
  cv.drawRect(x, y, w, h, C_LINE);
  if (maxV <= 0) maxV = 1;
  const float bw = float(w - 2) / n;
  for (int i = 0; i < n; i++) {
    int bh = int((h - 2) * (v[i] > maxV ? 1.0f : v[i] / maxV));
    if (bh > 0) cv.fillRect(x + 1 + int(i * bw), y + h - 1 - bh, max(1, int(bw) - 1), bh, color);
  }
  if (limit >= 0 && limit <= maxV) {
    int ly = y + h - 1 - int((h - 2) * limit / maxV);
    for (int xx = x; xx < x + w; xx += 4) cv.drawFastHLine(xx, ly, 2, C_RED);
  }
}

static void kv(int x, int y, const char* k, const char* v, uint16_t vc = C_TEXT) {
  txt(x, y, k, C_DIM, F_SMALL);
  txt(x + 100, y - 1, v, vc, F_BODY);
}

static void drawMetrics() {
  const Metrics& m = *D.metrics;
  const uint32_t now = millis();
  char buf[96], v[48];
  static const char* titlesPt[] = {"Vis\xC3\xA3o geral", "N\xC3\xB3 local", "Canal e airtime", "Qualidade RF",
                                   "Tr\xC3\xA1" "fego", "Fiabilidade e lat\xC3\xAAncia", "Vizinhan\xC3\xA7" "a e alcance",
                                   "N\xC3\xB3s e bateria"};
  static const char* titlesEn[] = {"Overview", "Local node", "Channel & airtime", "RF quality",
                                   "Traffic", "Reliability & latency", "Neighbourhood & range", "Nodes & battery"};
  snprintf(buf, sizeof(buf), "%d/%d  %s", metricsPage + 1, METRICS_PAGES,
           (config::get().lang ? titlesEn : titlesPt)[metricsPage]);
  txt(4, TOP + 2, buf, C_ACCENT, F_TITLE);
  int y = TOP + 24;
  const int x2 = 162;
  switch (metricsPage) {
    case 0: {
      snprintf(v, sizeof(v), "%u", unsigned(m.rxTotal));
      kv(4, y, L("pacotes rx", "packets rx"), v);
      snprintf(v, sizeof(v), "%u", unsigned(m.txTotal));
      kv(x2, y, L("pacotes tx", "packets tx"), v);
      y += 16;
      snprintf(v, sizeof(v), "%u / %u", unsigned(D.nodes->heardWithin(now, 3600000)),
               unsigned(D.nodes->heardWithin(now, 86400000)));
      kv(4, y, L("n\xC3\xB3s 1h / 24h", "nodes 1h / 24h"), v);
      snprintf(v, sizeof(v), "%.1f dB", m.avgSnr());
      kv(x2, y, L("SNR m\xC3\xA9" "dio", "avg SNR"), v, snrColor(m.avgSnr()));
      y += 16;
      snprintf(v, sizeof(v), "%.2f", m.avgHops());
      kv(4, y, L("saltos m\xC3\xA9" "dios", "avg hops"), v);
      if (m.dmSent) snprintf(v, sizeof(v), "%u%% (%u/%u)", unsigned(m.dmAcked * 100 / m.dmSent), unsigned(m.dmAcked), unsigned(m.dmSent));
      else snprintf(v, sizeof(v), "-");
      kv(x2, y, L("DMs entregues", "DMs delivered"), v);
      y += 16;
      snprintf(v, sizeof(v), "%.1f%%", m.channelUtilization(now));
      kv(4, y, "ChU", v);
      snprintf(v, sizeof(v), "%.2f%%", m.airUtilTx(now));
      kv(x2, y, L("TX \xC3\xBAltima hora", "TX last hour"), v, m.airUtilTx(now) > 8 ? C_RED : C_TEXT);
      y += 16;
      snprintf(v, sizeof(v), "%u / %u", unsigned(m.rxDecoded), unsigned(m.rxUndecodable));
      kv(4, y, L("decifrados / n\xC3\xA3o", "decoded / not"), v);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxDup));
      kv(x2, y, L("duplicados", "duplicates"), v);
      y += 22;
      float hrs[HOURS];
      float mx = 1;
      for (int i = 0; i < HOURS; i++) {
        const HourBucket* b = m.hour(now, HOURS - 1 - i);
        hrs[i] = b ? b->rx : 0;
        mx = max(mx, hrs[i]);
      }
      txt(4, y, L("pacotes por hora (24 h)", "packets per hour (24 h)"), C_DIM, F_SMALL);
      bars(4, y + 12, W - 8, BOTTOM - y - 16, hrs, HOURS, mx, C_BLUE);
      break;
    }
    case 1: {
      const Node* me = D.nodes->get(D.mesh->localNum());
      char id[12];
      mesh::nodeIdString(D.mesh->localNum(), id);
      snprintf(v, sizeof(v), "%s %s", me ? me->label() : "", id);
      kv(4, y, L("n\xC3\xB3", "node"), v, C_GOLD);
      y += 16;
      snprintf(v, sizeof(v), "%.3f MHz %s %s", D.mesh->frequency(), D.mesh->region().name, D.mesh->preset().name);
      kv(4, y, L("r\xC3\xA1" "dio", "radio"), v);
      y += 16;
      snprintf(v, sizeof(v), "%.2f V (%d%%)", power::voltage(), min(power::percent(), 100));
      kv(4, y, L("bateria", "battery"), v);
      y += 16;
      uint32_t up = D.mesh->uptimeS();
      snprintf(v, sizeof(v), "%ud %02uh %02um", unsigned(up / 86400), unsigned(up % 86400 / 3600), unsigned(up % 3600 / 60));
      kv(4, y, "uptime", v);
      y += 16;
      snprintf(v, sizeof(v), "%u KB / PSRAM %u KB", unsigned(ESP.getFreeHeap() / 1024), unsigned(ESP.getFreePsram() / 1024));
      kv(4, y, L("mem\xC3\xB3ria livre", "free memory"), v);
      y += 16;
      snprintf(v, sizeof(v), "%s", D.sdOk() ? L("presente", "present") : L("ausente", "absent"));
      kv(4, y, L("cart\xC3\xA3o SD", "SD card"), v, D.sdOk() ? C_ACCENT : C_DIM);
      y += 16;
      snprintf(v, sizeof(v), "%u", unsigned(D.mesh->queueLength()));
      kv(4, y, L("fila TX", "TX queue"), v);
      y += 16;
      size_t mine = 0, total = D.msgs->count();
      for (size_t i = 0; i < total; i++) mine += D.msgs->at(i).from == D.mesh->localNum();
      snprintf(v, sizeof(v), "%u %s \xC2\xB7 %u %s", unsigned(total - mine), L("recebidas", "received"),
               unsigned(mine), L("enviadas", "sent"));
      kv(4, y, L("mensagens", "messages"), v);
      break;
    }
    case 2: {
      float s[CHUTIL_SAMPLES];
      float mx = 5;
      int n = m.chutilCount;
      for (int i = 0; i < n; i++) {
        s[i] = m.chutil[(m.chutilHead + CHUTIL_SAMPLES - n + i) % CHUTIL_SAMPLES];
        mx = max(mx, s[i]);
      }
      snprintf(buf, sizeof(buf), "ChU %s %.1f%% \xC2\xB7 %s", L("agora", "now"), m.channelUtilization(now),
               L("amostra a cada 10 min", "sample every 10 min"));
      txt(4, y, buf, C_DIM, F_SMALL);
      if (n) bars(4, y + 12, W - 8, 70, s, n, mx, C_CYAN);
      else txt(W / 2, y + 40, L("primeira amostra aos 10 min", "first sample at 10 min"), C_DIM, F_SMALL, textdatum_t::top_center);
      y += 90;
      float duty[HOURS];
      for (int i = 0; i < HOURS; i++) {
        const HourBucket* b = m.hour(now, HOURS - 1 - i);
        duty[i] = b ? b->txAirMs / 36000.0f : 0;  // % da hora
      }
      const float limit = D.mesh->region().dutyCycle;
      snprintf(buf, sizeof(buf), "%s (%s %.0f%%)", L("duty cycle TX por hora", "TX duty cycle per hour"),
               L("limite", "limit"), limit);
      txt(4, y, buf, C_DIM, F_SMALL);
      bars(4, y + 12, W - 8, BOTTOM - y - 16, duty, HOURS, limit < 100 ? limit * 1.2f : 10, C_ORANGE, limit < 100 ? limit : -1);
      break;
    }
    case 3: {
      float s[SNR_BINS], r[RSSI_BINS], h[8];
      float ms = 1, mr = 1, mh = 1;
      for (int i = 0; i < SNR_BINS; i++) ms = max(ms, s[i] = float(m.snrHist[i]));
      for (int i = 0; i < RSSI_BINS; i++) mr = max(mr, r[i] = float(m.rssiHist[i]));
      for (int i = 0; i < 8; i++) mh = max(mh, h[i] = float(m.hopsHist[i]));
      txt(4, y, "SNR (-20 \xE2\x80\xA6 +12 dB)", C_DIM, F_SMALL);
      bars(4, y + 12, 150, 60, s, SNR_BINS, ms, C_ACCENT);
      txt(x2, y, "RSSI (-130 \xE2\x80\xA6 -30 dBm)", C_DIM, F_SMALL);
      bars(x2, y + 12, 154, 60, r, RSSI_BINS, mr, C_BLUE);
      y += 80;
      txt(4, y, L("saltos (0 \xE2\x80\xA6 7)", "hops (0 \xE2\x80\xA6 7)"), C_DIM, F_SMALL);
      bars(4, y + 12, 150, 50, h, 8, mh, C_GOLD);
      snprintf(v, sizeof(v), "%u", unsigned(m.hopExhausted));
      kv(x2, y + 12, L("hop limit esgotado", "hop limit exhausted"), v, m.hopExhausted ? C_ORANGE : C_TEXT);
      snprintf(v, sizeof(v), "%u / %u", unsigned(m.rxDirect), unsigned(m.rxRelayed));
      kv(x2, y + 30, L("directos / relay", "direct / relayed"), v);
      const char* hint = m.avgSnr() < -10 ? L("sinal fraco: antena/posi\xC3\xA7\xC3\xA3o", "weak signal: antenna/position")
                                          : L("sinal razo\xC3\xA1vel", "signal looks fine");
      if (m.snrN) txt(x2, y + 50, hint, C_DIM, F_SMALL);
      break;
    }
    case 4: {
      float p[PORT_SLOTS];
      float mx = 1;
      int n = 0;
      for (int i = 0; i < PORT_SLOTS; i++) {
        if (!m.portCount[i]) continue;
        p[n] = float(m.portCount[i]);
        mx = max(mx, p[n]);
        snprintf(buf, sizeof(buf), "%s", mesh::portName(m.portId[i]));
        txt(4, y + n * 13, buf, C_TEXT, F_SMALL);
        int bw = int(150 * p[n] / mx);
        n++;
        (void)bw;
      }
      for (int i = 0, k = 0; i < PORT_SLOTS; i++) {
        if (!m.portCount[i]) continue;
        int bw = int(140 * m.portCount[i] / mx);
        cv.fillRect(84, y + k * 13 + 2, max(1, bw), 9, C_BLUE);
        snprintf(buf, sizeof(buf), "%u", unsigned(m.portCount[i]));
        txt(88 + bw, y + k * 13, buf, C_DIM, F_SMALL);
        k++;
      }
      if (!n) txt(4, y, L("ainda sem tr\xC3\xA1" "fego decifrado", "no decoded traffic yet"), C_DIM);
      snprintf(v, sizeof(v), "%u / %u", unsigned(m.rxTotal - m.rxMqtt), unsigned(m.rxMqtt));
      kv(4, BOTTOM - 30, "RF / MQTT", v);
      snprintf(v, sizeof(v), "%u", unsigned(m.txRebroadcast));
      kv(x2, BOTTOM - 30, L("retransmitidos", "rebroadcast"), v);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxUndecodable));
      kv(4, BOTTOM - 14, L("n\xC3\xA3o decifrados", "undecoded"), v);
      break;
    }
    case 5: {
      if (m.dmSent) snprintf(v, sizeof(v), "%u/%u (%u%%)", unsigned(m.dmAcked), unsigned(m.dmSent), unsigned(m.dmAcked * 100 / m.dmSent));
      else snprintf(v, sizeof(v), "-");
      kv(4, y, L("DMs com ACK", "DMs ACKed"), v);
      y += 16;
      snprintf(v, sizeof(v), "%u", unsigned(m.dmFailed));
      kv(4, y, L("DMs falhadas", "DMs failed"), v, m.dmFailed ? C_RED : C_TEXT);
      y += 16;
      if (m.chSent) snprintf(v, sizeof(v), "%u/%u", unsigned(m.chConfirmed), unsigned(m.chSent));
      else snprintf(v, sizeof(v), "-");
      kv(4, y, L("canal confirmadas", "channel confirmed"), v);
      y += 16;
      snprintf(v, sizeof(v), "%u", unsigned(m.rxDup));
      kv(4, y, L("duplicados ouvidos", "duplicates heard"), v);
      y += 24;
      uint32_t avg, med, p90;
      txt(4, y, L("Lat\xC3\xAAncia envio \xE2\x86\x92 ACK", "Send \xE2\x86\x92 ACK latency"), C_ACCENT, F_BODY);
      y += 18;
      if (m.latency(avg, med, p90)) {
        snprintf(v, sizeof(v), "%.1f s", avg / 1000.0f);
        kv(4, y, L("m\xC3\xA9" "dia", "average"), v);
        y += 16;
        snprintf(v, sizeof(v), "%.1f s", med / 1000.0f);
        kv(4, y, L("mediana", "median"), v);
        y += 16;
        snprintf(v, sizeof(v), "%.1f s", p90 / 1000.0f);
        kv(4, y, "P90", v);
      } else {
        txt(4, y, L("sem DMs com ACK ainda", "no ACKed DMs yet"), C_DIM, F_SMALL);
      }
      break;
    }
    case 6: {
      // quem retransmite mais (byte relay_node → nó com esse último byte)
      txt(4, y, L("Quem retransmite mais", "Top relayers"), C_ACCENT, F_BODY);
      y += 16;
      uint8_t top[5] = {0};
      uint32_t cnt[5] = {0};
      for (int b = 1; b < 256; b++) {
        uint32_t c = m.relayCount[b];
        for (int k = 0; k < 5; k++) {
          if (c > cnt[k]) {
            for (int j = 4; j > k; j--) { cnt[j] = cnt[j - 1]; top[j] = top[j - 1]; }
            cnt[k] = c;
            top[k] = uint8_t(b);
            break;
          }
        }
      }
      for (int k = 0; k < 5 && cnt[k]; k++, y += 13) {
        const char* who = "?";
        for (size_t i = 0; i < D.nodes->count(); i++)
          if ((D.nodes->at(i).num & 0xFF) == top[k] && D.nodes->at(i).num != D.mesh->localNum()) { who = D.nodes->at(i).label(); break; }
        snprintf(buf, sizeof(buf), "%02x  %s  %u", top[k], who, unsigned(cnt[k]));
        txt(8, y, buf, C_TEXT, F_SMALL);
      }
      // alcance directo
      const GpsState& g = gps::state();
      const Node* far = nullptr;
      double farKm = 0;
      if (g.fix)
        for (size_t i = 0; i < D.nodes->count(); i++) {
          const Node& n = D.nodes->at(i);
          if (n.hops != 0 || !n.hasPos || n.viaMqtt || n.num == D.mesh->localNum()) continue;
          double km = haversineKm(g.lat, g.lon, n.lat(), n.lon());
          if (km > farKm) { farKm = km; far = &n; }
        }
      int yr = TOP + 40;
      txt(x2, TOP + 24, L("Alcance directo", "Direct range"), C_ACCENT, F_BODY);
      if (far) {
        fmtDist(farKm, v, sizeof(v));
        snprintf(buf, sizeof(buf), "%s %s (%.1f dB)", v, far->label(), far->snr);
        txt(x2, yr, buf, C_TEXT, F_SMALL);
      } else {
        txt(x2, yr, L("precisa de GPS e n\xC3\xB3s directos", "needs GPS and direct nodes"), C_DIM, F_SMALL);
      }
      yr += 20;
      txt(x2, yr, L("Liga\xC3\xA7\xC3\xB5" "es NeighborInfo", "NeighborInfo links"), C_ACCENT, F_BODY);
      yr += 16;
      for (uint8_t i = 0; i < m.linkCount && yr < BOTTOM - 12; i++, yr += 12) {
        snprintf(buf, sizeof(buf), "%s\xE2\x86\x94%s %.1f dB", nodeLabel(m.links[i].a), nodeLabel(m.links[i].b), m.links[i].snr);
        txt(x2, yr, buf, snrColor(m.links[i].snr), F_SMALL);
      }
      if (!m.linkCount) txt(x2, yr, L("nenhuma ouvida", "none heard"), C_DIM, F_SMALL);
      break;
    }
    case 7: {
      // bateria e hardware dos nós com telemetria
      int rows = 0;
      for (size_t i = 0; i < D.nodes->count() && y < BOTTOM - 12; i++) {
        const Node& n = D.nodes->at(i);
        if (!n.hasMetrics || n.num == D.mesh->localNum()) continue;
        snprintf(buf, sizeof(buf), "%s", n.label());
        txt(4, y, buf, C_TEXT, F_SMALL);
        float pct = n.metrics.batteryLevel > 100 ? 100 : float(n.metrics.batteryLevel);
        cv.drawRect(60, y + 1, 80, 9, C_LINE);
        cv.fillRect(61, y + 2, int(78 * pct / 100), 7, n.metrics.batteryLevel > 100 ? C_BLUE : (pct < 20 ? C_RED : C_ACCENT));
        if (n.metrics.batteryLevel > 100) snprintf(buf, sizeof(buf), "USB %.2fV", n.metrics.voltage);
        else snprintf(buf, sizeof(buf), "%u%% %.2fV", unsigned(n.metrics.batteryLevel), n.metrics.voltage);
        txt(146, y, buf, C_DIM, F_SMALL);
        snprintf(buf, sizeof(buf), "up %uh", unsigned(n.metrics.uptimeSeconds / 3600));
        txt(W - 6, y, buf, C_DIM, F_SMALL, textdatum_t::top_right);
        y += 13;
        rows++;
      }
      if (!rows) txt(4, y, L("nenhum n\xC3\xB3 enviou telemetria ainda", "no node sent telemetry yet"), C_DIM);
      break;
    }
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93 sec\xC3\xA7\xC3\xA3o", "\xE2\x86\x91\xE2\x86\x93 section"));
}

static void handleMetrics(const InputEvent& ev) {
  if (ev.kind == IN_UP) metricsPage = (metricsPage + METRICS_PAGES - 1) % METRICS_PAGES;
  else if (ev.kind == IN_DOWN || ev.kind == IN_CLICK) metricsPage = (metricsPage + 1) % METRICS_PAGES;
}

// ── campos editáveis (Automações e Configuração) ────────────────────────────
enum FieldType : uint8_t { FT_BOOL, FT_NUM, FT_ENUM, FT_TEXT, FT_ACTION, FT_HEADER };
struct FieldView {
  FieldType type;
  char label[40];
  char value[AUTO_TPL_LEN + 30];
};

static void drawFieldList(int count, int& sel, int& top, void (*get)(int, FieldView&), int bottom) {
  const int visible = (bottom - TOP - 2) / ROW;
  keepVisible(sel, top, visible);
  FieldView fv;
  char f[160];
  for (int i = 0; i < visible && top + i < count; i++) {
    const int idx = top + i;
    get(idx, fv);
    const int y = TOP + 2 + i * ROW;
    const bool s = idx == sel;
    if (fv.type == FT_HEADER) {
      txt(4, y + 1, fv.label, C_ACCENT, F_BODY);
      cv.drawFastHLine(4 + txtW(fv.label) + 6, y + 7, W - txtW(fv.label) - 20, C_LINE);
      continue;
    }
    if (s) cv.fillRect(0, y - 1, W - 4, ROW, editing ? C_MINE : C_SEL);
    txt(8, y, fv.label, fv.type == FT_ACTION ? C_GOLD : C_TEXT);
    const char* val = (s && editing && fv.type == FT_TEXT) ? editBuf : fv.value;
    char shown[200];
    snprintf(shown, sizeof(shown), "%s%s", val, (s && editing && fv.type == FT_TEXT) ? "_" : "");
    uint16_t vc = C_DIM;
    if (fv.type == FT_BOOL) vc = strcmp(fv.value, L("sim", "on")) == 0 ? C_ACCENT : C_DIM;
    if (s && editing) vc = C_TEXT;
    if (s && editing && fv.type == FT_TEXT) {
      // mostra o fim enquanto se escreve
      const char* p = shown;
      while (txtW(p) > 180 && *p) { p++; while ((uint8_t(*p) & 0xC0) == 0x80) p++; }
      txt(W - 8, y, p, vc, F_BODY, textdatum_t::top_right);
    } else {
      fit(shown, 180, f, sizeof(f));
      txt(W - 8, y, f, vc, F_BODY, textdatum_t::top_right);
    }
  }
  scrollbar(top, visible, count, TOP, bottom);
}

// ── Automações ──────────────────────────────────────────────────────────────
// Linhas: título, ligado, DMs, canais 0–7, intervalo, por minuto, MQTT,
// título, comandos, título, personalizados, título, registo.
static constexpr int B_ENABLED = 1, B_DM = 2, B_CH = 3;
static constexpr int B_COOLDOWN = B_CH + MAX_CHANNELS, B_PERMIN = B_COOLDOWN + 1, B_MQTT = B_PERMIN + 1;
static constexpr int B_H_CMD = B_MQTT + 1, B_CMD = B_H_CMD + 1, B_CMD_LAST = B_CMD + AUTO_BUILTINS - 1;
static constexpr int B_H_CUSTOM = B_CMD_LAST + 1, B_CUSTOM = B_H_CUSTOM + 1, B_CUSTOM_LAST = B_CUSTOM + AUTO_CUSTOM - 1;
static constexpr int B_H_LOG = B_CUSTOM_LAST + 1, BOT_FIXED = B_H_LOG + 1;
static bool isCmdRow(int i) { return i >= B_CMD && i <= B_CMD_LAST; }
static bool isCustomRow(int i) { return i >= B_CUSTOM && i <= B_CUSTOM_LAST; }

static void botGet(int i, FieldView& fv) {
  AutomationsCfg& a = config::get().automations;
  fv.value[0] = 0;
  fv.type = FT_BOOL;
  auto yes = [&](bool b) { snprintf(fv.value, sizeof(fv.value), "%s", b ? L("sim", "on") : L("n\xC3\xA3o", "off")); };
  if (i == 0) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Bot", "Bot")); }
  else if (i == B_ENABLED) { snprintf(fv.label, sizeof(fv.label), "%s", L("Automa\xC3\xA7\xC3\xB5" "es ligadas", "Automations on")); yes(a.enabled); }
  else if (i == B_DM) { snprintf(fv.label, sizeof(fv.label), "%s", L("Responder a DMs", "Answer DMs")); yes(a.dm); }
  else if (i < B_COOLDOWN) {
    int ch = i - B_CH;
    snprintf(fv.label, sizeof(fv.label), "%s %d (%s)", L("Canal", "Channel"), ch, D.mesh->channelName(ch));
    yes(a.channelMask & (1 << ch));
  } else if (i == B_COOLDOWN) {
    fv.type = FT_NUM;
    snprintf(fv.label, sizeof(fv.label), "%s", L("Intervalo por n\xC3\xB3 (s)", "Per-node cooldown (s)"));
    snprintf(fv.value, sizeof(fv.value), "%u", a.cooldownS);
  } else if (i == B_PERMIN) {
    fv.type = FT_NUM;
    snprintf(fv.label, sizeof(fv.label), "%s", L("Respostas por minuto", "Replies per minute"));
    snprintf(fv.value, sizeof(fv.value), "%u", a.maxPerMin);
  } else if (i == B_MQTT) { snprintf(fv.label, sizeof(fv.label), "%s", L("Ignorar MQTT", "Ignore MQTT")); yes(a.ignoreMqtt); }
  else if (i == B_H_CMD) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Comandos (w = quem, Enter = modelo)", "Commands (w = who, Enter = template)")); }
  else if (isCmdRow(i)) {
    int k = i - B_CMD;
    fv.type = FT_TEXT;
    snprintf(fv.label, sizeof(fv.label), "%s %s%s", a.cmd[k].enabled ? "\xE2\x97\x8F" : "\xE2\x97\x8B",
             autom::builtinLabel(k, config::get().lang), a.cmd[k].who == WHO_FAVORITES ? " \xE2\x98\x85" : "");
    snprintf(fv.value, sizeof(fv.value), "%s", a.cmd[k].tpl[0] ? a.cmd[k].tpl : autom::defaultTemplate(k, config::get().lang));
  } else if (i == B_H_CUSTOM) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Personalizados: palavra=resposta", "Custom: word=reply")); }
  else if (isCustomRow(i)) {
    int k = i - B_CUSTOM;
    fv.type = FT_TEXT;
    snprintf(fv.label, sizeof(fv.label), "%s #%d", a.custom[k].enabled ? "\xE2\x97\x8F" : "\xE2\x97\x8B", k + 1);
    if (a.custom[k].word[0]) snprintf(fv.value, sizeof(fv.value), "%s=%s", a.custom[k].word, a.custom[k].reply);
  } else if (i == B_H_LOG) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Registo", "Log")); }
  else {
    const autom::LogEntry& e = D.bot->log(size_t(i - BOT_FIXED));
    fv.type = FT_ACTION;
    char clock[16];
    fmtClock(e.epoch, clock, sizeof(clock));
    snprintf(fv.label, sizeof(fv.label), "%s %s %s", clock, nodeLabel(e.from), e.command);
    snprintf(fv.value, sizeof(fv.value), "%s %s", autom::outcomeLabel(e.outcome, config::get().lang), e.reply);
  }
}

static int botCount() { return BOT_FIXED + int(D.bot->logCount()); }

static void drawBot() {
  const int previewH = isCmdRow(botSel) ? 28 : 0;
  drawFieldList(botCount(), botSel, botTop, botGet, BOTTOM - previewH);
  if (previewH) {
    // pré-visualização com dados reais, como no MeshDeckWeb
    int k = botSel - B_CMD;
    AutomationsCfg& a = config::get().automations;
    const char* tpl = editing ? editBuf : (a.cmd[k].tpl[0] ? a.cmd[k].tpl : autom::defaultTemplate(k, config::get().lang));
    autom::View v;
    v.nodes = D.nodes;
    v.cfg = &config::get();
    v.nowMs = millis();
    v.localEpoch = localEpoch();
    const GpsState& g = gps::state();
    v.hasMyPos = g.fix;
    v.lat = g.lat;
    v.lon = g.lon;
    v.hasAlt = g.hasAlt;
    v.alt = int32_t(g.altM);
    v.batteryPct = power::percent();
    v.voltage = power::voltage();
    v.uptimeS = D.mesh->uptimeS();
    v.chUtil = D.metrics->channelUtilization(v.nowMs);
    v.airTx = D.metrics->airUtilTx(v.nowMs);
    char out[220], f[220];
    D.bot->preview(k, tpl, v, out, sizeof(out));
    char buf[240];
    snprintf(buf, sizeof(buf), "%s (%uB): %s", L("pr\xC3\xA9via", "preview"), unsigned(strlen(out)), out);
    cv.fillRect(0, BOTTOM - previewH, W, previewH, C_PANEL);
    char lines[2][120];
    int nl = wrap(buf, W - 8, lines, 2, F_SMALL);
    for (int i = 0; i < nl; i++) txt(4, BOTTOM - previewH + 2 + i * 12, lines[i], C_CYAN, F_SMALL);
    (void)f;
  }
  drawHint(editing ? L("Enter guardar \xC2\xB7 \xE2\x8C\xAB apagar \xC2\xB7 clique acento \xC2\xB7 vazio = modelo por defeito",
                       "Enter save \xC2\xB7 \xE2\x8C\xAB delete \xC2\xB7 click accent \xC2\xB7 empty = default template")
                   : L("clique alterar \xC2\xB7 espa\xC3\xA7o liga/desliga \xC2\xB7 w todos/favoritos \xC2\xB7 \xE2\x86\x90\xE2\x86\x92 n\xC3\xBAmeros",
                       "click change \xC2\xB7 space on/off \xC2\xB7 w all/favourites \xC2\xB7 \xE2\x86\x90\xE2\x86\x92 numbers"));
}

static void botCommitEdit() {
  AutomationsCfg& a = config::get().automations;
  if (isCmdRow(botSel)) {
    snprintf(a.cmd[botSel - B_CMD].tpl, AUTO_TPL_LEN, "%s", editBuf);
  } else if (isCustomRow(botSel)) {
    AutoCustomCfg& c = a.custom[botSel - B_CUSTOM];
    char* eq = strchr(editBuf, '=');
    if (eq) {
      *eq = 0;
      snprintf(c.word, sizeof(c.word), "%s", editBuf);
      snprintf(c.reply, sizeof(c.reply), "%s", eq + 1);
      c.enabled = c.word[0] != 0;
    } else {
      c.word[0] = c.reply[0] = 0;
      c.enabled = false;
    }
  }
  config::save();
}

static void handleBot(const InputEvent& ev) {
  AutomationsCfg& a = config::get().automations;
  const int count = botCount();
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') { botCommitEdit(); editing = false; }
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY) appendKey(editBuf, sizeof(editBuf), ev.key, AUTO_TPL_LEN - 1 + 26);
    else if (ev.kind == IN_CLICK) cycleAccent(editBuf, sizeof(editBuf));
    return;
  }
  FieldView fv;
  auto step = [&](int dir) {
    int s = botSel;
    do { s += dir; } while (s > 0 && s < count && (botGet(s, fv), fv.type == FT_HEADER));
    if (s >= 1 && s < count) botSel = s;
  };
  if (ev.kind == IN_UP) { step(-1); return; }
  if (ev.kind == IN_DOWN) { step(1); return; }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && (ev.key == '\r' || ev.key == ' '));
  const int delta = ev.kind == IN_RIGHT ? 1 : ev.kind == IN_LEFT ? -1 : 0;
  bool changed = false;
  if (botSel == B_ENABLED && click) { a.enabled = !a.enabled; changed = true; }
  else if (botSel == B_DM && click) { a.dm = !a.dm; changed = true; }
  else if (botSel >= B_CH && botSel < B_COOLDOWN && click) { a.channelMask ^= uint8_t(1 << (botSel - B_CH)); changed = true; }
  else if (botSel == B_COOLDOWN && (delta || click)) {
    int v = a.cooldownS + (delta ? delta : 1) * 5;
    a.cooldownS = uint16_t(v < 5 ? 5 : v > 3600 ? 3600 : v);
    changed = true;
  } else if (botSel == B_PERMIN && (delta || click)) {
    int v = a.maxPerMin + (delta ? delta : 1);
    a.maxPerMin = uint8_t(v < 1 ? 1 : v > 30 ? 30 : v);
    changed = true;
  } else if (botSel == B_MQTT && click) { a.ignoreMqtt = !a.ignoreMqtt; changed = true; }
  else if (isCmdRow(botSel)) {
    AutoCmdCfg& c = a.cmd[botSel - B_CMD];
    if (ev.kind == IN_KEY && ev.key == ' ') { c.enabled = !c.enabled; changed = true; }
    else if (ev.kind == IN_KEY && ev.key == 'w') { c.who = c.who == WHO_ALL ? WHO_FAVORITES : WHO_ALL; changed = true; }
    else if (click) {
      editing = true;
      snprintf(editBuf, sizeof(editBuf), "%s", c.tpl[0] ? c.tpl : autom::defaultTemplate(botSel - B_CMD, config::get().lang));
    }
  } else if (isCustomRow(botSel)) {
    AutoCustomCfg& c = a.custom[botSel - B_CUSTOM];
    if (ev.kind == IN_KEY && ev.key == ' ') { c.enabled = !c.enabled && c.word[0]; changed = true; }
    else if (ev.kind == IN_KEY && ev.key == 'w') { c.who = c.who == WHO_ALL ? WHO_FAVORITES : WHO_ALL; changed = true; }
    else if (click) {
      editing = true;
      if (c.word[0]) snprintf(editBuf, sizeof(editBuf), "%s=%s", c.word, c.reply);
      else editBuf[0] = 0;
    }
  }
  if (changed) config::save();
}

// ── Configuração ────────────────────────────────────────────────────────────
enum CfgField {
  CF_H_USER, CF_LONG, CF_SHORT, CF_LICENSED,
  CF_H_LORA, CF_REGION, CF_PRESET, CF_SLOT, CF_POWER, CF_HOPS, CF_ROLE, CF_BOOST,
  CF_H_CH, CF_IMPORT, CF_CH_FIRST, CF_CH_LAST = CF_CH_FIRST + MAX_CHANNELS * 3 - 1,
  CF_H_POS, CF_GPS, CF_PREC, CF_NI_MIN, CF_POS_MIN, CF_TEL_MIN,
  CF_H_SYS, CF_LANG, CF_TZ, CF_DST, CF_BRIGHT, CF_SCREEN, CF_SDLOG,
  CF_H_ACT, CF_SAVE, CF_NODEINFO, CF_CLEAR, CF_RESET, CF_REBOOT, CF_LAUNCHER,
  CF_COUNT
};
static bool cfgDirty = false;

// Três linhas por canal: activo, nome, PSK.
static bool isChField(int f) { return f >= CF_CH_FIRST && f <= CF_CH_LAST; }
static int chOf(int f) { return (f - CF_CH_FIRST) / 3; }
enum ChRow { CH_ENABLED, CH_NAME, CH_PSK };
static ChRow chRow(int f) { return ChRow((f - CF_CH_FIRST) % 3); }

static void pskText(const ChannelCfg& ch, char* out, size_t cap) {
  if (ch.pskLen == 0) { snprintf(out, cap, "%s", L("(sem cifra)", "(none)")); return; }
  mesh::base64Encode(ch.psk, ch.pskLen, out, cap);
}

static void cfgGet(int i, FieldView& fv) {
  Config& c = config::get();
  fv.value[0] = 0;
  fv.type = FT_ENUM;
  auto yes = [&](bool b) { fv.type = FT_BOOL; snprintf(fv.value, sizeof(fv.value), "%s", b ? L("sim", "on") : L("n\xC3\xA3o", "off")); };
  auto lab = [&](const char* pt, const char* en) { snprintf(fv.label, sizeof(fv.label), "%s", L(pt, en)); };
  auto num = [&](long v, const char* suffix = "") { fv.type = FT_NUM; snprintf(fv.value, sizeof(fv.value), "%ld%s", v, suffix); };
  switch (i) {
    case CF_H_USER: fv.type = FT_HEADER; lab("Utilizador", "User"); break;
    case CF_LONG: fv.type = FT_TEXT; lab("Nome longo", "Long name");
      snprintf(fv.value, sizeof(fv.value), "%s", c.longName[0] ? c.longName : nodeLong(D.mesh->localNum())); break;
    case CF_SHORT: fv.type = FT_TEXT; lab("Nome curto (4)", "Short name (4)");
      snprintf(fv.value, sizeof(fv.value), "%s", c.shortName[0] ? c.shortName : nodeLabel(D.mesh->localNum())); break;
    case CF_LICENSED: lab("Radioamador (licenciado)", "Licensed (ham)"); yes(c.isLicensed); break;
    case CF_H_LORA: fv.type = FT_HEADER; lab("LoRa", "LoRa"); break;
    case CF_REGION: lab("Regi\xC3\xA3o", "Region"); snprintf(fv.value, sizeof(fv.value), "%s", D.mesh->region().name); break;
    case CF_PRESET: lab("Preset", "Preset"); snprintf(fv.value, sizeof(fv.value), "%s", D.mesh->preset().name); break;
    case CF_SLOT: lab("Slot (0 = autom\xC3\xA1tico)", "Slot (0 = auto)"); num(c.slot);
      snprintf(fv.value + strlen(fv.value), sizeof(fv.value) - strlen(fv.value), " \xC2\xB7 %.3f MHz", D.mesh->frequency()); break;
    case CF_POWER: lab("Pot\xC3\xAAncia TX", "TX power"); num(c.txPower, " dBm"); break;
    case CF_HOPS: lab("Hop limit", "Hop limit"); num(c.hopLimit); break;
    case CF_ROLE: lab("Papel", "Role"); snprintf(fv.value, sizeof(fv.value), "%s", c.role == 0 ? "CLIENT" : "CLIENT_MUTE"); break;
    case CF_BOOST: lab("RX boosted gain", "RX boosted gain"); yes(c.rxBoostedGain); break;
    case CF_H_CH: fv.type = FT_HEADER; lab("Canais (PSK em Base64)", "Channels (PSK in Base64)"); break;
    case CF_IMPORT: fv.type = FT_ACTION; lab("Importar URL do SD", "Import URL from SD");
      snprintf(fv.value, sizeof(fv.value), "/meshdeck/channels.txt"); break;
    case CF_H_POS: fv.type = FT_HEADER; lab("Posi\xC3\xA7\xC3\xA3o e difus\xC3\xB5" "es", "Position & broadcasts"); break;
    case CF_GPS: lab("GPS", "GPS"); yes(c.gpsEnabled); break;
    case CF_PREC: lab("Precis\xC3\xA3o (bits, 0 = n\xC3\xA3o partilhar)", "Precision (bits, 0 = off)"); num(c.channel[0].positionPrecision); break;
    case CF_NI_MIN: lab("NodeInfo a cada (min)", "NodeInfo every (min)"); num(c.nodeInfoMin); break;
    case CF_POS_MIN: lab("Posi\xC3\xA7\xC3\xA3o a cada (min)", "Position every (min)"); num(c.positionMin); break;
    case CF_TEL_MIN: lab("Telemetria a cada (min)", "Telemetry every (min)"); num(c.telemetryMin); break;
    case CF_H_SYS: fv.type = FT_HEADER; lab("Sistema", "System"); break;
    case CF_LANG: lab("Idioma", "Language"); snprintf(fv.value, sizeof(fv.value), "%s", c.lang ? "English" : "Portugu\xC3\xAAs"); break;
    case CF_TZ: lab("Fuso (min)", "Timezone (min)"); num(c.tzMin); break;
    case CF_DST: lab("Hora de ver\xC3\xA3o UE", "EU summer time"); yes(c.euDst); break;
    case CF_BRIGHT: lab("Brilho (1\xE2\x80\x93" "16)", "Brightness (1\xE2\x80\x93" "16)"); num(c.brightness); break;
    case CF_SCREEN: lab("Desligar ecr\xC3\xA3 (s, 0 = nunca)", "Screen off (s, 0 = never)"); num(c.screenOffS); break;
    case CF_SDLOG: lab("Registo CSV no cart\xC3\xA3o", "CSV log on SD"); yes(c.sdLog); break;
    case CF_H_ACT: fv.type = FT_HEADER; lab("A\xC3\xA7\xC3\xB5" "es", "Actions"); break;
    case CF_SAVE: fv.type = FT_ACTION; lab("Guardar e aplicar", "Save & apply");
      snprintf(fv.value, sizeof(fv.value), "%s", cfgDirty ? L("altera\xC3\xA7\xC3\xB5" "es por guardar", "unsaved changes") : ""); break;
    case CF_NODEINFO: fv.type = FT_ACTION; lab("Enviar NodeInfo agora", "Send NodeInfo now"); break;
    case CF_CLEAR: fv.type = FT_ACTION; lab("Esquecer todos os n\xC3\xB3s", "Forget all nodes"); break;
    case CF_RESET: fv.type = FT_ACTION; lab("Repor valores por defeito", "Factory defaults"); break;
    case CF_REBOOT: fv.type = FT_ACTION; lab("Reiniciar", "Reboot"); break;
    default:
      if (!isChField(i)) break;
      {
        const int ch = chOf(i);
        const ChannelCfg& cc = c.channel[ch];
        switch (chRow(i)) {
          case CH_ENABLED:
            snprintf(fv.label, sizeof(fv.label), "%s %d%s", L("Canal", "Channel"), ch, ch == 0 ? L(" (prim\xC3\xA1rio)", " (primary)") : "");
            yes(ch == 0 || cc.enabled);
            break;
          case CH_NAME:
            fv.type = FT_TEXT;
            snprintf(fv.label, sizeof(fv.label), "  %s", L("nome", "name"));
            snprintf(fv.value, sizeof(fv.value), "%s", cc.name[0] ? cc.name : L("(do preset)", "(preset)"));
            break;
          case CH_PSK:
            fv.type = FT_TEXT;
            snprintf(fv.label, sizeof(fv.label), "  PSK");
            pskText(cc, fv.value, sizeof(fv.value));
            break;
        }
      }
      break;
    case CF_LAUNCHER: fv.type = FT_ACTION; lab("Voltar ao Launcher", "Back to Launcher"); break;
  }
}

static int regionIndex(uint8_t code) {
  for (int i = 0; mesh::regionAt(i); i++)
    if (mesh::regionAt(i)->code == code) return i;
  return 0;
}
static int presetIndex(uint8_t code) {
  for (int i = 0; mesh::presetAt(i); i++)
    if (mesh::presetAt(i)->code == code) return i;
  return 0;
}
static int countRegions() { int n = 0; while (mesh::regionAt(n)) n++; return n; }
static int countPresets() { int n = 0; while (mesh::presetAt(n)) n++; return n; }

template <typename T>
static void clampAdd(T& v, int delta, int lo, int hi) {
  int x = int(v) + delta;
  v = T(x < lo ? lo : x > hi ? hi : x);
}

static void cfgCommitEdit() {
  Config& c = config::get();
  switch (cfgSel) {
    case CF_LONG: snprintf(c.longName, sizeof(c.longName), "%s", editBuf); break;
    case CF_SHORT: snprintf(c.shortName, sizeof(c.shortName), "%.4s", editBuf); break;
    default:
      if (!isChField(cfgSel)) break;
      if (chRow(cfgSel) == CH_NAME) {
        snprintf(c.channel[chOf(cfgSel)].name, sizeof(c.channel[0].name), "%.11s", editBuf);
        break;
      }
      if (chRow(cfgSel) == CH_PSK) {
      ChannelCfg& ch = c.channel[chOf(cfgSel)];
      uint8_t key[32];
      int n = editBuf[0] ? mesh::base64Decode(editBuf, key, sizeof(key)) : 0;
      if (n < 0 || (n > 1 && n != 16 && n != 32)) { toast(L("PSK inv\xC3\xA1lida: 1, 16 ou 32 bytes", "Invalid PSK: 1, 16 or 32 bytes")); return; }
      memcpy(ch.psk, key, n);
      ch.pskLen = uint8_t(n);
      }
      break;
  }
  cfgDirty = true;
}

static void handleConfig(const InputEvent& ev) {
  Config& c = config::get();
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') { cfgCommitEdit(); editing = false; }
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY) appendKey(editBuf, sizeof(editBuf), ev.key, 60);
    else if (ev.kind == IN_CLICK) cycleAccent(editBuf, sizeof(editBuf));
    return;
  }
  FieldView fv;
  auto step = [&](int dir) {
    int s = cfgSel;
    do { s += dir; } while (s > 0 && s < CF_COUNT && (cfgGet(s, fv), fv.type == FT_HEADER));
    if (s >= 1 && s < CF_COUNT) cfgSel = s;
  };
  if (ev.kind == IN_UP) { step(-1); return; }
  if (ev.kind == IN_DOWN) { step(1); return; }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  const int delta = ev.kind == IN_RIGHT ? 1 : ev.kind == IN_LEFT ? -1 : (click ? 1 : 0);
  if (!delta && !click) return;
  bool changed = true;
  switch (cfgSel) {
    case CF_LONG: case CF_SHORT:
      if (!click) return;
      editing = true;
      cfgGet(cfgSel, fv);
      snprintf(editBuf, sizeof(editBuf), "%s", fv.value);
      changed = false;
      break;
    case CF_LICENSED: c.isLicensed = !c.isLicensed; break;
    case CF_REGION: {
      int n = countRegions();
      c.region = mesh::regionAt((regionIndex(c.region) + delta + n) % n)->code;
      break;
    }
    case CF_PRESET: {
      int n = countPresets();
      c.preset = mesh::presetAt((presetIndex(c.preset) + delta + n) % n)->code;
      break;
    }
    case CF_SLOT: {
      const mesh::Region* r = mesh::regionByCode(c.region);
      const mesh::Preset* p = mesh::presetByCode(c.preset);
      clampAdd(c.slot, delta, 0, int(mesh::numChannels(*r, *p)));
      break;
    }
    case CF_POWER: clampAdd(c.txPower, delta, -9, 22); break;
    case CF_HOPS: clampAdd(c.hopLimit, delta, 1, 7); break;
    case CF_ROLE: c.role = c.role == 0 ? 1 : 0; break;
    case CF_BOOST: c.rxBoostedGain = !c.rxBoostedGain; break;
    case CF_IMPORT: {
      if (!click) return;
      char err[48];
      int n = D.importChannels ? D.importChannels(err, sizeof(err)) : -1;
      if (n > 0) {
        snprintf(err, sizeof(err), "%d %s", n, L("canais importados e aplicados", "channels imported and applied"));
        cfgDirty = false;
      }
      toast(err);
      changed = false;
      break;
    }
    case CF_GPS: c.gpsEnabled = !c.gpsEnabled; break;
    case CF_PREC: clampAdd(c.channel[0].positionPrecision, delta, 0, 32); break;
    case CF_NI_MIN: clampAdd(c.nodeInfoMin, delta * 15, 0, 1440); break;
    case CF_POS_MIN: clampAdd(c.positionMin, delta * 5, 0, 1440); break;
    case CF_TEL_MIN: clampAdd(c.telemetryMin, delta * 5, 0, 1440); break;
    case CF_LANG: c.lang = c.lang ? 0 : 1; break;
    case CF_TZ: clampAdd(c.tzMin, delta * 30, -720, 840); break;
    case CF_DST: c.euDst = !c.euDst; break;
    case CF_BRIGHT: clampAdd(c.brightness, delta, 1, 16); backlightSet(c.brightness); break;
    case CF_SCREEN: clampAdd(c.screenOffS, delta * 30, 0, 3600); break;
    case CF_SDLOG: c.sdLog = !c.sdLog; break;
    case CF_SAVE:
      if (!click) return;
      D.applyConfig();
      cfgDirty = false;
      toast(L("Guardado e aplicado", "Saved and applied"));
      changed = false;
      break;
    case CF_NODEINFO:
      if (!click) return;
      D.mesh->sendNodeInfo();
      toast(L("NodeInfo enviada", "NodeInfo sent"));
      changed = false;
      break;
    case CF_CLEAR:
      if (!click) return;
      D.nodes->clear();
      D.mesh->applyConfig();  // volta a criar o nó local
      toast(L("N\xC3\xB3s esquecidos", "Nodes forgotten"));
      changed = false;
      break;
    case CF_RESET:
      if (!click) return;
      config::reset();
      D.applyConfig();
      toast(L("Valores por defeito", "Defaults restored"));
      changed = false;
      break;
    case CF_REBOOT:
      if (!click) return;
      D.reboot();
      return;
    case CF_LAUNCHER:
      if (!click) return;
      if (!D.rebootToLauncher()) toast(L("Launcher n\xC3\xA3o encontrado", "Launcher not found"));
      return;
    default:
      if (!isChField(cfgSel)) { changed = false; break; }
      if (chRow(cfgSel) == CH_ENABLED) {
        if (chOf(cfgSel) == 0) { changed = false; break; }  // o primário está sempre activo
        if (!click && !delta) return;
        c.channel[chOf(cfgSel)].enabled = !c.channel[chOf(cfgSel)].enabled;
      } else {
        if (!click) return;
        editing = true;
        cfgGet(cfgSel, fv);
        if (strchr(fv.value, '(')) editBuf[0] = 0;
        else snprintf(editBuf, sizeof(editBuf), "%s", fv.value);
        changed = false;
      }
  }
  if (changed) cfgDirty = true;
}

static void drawConfig() {
  drawFieldList(CF_COUNT, cfgSel, cfgTop, cfgGet, BOTTOM);
  drawHint(editing ? L("Enter confirmar \xC2\xB7 \xE2\x8C\xAB apagar \xC2\xB7 clique acento", "Enter confirm \xC2\xB7 \xE2\x8C\xAB delete \xC2\xB7 click accent")
                   : L("\xE2\x86\x90\xE2\x86\x92 mudar \xC2\xB7 clique editar \xC2\xB7 no fim: Guardar e aplicar",
                       "\xE2\x86\x90\xE2\x86\x92 change \xC2\xB7 click edit \xC2\xB7 then Save & apply"));
}

// ── Sniffer ─────────────────────────────────────────────────────────────────
static void drawSniffer() {
  const Mesh& m = *D.mesh;
  char buf[120], f[120];
  const size_t n = m.logCount();
  if (snifSel >= int(n)) snifSel = n ? int(n) - 1 : 0;
  if (snifDetail && n) {
    const PacketLog& p = m.log(snifSel);
    int y = TOP + 4;
    char a[12], b[12];
    mesh::nodeIdString(p.from, a);
    if (p.to == mesh::BROADCAST) snprintf(b, sizeof(b), "^all");
    else mesh::nodeIdString(p.to, b);
    snprintf(buf, sizeof(buf), "%s %s \xE2\x86\x92 %s", p.tx ? "TX" : "RX", a, b);
    txt(4, y, buf, C_ACCENT, F_TITLE);
    y += 22;
    snprintf(buf, sizeof(buf), "%s %s \xC2\xB7 %s %s", L("de", "from"), nodeLong(p.from), L("para", "to"),
             p.to == mesh::BROADCAST ? L("todos", "all") : nodeLong(p.to));
    fit(buf, W - 8, f, sizeof(f));
    txt(4, y, f, C_TEXT);
    y += ROW;
    snprintf(buf, sizeof(buf), "id %08x \xC2\xB7 %u bytes \xC2\xB7 %s %s", unsigned(p.id), p.len,
             L("porta", "port"), p.port == 0xFFFF ? L("cifrado", "encrypted") : mesh::portName(p.port));
    txt(4, y, buf, C_TEXT);
    y += ROW;
    snprintf(buf, sizeof(buf), "hop_limit %u \xC2\xB7 hop_start %u \xC2\xB7 %s %d \xC2\xB7 relay %02x", p.hopLimit, p.hopStart,
             L("saltos", "hops"), p.hops, p.relayNode);
    txt(4, y, buf, C_TEXT);
    y += ROW;
    if (!p.tx) {
      snprintf(buf, sizeof(buf), "SNR %.2f dB \xC2\xB7 RSSI %d dBm \xC2\xB7 %s %d", p.snr, p.rssi, L("canal", "channel"), p.channel);
      txt(4, y, buf, snrColor(p.snr));
      y += ROW;
    }
    snprintf(buf, sizeof(buf), "want_ack %d \xC2\xB7 mqtt %d \xC2\xB7 %s %d", p.wantAck, p.viaMqtt, L("duplicado", "duplicate"), p.duplicate);
    txt(4, y, buf, C_DIM);
    y += ROW + 4;
    char lines[4][120];
    int nl = wrap(p.summary, W - 8, lines, 4);
    for (int i = 0; i < nl; i++, y += 14) txt(4, y, lines[i], C_CYAN);
    drawHint(L("\xE2\x8C\xAB voltar", "\xE2\x8C\xAB back"));
    return;
  }
  const int visible = (BOTTOM - TOP - 2) / 13;
  int top = 0;
  keepVisible(snifSel, top, visible);
  for (int i = 0; i < visible && top + i < int(n); i++) {
    const PacketLog& p = m.log(top + i);
    const int y = TOP + 2 + i * 13;
    if (top + i == snifSel) cv.fillRect(0, y - 1, W - 4, 13, C_SEL);
    char clock[16];
    fmtClock(p.epoch ? p.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    txt(4, y, clock, C_DIM, F_SMALL);
    txt(34, y, p.tx ? "TX" : "RX", p.tx ? C_GOLD : C_BLUE, F_SMALL);
    snprintf(buf, sizeof(buf), "%s", p.tx ? nodeLabel(p.to == mesh::BROADCAST ? D.mesh->localNum() : p.to) : nodeLabel(p.from));
    fit(buf, 40, f, sizeof(f), F_SMALL);
    txt(50, y, f, C_TEXT, F_SMALL);
    const char* port = p.port == 0xFFFF ? "\xF0\x9F\x94\x92" : mesh::portName(p.port);
    txt(94, y, p.port == 0xFFFF ? L("cifrado", "crypt") : port, p.duplicate ? C_DIM : C_TEXT, F_SMALL);
    if (!p.tx) {
      snprintf(buf, sizeof(buf), "%.1f/%d", p.snr, p.rssi);
      txt(196, y, buf, snrColor(p.snr), F_SMALL, textdatum_t::top_right);
      snprintf(buf, sizeof(buf), "%dh", p.hops);
      txt(214, y, buf, C_DIM, F_SMALL, textdatum_t::top_right);
    }
    fit(p.summary, W - 224, f, sizeof(f), F_SMALL);
    txt(220, y, f, C_DIM, F_SMALL);
  }
  if (!n) txt(W / 2, 100, L("\xC3\x80 escuta\xE2\x80\xA6", "Listening\xE2\x80\xA6"), C_DIM, F_BODY, textdatum_t::top_center);
  scrollbar(top, visible, int(n), TOP, BOTTOM);
  drawHint(L("clique detalhes \xC2\xB7 tudo vai tamb\xC3\xA9m para /meshdeck/packets.csv", "click details \xC2\xB7 also logged to /meshdeck/packets.csv"));
}

static void handleSniffer(const InputEvent& ev) {
  if (snifDetail) {
    if (ev.kind == IN_KEY && ev.key == 0x08) snifDetail = false;
    else if (ev.kind == IN_UP && snifSel > 0) snifSel--;
    else if (ev.kind == IN_DOWN) snifSel++;
    return;
  }
  if (ev.kind == IN_UP && snifSel > 0) snifSel--;
  else if (ev.kind == IN_DOWN && snifSel + 1 < int(D.mesh->logCount())) snifSel++;
  else if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) snifDetail = D.mesh->logCount() > 0;
}

// ── ciclo ───────────────────────────────────────────────────────────────────
static bool textEntryActive() {
  return editing || (tab == T_MSGS && inChat);
}

// ← → mudam de separador, excepto onde servem para mudar valores.
static bool arrowsChangeValues() {
  if (editing) return true;
  if (tab == T_CONFIG) {
    FieldView fv;
    cfgGet(cfgSel, fv);
    return fv.type == FT_NUM || fv.type == FT_ENUM;
  }
  if (tab == T_BOT) return botSel == B_COOLDOWN || botSel == B_PERMIN;
  return false;
}

void handle(const InputEvent& ev) {
  if (ev.kind == IN_NONE) return;
  // Primeiro toque com o ecrã desligado só o acorda.
  if (!screenOn) {
    screenOn = true;
    backlightSet(config::get().brightness);
    dirty = true;
    return;
  }
  dirty = true;
  if ((ev.kind == IN_LEFT || ev.kind == IN_RIGHT) && !arrowsChangeValues() && !(tab == T_MSGS && inChat && compose[0])) {
    int d = ev.kind == IN_RIGHT ? 1 : -1;
    tab = Tab((tab + d + T_COUNT) % T_COUNT);
    nodeDetail = snifDetail = false;
    return;
  }
  // Atalhos 1–9 para os separadores quando não se está a escrever.
  if (ev.kind == IN_KEY && !textEntryActive() && ev.key >= '1' && ev.key <= '9') {
    tab = Tab(ev.key - '1');
    nodeDetail = snifDetail = false;
    return;
  }
  switch (tab) {
    case T_NODES: handleNodes(ev); break;
    case T_MSGS: handleMsgs(ev); break;
    case T_MAP: handleMap(ev); break;
    case T_NAV: handleNav(ev); break;
    case T_TRACE: handleTrace(ev); break;
    case T_METRICS: handleMetrics(ev); break;
    case T_BOT: handleBot(ev); break;
    case T_SNIFFER: handleSniffer(ev); break;
    case T_CONFIG: handleConfig(ev); break;
    default: break;
  }
}

static uint32_t lastMsgsVersion = 0, lastLogVersion = 0, lastBotVersion = 0;

void loop() {
  const uint32_t now = millis();
  const Config& c = config::get();
  if (screenOn && c.screenOffS && !textEntryActive() && now - input::lastActivityMs() > c.screenOffS * 1000UL) {
    screenOn = false;
    backlightSet(0);
  }
  // Mensagem nova acorda o ecrã.
  if (D.msgs->version() != lastMsgsVersion) {
    lastMsgsVersion = D.msgs->version();
    dirty = true;
    if (!screenOn && D.msgs->unreadTotal(D.mesh->localNum())) {
      screenOn = true;
      backlightSet(c.brightness);
    }
    if (tab == T_MSGS && inChat) D.msgs->markRead(chatKey, D.mesh->localNum());
  }
  if (D.mesh->logVersion() != lastLogVersion) {
    lastLogVersion = D.mesh->logVersion();
    if (tab != T_MSGS) dirty = true;
  }
  if (D.bot->version() != lastBotVersion) { lastBotVersion = D.bot->version(); dirty = true; }
  if (toastText[0] && now > toastUntil) { toastText[0] = 0; dirty = true; }
  if (!screenOn) return;
  // Redesenha no máximo a 8 fps; e uma vez por segundo para relógios e idades.
  if ((!dirty && now - lastDraw < 1000) || now - lastDraw < 120) return;
  dirty = false;
  lastDraw = now;
  cv.fillScreen(C_BG);
  switch (tab) {
    case T_NODES: drawNodes(); break;
    case T_MSGS: inChat ? drawChat() : drawConvList(); break;
    case T_MAP: drawMap(); break;
    case T_NAV: drawNav(); break;
    case T_TRACE: drawTrace(); break;
    case T_METRICS: drawMetrics(); break;
    case T_BOT: drawBot(); break;
    case T_SNIFFER: drawSniffer(); break;
    case T_CONFIG: drawConfig(); break;
    default: break;
  }
  drawTopBar();
  drawToast();
  cv.pushSprite(0, 0);
}

void splash(const char* line) {
  static int y = 70;
  if (y == 70) {
    cv.fillScreen(C_BG);
    txt(W / 2, 24, "MeshDeck", C_ACCENT, F_BIG, textdatum_t::top_center);
    txt(W / 2, 54, "T-Deck \xC2\xB7 Meshtastic standalone", C_DIM, F_BODY, textdatum_t::top_center);
  }
  txt(20, y, line, C_TEXT, F_BODY);
  y += 15;
  cv.pushSprite(0, 0);
}

void begin(const Deps& deps) {
  D = deps;
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(C_BG);
  cv.setColorDepth(16);
  cv.setPsram(true);
  cv.createSprite(W, H);
  backlightSet(config::get().brightness);
}

}  // namespace ui

// ── retroiluminação por pulsos (exemplo LilyGO T-Deck) ──────────────────────
void backlightSet(uint8_t value) {
  static uint8_t level = 0;
  static constexpr uint8_t steps = 16;
  if (value > steps) value = steps;
  pinMode(PIN_TFT_BL, OUTPUT);
  if (value == 0) {
    digitalWrite(PIN_TFT_BL, LOW);
    delay(3);
    level = 0;
    return;
  }
  if (level == 0) {
    digitalWrite(PIN_TFT_BL, HIGH);
    level = steps;
    delayMicroseconds(30);
  }
  int from = steps - level, to = steps - value;
  int num = (steps + to - from) % steps;
  for (int i = 0; i < num; i++) {
    digitalWrite(PIN_TFT_BL, LOW);
    digitalWrite(PIN_TFT_BL, HIGH);
  }
  level = value;
}
