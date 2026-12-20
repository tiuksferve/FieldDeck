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

#include <functional>

#include "app/config.h"
#include "app/platform.h"
#include "hw/gps.h"
#include "hw/power.h"
#include "hw/storage.h"
#include "ui/display.h"
#include "ui/fonts/inter_10.h"
#include "ui/fonts/inter_12.h"
#include "ui/fonts/interb_10.h"
#include "ui/fonts/interb_12.h"
#include "ui/fonts/interb_16.h"
#include "ui/fonts/interb_34.h"

namespace ui {

// ── aparência ───────────────────────────────────────────────────────────────
// Modo escuro, superfícies em camadas e o verde Meshtastic como destaque.
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
static constexpr uint16_t C_BG = rgb(13, 16, 21);
static constexpr uint16_t C_PANEL = rgb(22, 27, 34);    // superfície (cartões, barras)
static constexpr uint16_t C_PANEL2 = rgb(30, 37, 47);   // superfície elevada (seleção)
static constexpr uint16_t C_LINE = rgb(41, 49, 61);     // divisórias
static constexpr uint16_t C_TEXT = rgb(232, 235, 240);
static constexpr uint16_t C_DIM = rgb(139, 149, 165);
static constexpr uint16_t C_FAINT = rgb(90, 100, 116);
static constexpr uint16_t C_ACCENT = rgb(103, 234, 148);  // verde Meshtastic
static constexpr uint16_t C_ACCENT_D = rgb(31, 59, 43);
static constexpr uint16_t C_BLUE = rgb(74, 163, 255);
static constexpr uint16_t C_BLUE_D = rgb(27, 51, 80);
static constexpr uint16_t C_GOLD = rgb(245, 197, 66);
static constexpr uint16_t C_GOLD_D = rgb(58, 46, 18);
static constexpr uint16_t C_RED = rgb(255, 92, 92);
static constexpr uint16_t C_ORANGE = rgb(255, 169, 77);
static constexpr uint16_t C_CYAN = rgb(77, 216, 230);
static constexpr uint16_t C_PURPLE = rgb(180, 140, 255);
static constexpr uint16_t C_SEL = C_PANEL2;
static constexpr uint16_t C_MINE = C_BLUE_D;

// Inter (SIL OFL) em VLW suavizado, gerado por tools/mkvlw.py.
static lgfx::VLWfont vR10, vR12, vB10, vB12, vB16, vB34;
static lgfx::PointerWrapper pR10, pR12, pB10, pB12, pB16, pB34;
static const lgfx::IFont* const F_SMALL = &vR10;
static const lgfx::IFont* const F_BODY = &vR12;
static const lgfx::IFont* const F_SMALLB = &vB10;
static const lgfx::IFont* const F_BOLD = &vB12;
static const lgfx::IFont* const F_TITLE = &vB16;
static const lgfx::IFont* const F_BIG = &vB34;

static void loadFonts() {
  pR10.set(inter_10, sizeof(inter_10));
  pR12.set(inter_12, sizeof(inter_12));
  pB10.set(interb_10, sizeof(interb_10));
  pB12.set(interb_12, sizeof(interb_12));
  pB16.set(interb_16, sizeof(interb_16));
  pB34.set(interb_34, sizeof(interb_34));
  vR10.loadFont(&pR10);
  vR12.loadFont(&pR12);
  vB10.loadFont(&pB10);
  vB12.loadFont(&pB12);
  vB16.loadFont(&pB16);
  vB34.loadFont(&pB34);
}

static constexpr int W = TFT_W, H = TFT_H;
static constexpr int TOP = 23, BOTTOM = H - 18;  // área útil: TOP … BOTTOM
static constexpr int ROW = 16;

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
static float mapKmPerPx = 0;  // radar: 0 = automático
static int mapZoom = 0;       // mosaicos: 0 = automático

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
      const bool space = cp == ' ' || cp == '\n' || cp == '\t';
      if (space) {
        if (o && out[o - 1] != ' ') out[o++] = ' ';  // sem espaços duplos (ex.: emoji retirado)
      } else {
        for (int i = 0; i < n; i++) out[o++] = char(p[i]);
      }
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

// ── ícones desenhados (a fonte não tem estes símbolos) ──────────────────────
static void icBattery(int x, int y, int pct) {  // 21×10
  const bool usb = pct > 100;
  uint16_t c = usb ? C_BLUE : pct <= 15 ? C_RED : pct < 35 ? C_GOLD : C_ACCENT;
  cv.drawRoundRect(x, y, 19, 10, 2, C_DIM);
  cv.fillRect(x + 19, y + 3, 2, 4, C_DIM);
  int w = usb ? 15 : 15 * (pct < 0 ? 0 : pct) / 100;
  if (w > 0) cv.fillRoundRect(x + 2, y + 2, w, 6, 1, c);
}
static void icSignal(int x, int y, float snr, bool mqtt = false) {  // 15×9
  int lvl = snr > 5 ? 4 : snr > 0 ? 3 : snr > -7 ? 2 : snr > -13 ? 1 : 0;
  uint16_t on = mqtt ? C_PURPLE : lvl >= 3 ? C_ACCENT : lvl == 2 ? C_GOLD : C_RED;
  for (int i = 0; i < 4; i++) {
    int bh = 3 + i * 2;
    cv.fillRoundRect(x + i * 4, y + 9 - bh, 3, bh, 1, i < lvl ? on : C_LINE);
  }
}
static void icEnvelope(int x, int y, uint16_t c) {  // 14×10
  cv.drawRoundRect(x, y, 14, 10, 2, c);
  cv.drawLine(x + 1, y + 1, x + 7, y + 6, c);
  cv.drawLine(x + 12, y + 1, x + 7, y + 6, c);
}
static void icGps(int x, int y, uint16_t c) {  // 12×12, centro em (x+5, y+5)
  cv.drawCircle(x + 5, y + 5, 4, c);
  cv.fillCircle(x + 5, y + 5, 1, c);
  cv.drawFastVLine(x + 5, y - 1, 2, c);
  cv.drawFastVLine(x + 5, y + 10, 2, c);
  cv.drawFastHLine(x - 1, y + 5, 2, c);
  cv.drawFastHLine(x + 10, y + 5, 2, c);
}
static void icStar(int x, int y, int r, uint16_t c) {  // centro em (x, y)
  float px[10], py[10];
  for (int i = 0; i < 10; i++) {
    float a = -float(M_PI) / 2 + i * float(M_PI) / 5;
    float rr = i % 2 ? r * 0.45f : r;
    px[i] = x + rr * cosf(a);
    py[i] = y + rr * sinf(a);
  }
  for (int i = 0; i < 10; i++)
    cv.fillTriangle(x, y, int(px[i]), int(py[i]), int(px[(i + 1) % 10]), int(py[(i + 1) % 10]), c);
}
static void icCheck(int x, int y, uint16_t c, bool twice = false) {  // 8×7 (12×7 duplo)
  for (int k = 0; k < (twice ? 2 : 1); k++) {
    int o = k * 4;
    cv.drawLine(x + o, y + 4, x + 2 + o, y + 6, c);
    cv.drawLine(x + 2 + o, y + 6, x + 7 + o, y + 1, c);
  }
}
static void icLock(int x, int y, uint16_t c) {  // 8×10
  cv.drawCircle(x + 4, y + 3, 3, c);
  cv.fillRoundRect(x, y + 4, 9, 6, 1, c);
}
static void icPin(int x, int y, uint16_t c) {  // ponta em (x, y)
  cv.fillCircle(x, y - 9, 6, c);
  cv.fillTriangle(x - 5, y - 6, x + 5, y - 6, x, y, c);
  cv.fillCircle(x, y - 9, 2, C_BG);
}

// Cor estável por nó (para o rótulo com o nome curto).
static uint16_t nodeColor(uint32_t num) {
  static const uint16_t p[] = {rgb(61, 190, 122), rgb(59, 143, 224), rgb(224, 169, 59), rgb(201, 89, 155),
                               rgb(140, 108, 230), rgb(47, 179, 194), rgb(224, 112, 59), rgb(111, 158, 58)};
  return p[(num * 2654435761u) >> 29];
}

// Rótulo arredondado com o nome curto do nó. w = 0: largura do texto.
static int badge(int x, int y, const char* text, uint16_t bg, int w = 0, int h = 16, uint16_t fg = C_BG,
                 const lgfx::IFont* f = F_SMALLB) {
  char t[24];
  displayText(text, t, sizeof(t));
  if (!t[0]) snprintf(t, sizeof(t), "?");
  int tw = txtW(t, f);
  if (!w) w = tw + 10;
  cv.fillRoundRect(x, y, w, h, 4, bg);
  txt(x + w / 2, y + h / 2 + 1, t, fg, f, textdatum_t::middle_center);
  return w;
}
static const char* shortLabel(uint32_t num) {
  const Node* n = D.nodes->get(num);
  if (n && n->shortName[0]) return n->shortName;
  static char buf[6];
  snprintf(buf, sizeof(buf), "%04x", unsigned(num & 0xFFFF));
  return buf;
}
static int nodeBadge(int x, int y, uint32_t num, int w = 0, int h = 16, const lgfx::IFont* f = F_SMALLB) {
  return badge(x, y, shortLabel(num), nodeColor(num), w, h, C_BG, f);
}

// Pílula de estado (texto colorido sobre fundo escuro da mesma cor).
static int pill(int x, int y, const char* text, uint16_t fg, uint16_t bg) {
  int w = txtW(text, F_SMALL) + 12;
  cv.fillRoundRect(x, y, w, 15, 7, bg);
  txt(x + w / 2, y + 8, text, fg, F_SMALL, textdatum_t::middle_center);
  return w;
}

// Título de secção: texto discreto e uma linha até à margem.
static void sectionLabel(int x, int y, const char* s, int right = W - 8) {
  txt(x, y, s, C_DIM, F_SMALLB, textdatum_t::middle_left);
  int lx = x + txtW(s, F_SMALLB) + 6;
  if (lx < right) cv.drawFastHLine(lx, y, right - lx, C_LINE);
}

static const char* hwName(uint8_t hw) {
  switch (hw) {
    case 4: return "T-Beam";
    case 7: return "T-Echo";
    case 9: return "RAK4631";
    case 10: return "Heltec V2.1";
    case 12: return "T-Beam S3";
    case 16: return "T3-S3";
    case 25: return "Station G1";
    case 31: return "Station G2";
    case 39: return "DIY";
    case 43: return "Heltec V3";
    case 44: return "Heltec WSL V3";
    case 48: return "Wireless Tracker";
    case 49: return "Wireless Paper";
    case 50: return "T-Deck";
    case 51: return "T-Watch S3";
    case 69: return "Mesh Node T114";
    case 71: return "T1000-E";
    case 81: return "XIAO S3";
    case 84: return "WisMesh Tap";
    case 89: return "ThinkNode M1";
    case 255: return "privado";
    default: return nullptr;
  }
}
static const char* roleName(uint8_t r) {
  static const char* const n[] = {"CLIENT", "CLIENT_MUTE", "ROUTER", "ROUTER_CLIENT", "REPEATER", "TRACKER", "SENSOR",
                                  "TAK", "CLIENT_HIDDEN", "LOST_AND_FOUND", "TAK_TRACKER", "ROUTER_LATE", "CLIENT_BASE"};
  return r < sizeof(n) / sizeof(n[0]) ? n[r] : "?";
}

// ── moldura ─────────────────────────────────────────────────────────────────
static void drawTopBar() {
  cv.fillRect(0, 0, W, TOP - 1, C_PANEL);
  cv.drawFastHLine(0, TOP - 1, W, C_LINE);
  char buf[48];
  const char* name = tabName(tab);
  txt(8, 11, name, C_TEXT, F_BOLD, textdatum_t::middle_left);
  // pontos: em que separador estamos
  int x = 8 + txtW(name, F_BOLD) + 8;
  for (int i = 0; i < T_COUNT; i++) {
    if (i == tab) cv.fillRoundRect(x, 9, 9, 4, 2, C_ACCENT);
    else cv.fillCircle(x + 1, 11, 1, C_FAINT);
    x += i == tab ? 12 : 6;
  }
  int r = W - 6;
  // bateria
  int pct = power::percent();
  if (pct > 100) snprintf(buf, sizeof(buf), "USB");
  else snprintf(buf, sizeof(buf), "%d%%", pct < 0 ? 0 : pct);
  txt(r, 11, buf, pct >= 0 && pct <= 15 ? C_RED : C_TEXT, F_SMALL, textdatum_t::middle_right);
  r -= txtW(buf, F_SMALL) + 4 + 21;
  icBattery(r, 6, pct);
  r -= 8;
  fmtClock(localEpoch(), buf, sizeof(buf));
  txt(r, 11, buf, C_TEXT, F_BOLD, textdatum_t::middle_right);
  r -= txtW(buf, F_BOLD) + 8;
  const GpsState& g = gps::state();
  uint16_t gc = g.fix ? C_ACCENT : (g.present ? C_GOLD : C_FAINT);
  snprintf(buf, sizeof(buf), "%u", g.sats);
  txt(r, 11, buf, gc, F_SMALL, textdatum_t::middle_right);
  r -= txtW(buf, F_SMALL) + 14;
  icGps(r, 6, gc);
  r -= 8;
  size_t unread = D.msgs->unreadTotal(D.mesh->localNum());
  if (unread && r > x + 30) {
    snprintf(buf, sizeof(buf), "%u", unsigned(unread));
    txt(r, 11, buf, C_GOLD, F_BOLD, textdatum_t::middle_right);
    r -= txtW(buf, F_BOLD) + 17;
    icEnvelope(r, 6, C_GOLD);
    r -= 8;
  }
  if (!D.radioOk()) badge(r - 36, 3, "LoRa!", C_RED, 36);
  else if (D.mesh->dutyCycleBlocked()) badge(r - 36, 3, "DUTY", C_ORANGE, 36);
}

// Barra de teclas: "Tecla|o que faz;Tecla|o que faz;texto solto".
static void drawHint(const char* s) {
  cv.fillRect(0, BOTTOM, W, H - BOTTOM, C_PANEL);
  cv.drawFastHLine(0, BOTTOM, W, C_LINE);
  int x = 6;
  const int y = BOTTOM + 3;
  char seg[96];
  while (*s && x < W - 10) {
    const char* e = strchr(s, ';');
    size_t n = e ? size_t(e - s) : strlen(s);
    if (n >= sizeof(seg)) n = sizeof(seg) - 1;
    memcpy(seg, s, n);
    seg[n] = 0;
    s += n + (e ? 1 : 0);
    char* bar = strchr(seg, '|');
    const char* label = seg;
    if (bar) {
      *bar = 0;
      label = bar + 1;
      int kw = txtW(seg, F_SMALL) + 8;
      if (kw < 14) kw = 14;
      cv.fillRoundRect(x, y, kw, 13, 3, C_PANEL2);
      cv.drawRoundRect(x, y, kw, 13, 3, C_LINE);
      txt(x + kw / 2, y + 7, seg, C_TEXT, F_SMALL, textdatum_t::middle_center);
      x += kw + 4;
    }
    char f[96];
    fit(label, W - 6 - x, f, sizeof(f), F_SMALL);
    txt(x, y + 7, f, C_DIM, F_SMALL, textdatum_t::middle_left);
    x += txtW(f, F_SMALL) + 10;
  }
}

static void drawToast() {
  if (!toastText[0] || millis() > toastUntil) return;
  int w = txtW(toastText, F_BODY) + 24;
  int x = (W - w) / 2, y = BOTTOM - 30;
  cv.fillRoundRect(x, y, w, 22, 11, C_PANEL2);
  cv.drawRoundRect(x, y, w, 22, 11, C_ACCENT);
  txt(W / 2, y + 11, toastText, C_TEXT, F_BODY, textdatum_t::middle_center);
}

static void scrollbar(int top, int visible, int total, int y0, int y1) {
  if (total <= visible) return;
  int h = y1 - y0 - 4;
  int bh = h * visible / total;
  if (bh < 10) bh = 10;
  int by = y0 + 2 + (h - bh) * top / (total - visible);
  cv.fillRoundRect(W - 4, by, 3, bh, 1, C_FAINT);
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
    case NodeDB::BY_DISTANCE: return L("Dist\xC3\xA2ncia", "Distance");
    case NodeDB::BY_NAME: return L("Nome", "Name");
    default: return L("Recentes", "Recent");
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

static const char* const NODE_MENU_PT[] = {"Mensagem", "Traceroute", "Navegar", "No mapa",
                                          "Pedir posi\xC3\xA7\xC3\xA3o", "Pedir NodeInfo", "Favorito"};
static const char* const NODE_MENU_EN[] = {"Message", "Traceroute", "Navigate", "On map",
                                          "Request position", "Request NodeInfo", "Favourite"};
static constexpr int NODE_MENU_N = 7;

static void hopsText(const Node& n, char* out, size_t cap) {
  if (n.viaMqtt) snprintf(out, cap, "MQTT");
  else if (n.hops == 0) snprintf(out, cap, "%s", L("direto", "direct"));
  else if (n.hops == 1) snprintf(out, cap, "1 %s", L("salto", "hop"));
  else if (n.hops > 1) snprintf(out, cap, "%d %s", n.hops, L("saltos", "hops"));
  else snprintf(out, cap, "?");
}

static void batteryText(const Node& n, char* out, size_t cap) {
  if (!n.hasMetrics || !n.metrics.hasBattery) snprintf(out, cap, "-");
  else if (n.metrics.batteryLevel > 100) snprintf(out, cap, "USB");
  else snprintf(out, cap, "%u%%", unsigned(n.metrics.batteryLevel));
}

static void drawNodeDetail(const Node& n) {
  const uint32_t now = millis();
  const GpsState& g = gps::state();
  char buf[96], f[96], a[24];
  // cartão de cabeçalho
  int y = TOP + 4;
  cv.fillRoundRect(6, y, W - 12, 56, 8, C_PANEL);
  nodeBadge(14, y + 8, n.num, 46, 24, F_BOLD);
  fit(n.longName[0] ? n.longName : n.label(), W - 100, f, sizeof(f), F_TITLE);
  txt(68, y + 4, f, C_TEXT, F_TITLE);
  if (isFav(n.num)) icStar(68 + txtW(f, F_TITLE) + 10, y + 13, 6, C_GOLD);
  char id[12];
  mesh::nodeIdString(n.num, id);
  const char* hw = hwName(n.hwModel);
  if (n.hasUser) snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s \xC2\xB7 %s", id, hw ? hw : "?", roleName(n.role));
  else snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s", id, L("sem NodeInfo", "no NodeInfo"));
  fit(buf, W - 84, f, sizeof(f), F_SMALL);
  txt(68, y + 23, f, C_DIM, F_SMALL);
  hopsText(n, a, sizeof(a));
  int px = 68;
  px += pill(px, y + 37, a, n.viaMqtt ? C_PURPLE : C_BLUE, n.viaMqtt ? rgb(45, 35, 70) : C_BLUE_D) + 5;
  fmtAge(now - n.lastHeardMs, a, sizeof(a));
  snprintf(buf, sizeof(buf), "%s %s", L("ouvido", "heard"), a);
  px += pill(px, y + 37, buf, freshColor(now - n.lastHeardMs), C_ACCENT_D) + 5;
  if (n.hasEnv) {
    snprintf(buf, sizeof(buf), "%.1f\xC2\xB0" "C %.0f%%", n.env.temperature, n.env.humidity);
    if (px + txtW(buf, F_SMALL) + 12 < W - 10) pill(px, y + 37, buf, C_CYAN, rgb(18, 52, 58));
  }
  // quatro números
  y += 62;
  struct Box {
    const char* k;
    char v[20];
    uint16_t c;
  } bx[4];
  bx[0].k = "SNR";
  snprintf(bx[0].v, sizeof(bx[0].v), "%.1f dB", n.snr);
  bx[0].c = n.viaMqtt ? C_PURPLE : snrColor(n.snr);
  bx[1].k = "RSSI";
  snprintf(bx[1].v, sizeof(bx[1].v), "%d", n.rssi);
  bx[1].c = C_TEXT;
  bx[2].k = L("Bateria", "Battery");
  batteryText(n, bx[2].v, sizeof(bx[2].v));
  bx[2].c = n.hasMetrics && n.metrics.hasBattery && n.metrics.batteryLevel < 20 ? C_RED : C_TEXT;
  bx[3].k = L("Dist\xC3\xA2ncia", "Distance");
  if (n.hasPos && g.fix) fmtDist(haversineKm(g.lat, g.lon, n.lat(), n.lon()), bx[3].v, sizeof(bx[3].v));
  else snprintf(bx[3].v, sizeof(bx[3].v), "%s", n.hasPos ? L("sem GPS", "no GPS") : "-");
  bx[3].c = C_TEXT;
  const int bw = (W - 12 - 3 * 5) / 4;
  for (int i = 0; i < 4; i++) {
    int x = 6 + i * (bw + 5);
    cv.fillRoundRect(x, y, bw, 34, 6, C_PANEL);
    txt(x + 7, y + 4, bx[i].k, C_DIM, F_SMALL);
    fit(bx[i].v, bw - 10, f, sizeof(f), F_BOLD);
    txt(x + 7, y + 17, f, bx[i].c, F_BOLD);
  }
  // acções em grelha
  y += 40;
  static const char keys[NODE_MENU_N] = {'D', 'T', 'N', 'M', 'P', 'I', 'F'};
  const int aw = (W - 12 - 2 * 5) / 3;
  for (int i = 0; i < NODE_MENU_N; i++) {
    int x = 6 + (i % 3) * (aw + 5), yy = y + (i / 3) * 25;
    bool sel = i == nodeMenuSel;
    cv.fillRoundRect(x, yy, aw, 21, 6, sel ? C_ACCENT_D : C_PANEL);
    if (sel) cv.drawRoundRect(x, yy, aw, 21, 6, C_ACCENT);
    const char* label = (config::get().lang ? NODE_MENU_EN : NODE_MENU_PT)[i];
    if (i == 6) label = isFav(n.num) ? L("Tirar favorito", "Unfavourite") : L("Favorito", "Favourite");
    fit(label, aw - 22, f, sizeof(f), F_SMALL);
    txt(x + 7, yy + 11, f, sel ? C_ACCENT : C_TEXT, F_SMALL, textdatum_t::middle_left);
    char k[2] = {keys[i], 0};
    txt(x + aw - 7, yy + 11, k, C_FAINT, F_SMALLB, textdatum_t::middle_right);
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|escolher;OK|executar;Del|voltar", "\xE2\x86\x91\xE2\x86\x93|choose;OK|run;Del|back"));
}

static void drawNodes() {
  refreshNodeOrder();
  if (nodeDetail && selectedNode()) { drawNodeDetail(*selectedNode()); return; }
  nodeDetail = false;
  const uint32_t now = millis();
  const GpsState& g = gps::state();
  char buf[96], f[96], a[24];
  // sub-cabeçalho: contagem, rádio e ordenação
  int direct = 0;
  for (size_t i = 0; i < nodeOrderN; i++) {
    const Node& n = D.nodes->at(nodeOrder[i]);
    direct += n.hops == 0 && !n.viaMqtt;
  }
  snprintf(buf, sizeof(buf), "%u %s", unsigned(nodeOrderN), L("n\xC3\xB3s", "nodes"));
  txt(8, TOP + 10, buf, C_TEXT, F_BOLD, textdatum_t::middle_left);
  int sx = 8 + txtW(buf, F_BOLD) + 6;
  snprintf(buf, sizeof(buf), "\xC2\xB7 %d %s \xC2\xB7 %.3f MHz", direct, L("diretos", "direct"), D.mesh->frequency());
  txt(sx, TOP + 10, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  int pw = txtW(sortName(), F_SMALL) + 12;
  pill(W - 8 - pw, TOP + 3, sortName(), C_ACCENT, C_ACCENT_D);
  const int y0 = TOP + 20, RH = 29;
  const int visible = (BOTTOM - y0) / RH;
  keepVisible(nodeSel, nodeTop, visible);
  if (!nodeOrderN) {
    txt(W / 2, 100, L("Ainda n\xC3\xA3o ouvimos ningu\xC3\xA9m.", "No nodes heard yet."), C_DIM, F_BODY,
        textdatum_t::top_center);
    txt(W / 2, 120, L("A NodeInfo sai 30 s depois de arrancar.", "Our NodeInfo goes out 30 s after boot."), C_FAINT,
        F_SMALL, textdatum_t::top_center);
  }
  for (int i = 0; i < visible && nodeTop + i < int(nodeOrderN); i++) {
    const Node& n = D.nodes->at(nodeOrder[nodeTop + i]);
    const int y = y0 + i * RH;
    const bool sel = nodeTop + i == nodeSel;
    const uint32_t age = now - n.lastHeardMs;
    if (sel) {
      cv.fillRoundRect(3, y + 1, W - 9, RH - 2, 6, C_PANEL2);
      cv.fillRoundRect(3, y + 6, 3, RH - 12, 1, C_ACCENT);
    }
    nodeBadge(9, y + 6, n.num, 40, 17);
    // nome e linha secundária
    fit(n.longName[0] ? n.longName : n.label(), W - 186, f, sizeof(f), F_BOLD);
    txt(56, y + 4, f, n.num == focusNode ? C_CYAN : C_TEXT, F_BOLD);
    if (isFav(n.num)) icStar(56 + txtW(f, F_BOLD) + 8, y + 10, 5, C_GOLD);
    hopsText(n, a, sizeof(a));
    snprintf(buf, sizeof(buf), "%s", a);
    if (n.hasPos && g.fix) {
      char d[16];
      fmtDist(haversineKm(g.lat, g.lon, n.lat(), n.lon()), d, sizeof(d));
      snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), " \xC2\xB7 %s", d);
    }
    const char* hw = hwName(n.hwModel);
    if (hw) snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), " \xC2\xB7 %s", hw);
    fit(buf, W - 186, f, sizeof(f), F_SMALL);
    txt(56, y + 17, f, C_DIM, F_SMALL);
    // direita: sinal e idade; bateria por baixo
    icSignal(W - 124, y + 5, n.snr, n.viaMqtt);
    snprintf(buf, sizeof(buf), "%.1f dB", n.snr);
    txt(W - 105, y + 9, buf, n.viaMqtt ? C_PURPLE : snrColor(n.snr), F_SMALL, textdatum_t::middle_left);
    fmtAge(age, buf, sizeof(buf));
    txt(W - 10, y + 9, buf, freshColor(age), F_SMALL, textdatum_t::middle_right);
    if (n.hasMetrics && n.metrics.hasBattery) {
      batteryText(n, buf, sizeof(buf));
      txt(W - 10, y + 21, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
      icBattery(W - 10 - txtW(buf, F_SMALL) - 25, y + 16, int(n.metrics.batteryLevel));
    }
    const bool nextSel = nodeTop + i + 1 == nodeSel;
    if (!sel && !nextSel && i + 1 < visible && nodeTop + i + 1 < int(nodeOrderN))
      cv.drawFastHLine(56, y + RH, W - 66, C_LINE);
  }
  scrollbar(nodeTop, visible, int(nodeOrderN), y0, BOTTOM);
  drawHint(L("OK|a\xC3\xA7\xC3\xB5" "es;S|ordenar;F|favorito;D|DM;T|trace",
             "OK|actions;S|sort;F|fav;D|DM;T|trace;N|navigate"));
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
  const uint32_t local = D.mesh->localNum();
  char buf[160], f[160];
  // posições: títulos de secção (16 px) e linhas (32 px)
  const int RH = 32, SH = 16, viewTop = TOP + 2, viewH = BOTTOM - viewTop;
  int pos[40], yy = 0, firstDm = -1;
  for (size_t i = 0; i < n; i++) {
    if (i == 0) yy += SH;
    if (list[i].dm && firstDm < 0) { firstDm = int(i); yy += SH; }
    pos[i] = yy;
    yy += RH;
  }
  int scroll = 0;
  if (n && pos[convSel] + RH > viewH) scroll = pos[convSel] + RH - viewH;
  cv.setClipRect(0, viewTop, W, viewH);
  if (n) sectionLabel(8, viewTop - scroll + 8, L("Canais", "Channels"));
  if (firstDm >= 0) sectionLabel(8, viewTop + pos[firstDm] - SH - scroll + 8, L("Diretas", "Direct"));
  for (size_t i = 0; i < n; i++) {
    const int y = viewTop + pos[i] - scroll;
    if (y + RH < viewTop || y > BOTTOM) continue;
    const ConvKey& k = list[i];
    const bool sel = int(i) == convSel;
    if (sel) cv.fillRoundRect(3, y, W - 9, RH - 2, 6, C_PANEL2);
    // ícone: # do canal (dourado se privado) ou rótulo do nó
    if (!k.dm) {
      const ChannelCfg& ch = config::get().channel[k.channel];
      const bool priv = !(ch.pskLen == 1 && ch.psk[0] == 1) && ch.pskLen > 0;
      cv.fillRoundRect(9, y + 4, 40, 22, 6, priv ? C_GOLD_D : C_ACCENT_D);
      txt(29, y + 15, "#", priv ? C_GOLD : C_ACCENT, F_TITLE, textdatum_t::middle_center);
    } else {
      nodeBadge(9, y + 7, k.peer, 40, 17);
    }
    // título
    if (k.dm) fit(nodeLong(k.peer), W - 120, f, sizeof(f), F_BOLD);
    else fit(D.mesh->channelName(k.channel), W - 120, f, sizeof(f), F_BOLD);
    txt(56, y + 3, f, C_TEXT, F_BOLD);
    if (!k.dm) {
      const ChannelCfg& ch = config::get().channel[k.channel];
      if (!(ch.pskLen == 1 && ch.psk[0] == 1) && ch.pskLen > 0) icLock(56 + txtW(f, F_BOLD) + 6, y + 5, C_GOLD);
    }
    const Message* last = lastOf(k);
    if (last) {
      const char* who = last->from == local ? (last->bot ? "bot" : L("eu", "me")) : nodeLabel(last->from);
      if (k.dm && last->from != local) snprintf(buf, sizeof(buf), "%s", last->text);
      else snprintf(buf, sizeof(buf), "%s: %s", who, last->text);
      fit(buf, W - 100, f, sizeof(f), F_SMALL);
      txt(56, y + 18, f, C_DIM, F_SMALL);
    } else {
      txt(56, y + 18, L("sem mensagens", "no messages"), C_FAINT, F_SMALL);
    }
    size_t un = D.msgs->unread(k, local);
    if (last) {
      char clock[16];
      fmtClock(last->epoch ? last->epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
      if (!last->epoch) fmtAge(millis() - last->ms, clock, sizeof(clock));
      txt(W - 12, y + 9, clock, un ? C_ACCENT : C_DIM, F_SMALL, textdatum_t::middle_right);
    }
    if (un) {
      snprintf(buf, sizeof(buf), "%u", unsigned(un));
      int w = max(15, txtW(buf, F_SMALLB) + 8);
      cv.fillRoundRect(W - 12 - w, y + 16, w, 13, 6, C_ACCENT);
      txt(W - 12 - w / 2, y + 23, buf, C_BG, F_SMALLB, textdatum_t::middle_center);
    }
    const bool nextIsRow = i + 1 < n && !(list[i + 1].dm && int(i + 1) == firstDm);
    if (!sel && nextIsRow && int(i + 1) != convSel) cv.drawFastHLine(56, y + RH - 1, W - 66, C_LINE);
  }
  cv.clearClipRect();
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|escolher;OK|abrir;nos N\xC3\xB3s: D = nova direta",
             "\xE2\x86\x91\xE2\x86\x93|choose;OK|open;in Nodes: D = new DM"));
}

static const char* statusLabel(const Message& m) {
  switch (m.status) {
    case MSG_QUEUED: return L("na fila", "queued");
    case MSG_SENT: return m.isDm ? L("enviada", "sent") : L("enviada, n\xC3\xA3o confirmada", "sent, not confirmed");
    case MSG_RELAYED: return m.isDm ? L("retransmitida", "relayed") : L("confirmada", "confirmed");
    case MSG_DELIVERED: return L("entregue", "delivered");
    case MSG_FAILED: return L("falhou", "failed");
    default: return "";
  }
}

static int32_t dayOf(uint32_t epoch) { return epoch ? int32_t((epoch + platform::tzOffsetMin() * 60) / 86400) : -1; }

static void daySeparator(int y, int32_t day) {
  char d[24];
  int32_t today = dayOf(platform::epoch());
  if (day == today) snprintf(d, sizeof(d), "%s", L("Hoje", "Today"));
  else if (day == today - 1) snprintf(d, sizeof(d), "%s", L("Ontem", "Yesterday"));
  else {
    time_t t = time_t(day) * 86400;
    struct tm tmv;
    gmtime_r(&t, &tmv);
    strftime(d, sizeof(d), "%d/%m", &tmv);
  }
  int tw = txtW(d, F_SMALL);
  cv.drawFastHLine(40, y, W / 2 - tw / 2 - 48, C_LINE);
  cv.drawFastHLine(W / 2 + tw / 2 + 8, y, W / 2 - tw / 2 - 48, C_LINE);
  txt(W / 2, y, d, C_FAINT, F_SMALL, textdatum_t::middle_center);
}

static void drawChat() {
  const uint32_t local = D.mesh->localNum();
  char buf[160], f[160];
  // cabeçalho da conversa
  const int hy = TOP + 11;
  if (chatKey.dm) {
    nodeBadge(8, hy - 8, chatKey.peer, 0, 16);
    int x = 8 + txtW(shortLabel(chatKey.peer), F_SMALLB) + 10 + 6;
    fit(nodeLong(chatKey.peer), W - x - 70, f, sizeof(f), F_BOLD);
    txt(x, hy, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
    txt(x + txtW(f, F_BOLD) + 6, hy, L("\xC2\xB7 mensagem direta", "\xC2\xB7 direct message"), C_DIM, F_SMALL,
        textdatum_t::middle_left);
  } else {
    const ChannelCfg& ch = config::get().channel[chatKey.channel];
    const bool priv = !(ch.pskLen == 1 && ch.psk[0] == 1) && ch.pskLen > 0;
    cv.fillRoundRect(8, hy - 8, 17, 16, 4, priv ? C_GOLD_D : C_ACCENT_D);
    txt(16, hy + 1, "#", priv ? C_GOLD : C_ACCENT, F_BOLD, textdatum_t::middle_center);
    fit(D.mesh->channelName(chatKey.channel), 150, f, sizeof(f), F_BOLD);
    txt(31, hy, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "\xC2\xB7 %s %d", L("canal", "channel"), chatKey.channel);
    txt(31 + txtW(f, F_BOLD) + 6, hy, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  cv.drawFastHLine(0, TOP + 22, W, C_LINE);
  // índices das mensagens desta conversa (mais recente primeiro)
  static uint16_t idx[MAX_MESSAGES];
  int n = 0;
  for (size_t i = D.msgs->count(); i-- > 0;)
    if (D.msgs->keyOf(D.msgs->at(i), local) == chatKey) idx[n++] = uint16_t(i);
  if (msgSel >= n) msgSel = n - 1;
  // caixa de escrita
  const int composeH = replyTo ? 40 : 26;
  const int bottom = BOTTOM - composeH;
  const int areaTop = TOP + 23;
  cv.setClipRect(0, areaTop, W, bottom - areaTop);
  int y = bottom - 2;
  const int start = msgSel > 0 ? msgSel : 0;
  char lines[8][120];
  for (int k = start; k < n && y > areaTop; k++) {
    const Message& m = D.msgs->at(idx[k]);
    const bool mine = m.from == local;
    const int maxW = 214;
    int nl = wrap(m.text, maxW, lines, 8, F_BODY);
    int bw = 0;
    for (int i = 0; i < nl; i++) bw = max(bw, txtW(lines[i], F_BODY));
    char meta[96], clock[16];
    fmtClock(m.epoch ? m.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    if (mine) snprintf(meta, sizeof(meta), "%s%s \xC2\xB7 %s", m.bot ? "bot \xC2\xB7 " : "", clock, statusLabel(m));
    else {
      char hops[24] = "";
      if (m.viaMqtt) snprintf(hops, sizeof(hops), " \xC2\xB7 MQTT");
      else if (m.hops == 0) snprintf(hops, sizeof(hops), " \xC2\xB7 %s", L("direto", "direct"));
      else if (m.hops > 0) snprintf(hops, sizeof(hops), " \xC2\xB7 %d %s", m.hops, m.hops == 1 ? L("salto", "hop") : L("saltos", "hops"));
      snprintf(meta, sizeof(meta), "%s \xC2\xB7 %.1f dB%s", clock, m.snr, hops);
    }
    const bool checks = mine && (m.status == MSG_DELIVERED || m.status == MSG_RELAYED);
    bw = max(bw, txtW(meta, F_SMALL) + (checks ? 16 : 0));
    char quote[140] = "";
    if (m.replyId) {
      const Message* orig = D.msgs->findById(m.replyId, 0);
      if (orig) snprintf(quote, sizeof(quote), "%s: %s", nodeLabel(orig->from), orig->text);
      else snprintf(quote, sizeof(quote), "\xE2\x80\xA6");
      bw = max(bw, min(maxW, txtW(quote, F_SMALL) + 8));
    }
    bw += 16;
    const int bh = 6 + (m.replyId ? 17 : 0) + nl * 15 + 15;
    y -= bh;
    const int bx = mine ? W - 6 - bw : 44;
    const bool sel = k == msgSel;
    if (!mine) nodeBadge(4, y + bh - 17, m.from, 36, 16);
    cv.fillRoundRect(bx, y, bw, bh, 9, mine ? C_MINE : C_PANEL2);
    if (sel) cv.drawRoundRect(bx, y, bw, bh, 9, C_ACCENT);
    if (m.id == replyTo && replyTo) cv.drawRoundRect(bx - 1, y - 1, bw + 2, bh + 2, 10, C_GOLD);
    int ty = y + 4;
    if (m.replyId) {
      cv.fillRoundRect(bx + 7, ty + 1, 2, 13, 1, C_ACCENT);
      fit(quote, bw - 22, f, sizeof(f), F_SMALL);
      txt(bx + 13, ty, f, C_DIM, F_SMALL);
      ty += 17;
    }
    for (int i = 0; i < nl; i++, ty += 15) txt(bx + 8, ty, lines[i], C_TEXT, F_BODY);
    uint16_t mc = C_DIM;
    if (mine && m.status == MSG_FAILED) mc = C_RED;
    else if (checks) mc = C_ACCENT;
    else if (mine && m.status == MSG_SENT && !m.isDm) mc = C_ORANGE;
    txt(bx + 8, ty, meta, mc, F_SMALL);
    if (checks) icCheck(bx + 8 + txtW(meta, F_SMALL) + 4, ty + 3, C_ACCENT, m.status == MSG_DELIVERED);
    y -= 6;
    // separador de dia entre esta e a anterior (mais antiga)
    if (k + 1 < n) {
      int32_t d0 = dayOf(m.epoch), d1 = dayOf(D.msgs->at(idx[k + 1]).epoch);
      if (d0 >= 0 && d1 >= 0 && d0 != d1) {
        daySeparator(y - 6, d0);
        y -= 16;
      }
    } else if (dayOf(m.epoch) >= 0 && y > areaTop + 12) {
      daySeparator(y - 6, dayOf(m.epoch));
    }
  }
  cv.clearClipRect();
  if (!n) {
    txt(W / 2, 96, L("Sem mensagens ainda.", "No messages yet."), C_DIM, F_BODY, textdatum_t::top_center);
    txt(W / 2, 114, L("Escreve e carrega Enter.", "Type and press Enter."), C_FAINT, F_SMALL, textdatum_t::top_center);
  }
  // escrita
  int cy = bottom + 2;
  if (replyTo) {
    const Message* orig = D.msgs->findById(replyTo, 0);
    cv.fillRoundRect(10, cy + 1, 2, 11, 1, C_GOLD);
    snprintf(buf, sizeof(buf), "%s %s: %s", L("a responder a", "replying to"), orig ? nodeLabel(orig->from) : "?",
             orig ? orig->text : "");
    fit(buf, W - 30, f, sizeof(f), F_SMALL);
    txt(16, cy, f, C_GOLD, F_SMALL);
    cy += 14;
  }
  cv.fillRoundRect(6, cy, W - 12, 21, 10, C_PANEL);
  cv.drawRoundRect(6, cy, W - 12, 21, 10, compose[0] ? C_ACCENT : C_LINE);
  const char* show = compose;
  while (txtW(show, F_BODY) > W - 80 && *show) {
    show++;
    while ((uint8_t(*show) & 0xC0) == 0x80) show++;
  }
  if (compose[0]) {
    txt(16, cy + 11, show, C_TEXT, F_BODY, textdatum_t::middle_left);
    cv.fillRect(16 + txtW(show, F_BODY) + 1, cy + 4, 2, 13, C_ACCENT);
  } else {
    txt(16, cy + 11, L("Escrever mensagem\xE2\x80\xA6", "Write a message\xE2\x80\xA6"), C_FAINT, F_BODY,
        textdatum_t::middle_left);
  }
  snprintf(buf, sizeof(buf), "%u/200", unsigned(strlen(compose)));
  txt(W - 14, cy + 11, buf, strlen(compose) > 200 ? C_RED : C_FAINT, F_SMALL, textdatum_t::middle_right);
  drawHint(L("Enter|enviar;\xE2\x86\x91\xE2\x86\x93|escolher;OK|responder/acento;Del|voltar",
             "Enter|send;\xE2\x86\x91\xE2\x86\x93|select;OK|reply/accent;Del|back"));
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

// ── Mapa ────────────────────────────────────────────────────────────────────
// Com mosaicos no cartão (/maps/{z}/{x}/{y}.jpg, ver tools/maptiles.py) desenha
// o mapa; sem eles, um radar à volta da nossa posição.
static constexpr int MAP_TOP = TOP, MAP_BOTTOM = BOTTOM;
static uint32_t mapZoomsMask = 0;  // bit z = existe /maps/z
static uint32_t mapZoomsCheckedMs = 0;
static bool mapZoomsChecked = false;

struct TileSlot {
  int8_t z = -1;
  uint32_t x = 0, y = 0;
  bool ok = false;
  uint32_t used = 0;
  LGFX_Sprite* spr = nullptr;
};
static TileSlot tileCache[6];
static uint8_t* tileBuf = nullptr;
static constexpr size_t TILE_BUF = 96 * 1024;

static void checkMapZooms() {
  const uint32_t now = millis();
  if (mapZoomsChecked && now - mapZoomsCheckedMs < 30000) return;
  mapZoomsChecked = true;
  mapZoomsCheckedMs = now;
  mapZoomsMask = 0;
  if (!D.sdOk()) return;
  char p[16];
  for (int z = 1; z <= 18; z++) {
    snprintf(p, sizeof(p), "/maps/%d", z);
    if (storage::exists(p)) mapZoomsMask |= 1UL << z;
  }
}

static TileSlot* tile(int z, uint32_t x, uint32_t y) {
  const uint32_t now = millis();
  TileSlot* victim = &tileCache[0];
  for (TileSlot& t : tileCache) {
    if (t.z == z && t.x == x && t.y == y) { t.used = now; return &t; }
    if (t.used < victim->used) victim = &t;
  }
  TileSlot& t = *victim;
  t.z = int8_t(z);
  t.x = x;
  t.y = y;
  t.used = now;
  t.ok = false;
  if (!tileBuf) tileBuf = (uint8_t*)malloc(TILE_BUF);
  if (!tileBuf) return &t;
  char p[48];
  snprintf(p, sizeof(p), "/maps/%d/%u/%u.jpg", z, unsigned(x), unsigned(y));
  size_t n = storage::readFile(p, tileBuf, TILE_BUF);
  bool png = false;
  if (!n) {
    snprintf(p, sizeof(p), "/maps/%d/%u/%u.png", z, unsigned(x), unsigned(y));
    n = storage::readFile(p, tileBuf, TILE_BUF);
    png = n > 0;
  }
  if (!n) return &t;
  if (!t.spr) {
    t.spr = new LGFX_Sprite(&cv);
    t.spr->setColorDepth(16);
    t.spr->setPsram(true);
    if (!t.spr->createSprite(256, 256)) { delete t.spr; t.spr = nullptr; return &t; }
  }
  t.spr->fillScreen(C_BG);
  t.ok = png ? t.spr->drawPng(tileBuf, n, 0, 0) : t.spr->drawJpg(tileBuf, n, 0, 0);
  return &t;
}

static void mercator(double lat, double lon, int z, double& px, double& py) {
  const double n = 256.0 * double(1UL << z);
  if (lat > 85) lat = 85;
  if (lat < -85) lat = -85;
  px = (lon + 180.0) / 360.0 * n;
  const double sn = sin(lat * M_PI / 180.0);
  py = (0.5 - log((1 + sn) / (1 - sn)) / (4 * M_PI)) * n;
}

// Centro do mapa: a nossa posição; com um nó escolhido, o meio entre os dois.
static bool mapCenter(double& lat, double& lon, bool& haveMe) {
  const GpsState& g = gps::state();
  haveMe = g.fix;
  const Node* f = D.nodes->get(focusNode);
  if (g.fix && f && f->hasPos) {
    lat = (g.lat + f->lat()) / 2;
    lon = (g.lon + f->lon()) / 2;
    return true;
  }
  if (g.fix) { lat = g.lat; lon = g.lon; return true; }
  if (f && f->hasPos) { lat = f->lat(); lon = f->lon(); return true; }
  int k = 0;
  lat = lon = 0;
  for (size_t i = 0; i < D.nodes->count(); i++) {
    const Node& n = D.nodes->at(i);
    if (n.hasPos) { lat += n.lat(); lon += n.lon(); k++; }
  }
  if (!k) return false;
  lat /= k;
  lon /= k;
  return true;
}

static int autoZoom(double clat, double clon) {
  const GpsState& g = gps::state();
  const Node* f = D.nodes->get(focusNode);
  int best = -1;
  for (int z = 18; z >= 1; z--) {
    if (!(mapZoomsMask & (1UL << z))) continue;
    if (best < 0) best = z;
    double cx, cy;
    mercator(clat, clon, z, cx, cy);
    auto inside = [&](double la, double lo) {
      double x, y;
      mercator(la, lo, z, x, y);
      return fabs(x - cx) < W / 2 - 24 && fabs(y - cy) < (MAP_BOTTOM - MAP_TOP) / 2 - 30;
    };
    bool fits = true;
    if (f && f->hasPos) fits = inside(f->lat(), f->lon()) && (!g.fix || inside(g.lat, g.lon));
    else {
      // sem nó escolhido: que caibam os nós a menos de 15 km
      for (size_t i = 0; i < D.nodes->count() && fits; i++) {
        const Node& n = D.nodes->at(i);
        if (!n.hasPos || haversineKm(clat, clon, n.lat(), n.lon()) > 15) continue;
        fits = inside(n.lat(), n.lon());
      }
    }
    if (fits) return z;
    best = z;
  }
  return best;
}

static void scaleBar(int right, int y, double mPerPx) {
  static const float steps[] = {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000, 200000};
  float m = steps[0];
  for (float s : steps)
    if (s / mPerPx <= 60) m = s;
  int px = int(m / mPerPx);
  char lab[16];
  if (m >= 1000) snprintf(lab, sizeof(lab), "%.0f km", m / 1000);
  else snprintf(lab, sizeof(lab), "%.0f m", m);
  int w = px + txtW(lab, F_SMALL) + 18;
  cv.fillRoundRect(right - w, y, w, 16, 4, C_PANEL);
  int x0 = right - w + 6;
  cv.drawFastHLine(x0, y + 10, px, C_TEXT);
  cv.drawFastVLine(x0, y + 7, 4, C_TEXT);
  cv.drawFastVLine(x0 + px, y + 7, 4, C_TEXT);
  txt(x0 + px + 5, y + 8, lab, C_TEXT, F_SMALL, textdatum_t::middle_left);
}

// Cartão do nó escolhido, no canto superior esquerdo.
static void focusCard() {
  const Node* f = D.nodes->get(focusNode);
  if (!f) return;
  const GpsState& g = gps::state();
  char buf[96], fl[64], a[16];
  const int y = MAP_TOP + 5;
  fit(f->longName[0] ? f->longName : f->label(), 120, fl, sizeof(fl), F_BOLD);
  buf[0] = 0;
  if (f->hasPos && g.fix) {
    static const char* cp[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
    static const char* cpEn[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    double brg = bearingDeg(g.lat, g.lon, f->lat(), f->lon());
    fmtDist(haversineKm(g.lat, g.lon, f->lat(), f->lon()), a, sizeof(a));
    snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s %.0f\xC2\xB0 \xC2\xB7 ", a, (config::get().lang ? cpEn : cp)[int((brg + 22.5) / 45) % 8], brg);
  }
  fmtAge(millis() - f->lastHeardMs, a, sizeof(a));
  snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), "%s", a);
  int w = max(txtW(fl, F_BOLD), txtW(buf, F_SMALL)) + 58;
  cv.fillRoundRect(5, y, w, 30, 7, C_PANEL);
  cv.drawRoundRect(5, y, w, 30, 7, C_LINE);
  nodeBadge(10, y + 7, f->num, 38, 16);
  txt(53, y + 3, fl, C_TEXT, F_BOLD);
  txt(53, y + 17, buf, C_DIM, F_SMALL);
}

static void drawMapPins(const std::function<bool(double, double, int&, int&)>& proj, int& offscreen, bool dots) {
  const uint32_t now = millis();
  offscreen = 0;
  // ligações NeighborInfo e último traceroute
  const Metrics& mt = *D.metrics;
  for (uint8_t i = 0; i < mt.linkCount; i++) {
    const Node* a = D.nodes->get(mt.links[i].a);
    const Node* b = D.nodes->get(mt.links[i].b);
    if (!a || !b || !a->hasPos || !b->hasPos) continue;
    int x1, y1, x2, y2;
    proj(a->lat(), a->lon(), x1, y1);
    proj(b->lat(), b->lon(), x2, y2);
    cv.drawLine(x1, y1, x2, y2, C_FAINT);
  }
  const TraceState& tr = D.mesh->trace();
  if (tr.phase == TraceState::DONE) {
    uint32_t path[mesh::MAX_ROUTE + 2];
    int pn = 0;
    path[pn++] = D.mesh->localNum();
    for (int i = 0; i < tr.rd.routeLen; i++) path[pn++] = tr.rd.route[i];
    path[pn++] = tr.target;
    const GpsState& g = gps::state();
    for (int i = 0; i + 1 < pn; i++) {
      const Node* a = D.nodes->get(path[i]);
      const Node* b = D.nodes->get(path[i + 1]);
      double la1, lo1, la2, lo2;
      if (path[i] == D.mesh->localNum() && g.fix) { la1 = g.lat; lo1 = g.lon; }
      else if (a && a->hasPos) { la1 = a->lat(); lo1 = a->lon(); }
      else continue;
      if (b && b->hasPos) { la2 = b->lat(); lo2 = b->lon(); }
      else continue;
      int x1, y1, x2, y2;
      proj(la1, lo1, x1, y1);
      proj(la2, lo2, x2, y2);
      cv.drawLine(x1, y1, x2, y2, C_CYAN);
      cv.drawLine(x1 + 1, y1, x2 + 1, y2, C_CYAN);
    }
  }
  // linha tracejada até ao nó escolhido
  const GpsState& g = gps::state();
  const Node* f = D.nodes->get(focusNode);
  if (f && f->hasPos && g.fix) {
    int x1, y1, x2, y2;
    proj(g.lat, g.lon, x1, y1);
    proj(f->lat(), f->lon(), x2, y2);
    const int steps = max(abs(x2 - x1), abs(y2 - y1)) / 3 + 1;
    for (int k = 0; k < steps; k += 2) {
      float t0 = float(k) / steps, t1 = float(k + 1) / steps;
      cv.drawLine(x1 + int((x2 - x1) * t0), y1 + int((y2 - y1) * t0), x1 + int((x2 - x1) * t1),
                  y1 + int((y2 - y1) * t1), C_ACCENT);
    }
  }
  // nós: primeiro os marcadores, depois os rótulos (o escolhido primeiro);
  // um rótulo que ficaria por cima de outro é omitido e fica só o marcador.
  auto color = [&](const Node& n) -> uint16_t {
    if (n.num == focusNode) return C_ACCENT;
    if (now - n.lastHeardMs < 5000) return C_CYAN;  // pacote acabado de chegar
    return n.viaMqtt ? C_PURPLE : nodeColor(n.num);
  };
  for (int pass = 0; pass < 2; pass++)
    for (size_t i = 0; i < D.nodes->count(); i++) {
      const Node& n = D.nodes->at(i);
      if (!n.hasPos || n.num == D.mesh->localNum() || (pass == 1) != (n.num == focusNode)) continue;
      int x, y;
      if (!proj(n.lat(), n.lon(), x, y)) { offscreen++; continue; }
      if (dots) {
        cv.fillCircle(x, y, 5, C_BG);
        cv.fillCircle(x, y, 4, color(n));
      } else {
        icPin(x, y, color(n));
      }
    }
  struct Box { int16_t x0, y0, x1, y1; };
  Box boxes[32];
  int nb = 0;
  for (int pass = 0; pass < 2; pass++)
    for (size_t i = 0; i < D.nodes->count(); i++) {
      const Node& n = D.nodes->at(i);
      const bool focus = n.num == focusNode;
      if (!n.hasPos || n.num == D.mesh->localNum() || (pass == 0) != focus) continue;
      int x, y;
      if (!proj(n.lat(), n.lon(), x, y)) continue;
      char lab[12];
      displayText(shortLabel(n.num), lab, sizeof(lab));
      const int w = txtW(lab, F_SMALLB) + 10;
      Box b = dots ? Box{int16_t(x + 7), int16_t(y - 7), int16_t(x + 7 + w), int16_t(y + 8)}
                   : Box{int16_t(x - w / 2), int16_t(y - 31), int16_t(x + w / 2), int16_t(y - 16)};
      bool hit = false;
      for (int k = 0; k < nb && !hit; k++)
        hit = b.x0 < boxes[k].x1 && b.x1 > boxes[k].x0 && b.y0 < boxes[k].y1 && b.y1 > boxes[k].y0;
      if (hit && !focus) continue;
      if (nb < 32) boxes[nb++] = b;
      const uint16_t c = color(n);
      cv.fillRoundRect(b.x0, b.y0, w, 15, 4, focus ? C_ACCENT : C_BG);
      cv.drawRoundRect(b.x0, b.y0, w, 15, 4, c);
      txt(b.x0 + w / 2, b.y0 + 8, lab, focus ? C_BG : C_TEXT, F_SMALLB, textdatum_t::middle_center);
    }
  // nós local: ponto azul com halo
  if (g.fix) {
    int x, y;
    if (proj(g.lat, g.lon, x, y)) {
      cv.fillCircle(x, y, 10, C_BLUE_D);
      cv.fillCircle(x, y, 6, C_TEXT);
      cv.fillCircle(x, y, 4, C_BLUE);
    }
  }
}

static void drawRadar(double clat, double clon) {
  const int cx = W / 2, cy = (MAP_TOP + MAP_BOTTOM) / 2 + 4;
  const int radiusPx = (MAP_BOTTOM - MAP_TOP) / 2 - 8;
  const double kx = 111.32 * cos(clat * M_PI / 180.0), ky = 110.57;
  double maxKm = 0.5;
  for (size_t i = 0; i < D.nodes->count(); i++) {
    const Node& n = D.nodes->at(i);
    if (!n.hasPos) continue;
    double km = haversineKm(clat, clon, n.lat(), n.lon());
    if (km < 80 && km > maxKm) maxKm = km;
  }
  float kmpp = mapKmPerPx > 0 ? mapKmPerPx : float(maxKm * 1.15 / radiusPx);
  cv.fillCircle(cx, cy, radiusPx, C_PANEL);
  for (int r = 1; r <= 3; r++) {
    int rp = radiusPx * r / 3;
    cv.drawCircle(cx, cy, rp, C_LINE);
    char buf[16];
    fmtDist(rp * kmpp, buf, sizeof(buf));
    txt(cx + 4, cy - rp + 2, buf, C_FAINT, F_SMALL);
  }
  cv.drawFastHLine(cx - radiusPx, cy, radiusPx * 2, C_LINE);
  cv.drawFastVLine(cx, cy - radiusPx, radiusPx * 2, C_LINE);
  txt(cx, cy - radiusPx - 1, "N", C_RED, F_SMALLB, textdatum_t::bottom_center);
  int off = 0;
  drawMapPins(
      [&](double lat, double lon, int& x, int& y) {
        x = cx + int((lon - clon) * kx / kmpp);
        y = cy - int((lat - clat) * ky / kmpp);
        return x > -10 && x < W + 10 && y > MAP_TOP + 10 && y < MAP_BOTTOM + 10;
      },
      off, true);
  if (off) {
    char b[24];
    snprintf(b, sizeof(b), "+%d %s", off, L("fora", "outside"));
    pill(W - 8 - txtW(b, F_SMALL) - 12, MAP_BOTTOM - 21, b, C_DIM, C_PANEL);
  }
  pill(8, MAP_BOTTOM - 21, L("radar \xC2\xB7 sem mapa no SD", "radar \xC2\xB7 no SD map"), C_DIM, C_PANEL);
}

static void drawMap() {
  checkMapZooms();
  double clat, clon;
  bool haveMe;
  if (!mapCenter(clat, clon, haveMe)) {
    txt(W / 2, 96, L("Nenhum n\xC3\xB3 com posi\xC3\xA7\xC3\xA3o.", "No node has a position."), C_DIM, F_BODY,
        textdatum_t::top_center);
    txt(W / 2, 116, L("Espera pelo GPS ou por posi\xC3\xA7\xC3\xB5" "es da rede.", "Wait for GPS or mesh positions."), C_FAINT,
        F_SMALL, textdatum_t::top_center);
    drawHint(L("\xE2\x86\x91\xE2\x86\x93|zoom;OK|pr\xC3\xB3ximo n\xC3\xB3", "\xE2\x86\x91\xE2\x86\x93|zoom;OK|next node"));
    return;
  }
  int z = 0;
  if (mapZoomsMask) {
    z = mapZoom && (mapZoomsMask & (1UL << mapZoom)) ? mapZoom : autoZoom(clat, clon);
    if (mapZoom && !(mapZoomsMask & (1UL << mapZoom))) mapZoom = 0;
  }
  bool drewTiles = false;
  if (z > 0) {
    double cx, cy;
    mercator(clat, clon, z, cx, cy);
    const double ox = cx - W / 2.0, oy = cy - (MAP_TOP + MAP_BOTTOM) / 2.0;
    cv.setClipRect(0, MAP_TOP, W, MAP_BOTTOM - MAP_TOP);
    const uint32_t maxT = (1UL << z) - 1;
    for (int64_t ty = int64_t(floor((oy + MAP_TOP) / 256)); ty * 256 < oy + MAP_BOTTOM; ty++)
      for (int64_t tx = int64_t(floor(ox / 256)); tx * 256 < ox + W; tx++) {
        if (tx < 0 || ty < 0 || tx > int64_t(maxT) || ty > int64_t(maxT)) continue;
        TileSlot* t = tile(z, uint32_t(tx), uint32_t(ty));
        const int x = int(tx * 256 - ox), y = int(ty * 256 - oy);
        if (t && t->ok && t->spr) {
          t->spr->pushSprite(&cv, x, y);
          drewTiles = true;
        } else {
          for (int gx = 0; gx < 256; gx += 32) cv.drawFastVLine(x + gx, y, 256, C_PANEL);
          for (int gy = 0; gy < 256; gy += 32) cv.drawFastHLine(x, y + gy, 256, C_PANEL);
        }
      }
    if (drewTiles) {
      int off = 0;
      drawMapPins(
          [&](double lat, double lon, int& x, int& y) {
            double px, py;
            mercator(lat, lon, z, px, py);
            x = int(px - ox);
            y = int(py - oy);
            return x > -10 && x < W + 10 && y > MAP_TOP + 10 && y < MAP_BOTTOM + 12;
          },
          off, false);
      cv.clearClipRect();
      const double mPerPx = 156543.03392 * cos(clat * M_PI / 180.0) / double(1UL << z);
      scaleBar(W - 6, MAP_TOP + 5, mPerPx);
      if (off) {
        char b[24];
        snprintf(b, sizeof(b), "+%d %s", off, L("fora", "outside"));
        pill(W - 6 - txtW(b, F_SMALL) - 12, MAP_TOP + 25, b, C_DIM, C_PANEL);
      }
      char zb[16];
      snprintf(zb, sizeof(zb), "zoom %d%s", z, mapZoom ? "" : " auto");
      pill(6, MAP_BOTTOM - 20, zb, C_DIM, C_PANEL);
      txt(W - 4, MAP_BOTTOM - 2, "\xC2\xA9 OpenStreetMap", C_FAINT, F_SMALL, textdatum_t::bottom_right);
    }
    cv.clearClipRect();
  }
  if (!drewTiles) {
    cv.fillRect(0, MAP_TOP, W, MAP_BOTTOM - MAP_TOP, C_BG);
    drawRadar(clat, clon);
  }
  focusCard();
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|pr\xC3\xB3ximo n\xC3\xB3;Enter|detalhes",
             "\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|next node;Enter|details"));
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
  checkMapZooms();
  if (mapZoomsMask && (ev.kind == IN_UP || ev.kind == IN_DOWN)) {
    // mosaicos: passa ao zoom seguinte que exista no cartão
    double clat, clon;
    bool haveMe;
    int z = mapZoom;
    if (!z && mapCenter(clat, clon, haveMe)) z = autoZoom(clat, clon);
    const int d = ev.kind == IN_UP ? 1 : -1;
    for (int k = z + d; k >= 1 && k <= 18; k += d)
      if (mapZoomsMask & (1UL << k)) { mapZoom = k; break; }
    return;
  }
  const int radiusPx = (BOTTOM - TOP) / 2 - 8;
  if (mapKmPerPx <= 0 && (ev.kind == IN_UP || ev.kind == IN_DOWN)) mapKmPerPx = 10.0f / radiusPx;
  if (ev.kind == IN_UP) mapKmPerPx /= 1.5f;
  else if (ev.kind == IN_DOWN) mapKmPerPx *= 1.5f;
  else if (ev.kind == IN_CLICK) focusNextWithPos();
  else if (ev.kind == IN_KEY && ev.key == '0') { mapKmPerPx = 0; mapZoom = 0; }
  else if (ev.kind == IN_KEY && ev.key == '\r' && focusNode) {
    refreshNodeOrder();
    for (size_t i = 0; i < nodeOrderN; i++)
      if (D.nodes->at(nodeOrder[i]).num == focusNode) { nodeSel = int(i); nodeDetail = true; tab = T_NODES; }
  }
  if (mapKmPerPx > 0 && mapKmPerPx < 0.0005f) mapKmPerPx = 0.0005f;
}

// ── Navegação ───────────────────────────────────────────────────────────────
// Nós com posição, do mais perto para o mais longe.
static size_t navList(uint16_t* out) {
  const GpsState& g = gps::state();
  uint16_t order[MAX_NODES];
  size_t n = D.nodes->sorted(order, MAX_NODES, NodeDB::BY_DISTANCE, nullptr, g.lat, g.lon, g.fix), k = 0;
  for (size_t i = 0; i < n; i++) {
    const Node& nd = D.nodes->at(order[i]);
    if (nd.hasPos && nd.num != D.mesh->localNum()) out[k++] = order[i];
  }
  return k;
}

static void drawNav() {
  const GpsState& g = gps::state();
  char buf[96], f[64];
  // bússola: cima = curso GPS quando nos mexemos, senão o norte
  const int cx = 82, cy = TOP + 95, R = 70;
  const bool moving = g.fix && g.speedKmh > 3;
  const float up = moving ? g.courseDeg : 0;
  cv.fillCircle(cx, cy, R, C_PANEL);
  cv.drawCircle(cx, cy, R, C_LINE);
  cv.drawCircle(cx, cy, R - 15, C_LINE);
  for (int d = 0; d < 360; d += 15) {
    float a = (d - up) * float(M_PI) / 180.0f;
    int l = d % 90 == 0 ? 8 : d % 45 == 0 ? 5 : 3;
    cv.drawLine(cx + int(sinf(a) * (R - 2)), cy - int(cosf(a) * (R - 2)), cx + int(sinf(a) * (R - 2 - l)),
                cy - int(cosf(a) * (R - 2 - l)), d % 90 == 0 ? C_TEXT : C_FAINT);
  }
  static const char* pts[] = {"N", "E", "S", "O"};
  static const char* ptsEn[] = {"N", "E", "S", "W"};
  for (int i = 0; i < 4; i++) {
    float a = (i * 90 - up) * float(M_PI) / 180.0f;
    int x = cx + int(sinf(a) * (R - 22)), y = cy - int(cosf(a) * (R - 22));
    txt(x, y + 1, (config::get().lang ? ptsEn : pts)[i], i == 0 ? C_RED : C_DIM, i == 0 ? F_BOLD : F_SMALL,
        textdatum_t::middle_center);
  }
  const Node* t = D.nodes->get(focusNode);
  const int x0 = 166;
  int y = TOP + 6;
  if (t) {
    nodeBadge(x0, y, t->num, 0, 16);
    int bx = x0 + txtW(shortLabel(t->num), F_SMALLB) + 16;
    fit(t->longName[0] ? t->longName : t->label(), W - bx - 6, f, sizeof(f), F_BOLD);
    txt(bx, y + 8, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
  }
  y += 22;
  if (t && t->hasPos && g.fix) {
    double km = haversineKm(g.lat, g.lon, t->lat(), t->lon());
    double brg = bearingDeg(g.lat, g.lon, t->lat(), t->lon());
    float rel = float(brg) - up;
    float a = rel * float(M_PI) / 180.0f;
    bool ahead = fabsf(fmodf(rel + 540.0f, 360.0f) - 180.0f) < 15;
    uint16_t col = ahead || !moving ? C_ACCENT : C_GOLD;
    // agulha
    int tx = cx + int(sinf(a) * (R - 24)), ty = cy - int(cosf(a) * (R - 24));
    int lx = cx + int(cosf(a) * 9), ly = cy + int(sinf(a) * 9);
    int rx = cx - int(cosf(a) * 9), ry = cy - int(sinf(a) * 9);
    int bx = cx - int(sinf(a) * (R - 42)), by = cy + int(cosf(a) * (R - 42));
    cv.fillTriangle(bx, by, lx, ly, rx, ry, C_LINE);
    cv.fillTriangle(tx, ty, lx, ly, rx, ry, col);
    cv.fillCircle(cx, cy, 5, C_TEXT);
    cv.fillCircle(cx, cy, 2, C_BG);
    // distância grande
    char num[16], unit[8];
    if (km < 1) { snprintf(num, sizeof(num), "%.0f", km * 1000); snprintf(unit, sizeof(unit), "m"); }
    else if (km < 100) { snprintf(num, sizeof(num), "%.1f", km); snprintf(unit, sizeof(unit), "km"); }
    else { snprintf(num, sizeof(num), "%.0f", km); snprintf(unit, sizeof(unit), "km"); }
    txt(x0, y, num, C_TEXT, F_BIG);
    txt(x0 + txtW(num, F_BIG) + 4, y + 18, unit, C_DIM, F_TITLE);
    y += 42;
    static const char* cp[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
    static const char* cpEn[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    snprintf(buf, sizeof(buf), "%s %.0f\xC2\xB0 %s", L("Rumo", "Bearing"), brg, (config::get().lang ? cpEn : cp)[int((brg + 22.5) / 45) % 8]);
    txt(x0, y, buf, col, F_BOLD);
    y += 17;
    char age[16];
    fmtAge(millis() - t->posMs, age, sizeof(age));
    snprintf(buf, sizeof(buf), "%s %s", L("posi\xC3\xA7\xC3\xA3o de h\xC3\xA1", "position"), age);
    txt(x0, y, buf, C_DIM, F_SMALL);
    y += 13;
    char hops[16];
    hopsText(*t, hops, sizeof(hops));
    snprintf(buf, sizeof(buf), "SNR %.1f dB \xC2\xB7 %s", t->snr, hops);
    txt(x0, y, buf, C_DIM, F_SMALL);
    y += 13;
    txt(x0, y, moving ? L("cima = curso GPS", "up = GPS course") : L("cima = norte", "up = north"), C_FAINT, F_SMALL);
  } else {
    cv.fillCircle(cx, cy, 5, C_TEXT);
    txt(x0, y + 4, t ? (!g.fix ? L("\xC3\x80 espera de GPS", "Waiting for GPS fix") : L("Sem posi\xC3\xA7\xC3\xA3o", "No position"))
                     : L("Nenhum n\xC3\xB3 escolhido", "No node chosen"),
        C_DIM, F_BODY);
    txt(x0, y + 22, L("\xE2\x86\x91\xE2\x86\x93 escolhe um n\xC3\xB3", "\xE2\x86\x91\xE2\x86\x93 to pick a node"), C_FAINT, F_SMALL);
  }
  // o nosso GPS
  const int gy = BOTTOM - 50;
  cv.fillRoundRect(x0 - 4, gy, W - x0 - 2, 45, 7, C_PANEL);
  uint16_t gc = g.fix ? C_ACCENT : g.present ? C_GOLD : C_RED;
  icGps(x0 + 3, gy + 6, gc);
  if (g.fix) snprintf(buf, sizeof(buf), "GPS \xC2\xB7 %u sat \xC2\xB7 HDOP %.1f", g.sats, g.hdop);
  else if (g.present) snprintf(buf, sizeof(buf), "GPS %s \xC2\xB7 %u sat", L("sem fix", "no fix"), g.sats);
  else snprintf(buf, sizeof(buf), "GPS %s", L("sem dados", "no data"));
  txt(x0 + 18, gy + 11, buf, gc, F_SMALL, textdatum_t::middle_left);
  if (g.fix) {
    snprintf(buf, sizeof(buf), "%.5f  %.5f", g.lat, g.lon);
    txt(x0 + 3, gy + 20, buf, C_DIM, F_SMALL);
    snprintf(buf, sizeof(buf), "%.0f m \xC2\xB7 %.0f km/h", g.altM, g.speedKmh);
    txt(x0 + 3, gy + 32, buf, C_DIM, F_SMALL);
  } else {
    snprintf(buf, sizeof(buf), "%u baud", unsigned(g.baud));
    txt(x0 + 3, gy + 24, buf, C_FAINT, F_SMALL);
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|outro n\xC3\xB3;M|ver no mapa;OK|detalhes", "\xE2\x86\x91\xE2\x86\x93|other node;M|on map;OK|details"));
}

static void handleNav(const InputEvent& ev) {
  uint16_t list[MAX_NODES];
  size_t n = navList(list);
  if (!n) return;
  int cur = -1;
  for (size_t i = 0; i < n; i++)
    if (D.nodes->at(list[i]).num == focusNode) cur = int(i);
  if (ev.kind == IN_UP) focusNode = D.nodes->at(list[cur <= 0 ? n - 1 : cur - 1]).num;
  else if (ev.kind == IN_DOWN) focusNode = D.nodes->at(list[cur < 0 || cur + 1 >= int(n) ? 0 : cur + 1]).num;
  else if (ev.kind == IN_KEY && (ev.key == 'm' || ev.key == 'M')) tab = T_MAP;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && focusNode) {
    refreshNodeOrder();
    for (size_t i = 0; i < nodeOrderN; i++)
      if (D.nodes->at(nodeOrder[i]).num == focusNode) { nodeSel = int(i); nodeDetail = true; nodeMenuSel = 0; tab = T_NODES; }
  }
}

// ── Traceroute ──────────────────────────────────────────────────────────────
static void drawTrace() {
  const TraceState& tr = D.mesh->trace();
  char buf[120], f[96];
  // cabeçalho: destino e estado
  int y = TOP + 4;
  cv.fillRoundRect(6, y, W - 12, 30, 7, C_PANEL);
  const uint32_t target = tr.phase != TraceState::IDLE ? tr.target : focusNode;
  if (target) {
    nodeBadge(12, y + 7, target, 40, 16);
    fit(nodeLong(target), 150, f, sizeof(f), F_BOLD);
    txt(58, y + 15, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
  } else {
    txt(14, y + 15, L("Escolhe um n\xC3\xB3 nos N\xC3\xB3s (tecla T)", "Pick a node in Nodes (key T)"), C_DIM, F_BODY,
        textdatum_t::middle_left);
  }
  switch (tr.phase) {
    case TraceState::WAITING:
      snprintf(buf, sizeof(buf), "%s %us", L("\xC3\xA0 espera", "waiting"), unsigned((millis() - tr.startedMs) / 1000));
      pill(W - 12 - txtW(buf, F_SMALL) - 12, y + 8, buf, C_GOLD, C_GOLD_D);
      break;
    case TraceState::TIMEOUT:
      snprintf(buf, sizeof(buf), "%s", L("sem resposta", "no reply"));
      pill(W - 12 - txtW(buf, F_SMALL) - 12, y + 8, buf, C_RED, rgb(64, 24, 24));
      break;
    case TraceState::DONE:
      snprintf(buf, sizeof(buf), "%.1f s", (tr.doneMs - tr.startedMs) / 1000.0f);
      pill(W - 12 - txtW(buf, F_SMALL) - 12, y + 8, buf, C_ACCENT, C_ACCENT_D);
      break;
    default:
      break;
  }
  y += 38;
  if (tr.phase != TraceState::DONE) {
    const char* msg = tr.phase == TraceState::IDLE ? L("Nenhum traceroute ainda.", "No traceroute yet.")
                    : tr.phase == TraceState::WAITING ? L("A rota aparece quando o destino responder.", "The route shows when the target replies.")
                                                      : L("O destino n\xC3\xA3o respondeu a tempo.", "The target did not answer in time.");
    txt(W / 2, y + 40, msg, C_DIM, F_BODY, textdatum_t::top_center);
    drawHint(L("OK|traceroute ao destino;30 s entre cada", "OK|trace the target;30 s apart"));
    return;
  }
  // duas colunas: ida e volta, cada salto com o SNR com que foi ouvido
  auto column = [&](int x, const char* title, const uint32_t* route, int rlen, const int8_t* snr, int slen,
                    uint32_t from, uint32_t to, float lastSnr, bool lastFromLocal) {
    int yy = y;
    sectionLabel(x, yy + 6, title, x + 144);
    yy += 16;
    uint32_t hops[mesh::MAX_ROUTE + 2];
    int n = 0;
    hops[n++] = from;
    for (int i = 0; i < rlen; i++) hops[n++] = route[i];
    hops[n++] = to;
    const int step = min(22, (BOTTOM - yy - 4) / n);
    for (int i = 0; i < n; i++) {
      const int ry = yy + i * step;
      if (i + 1 < n) cv.drawFastVLine(x + 20, ry + 16, step - 16, C_LINE);
      if (hops[i] == 0xFFFFFFFF) badge(x, ry, "?", C_LINE, 40, 16, C_TEXT);
      else nodeBadge(x, ry, hops[i], 40, 16);
      if (i == 0) {
        txt(x + 48, ry + 8, L("origem", "origin"), C_FAINT, F_SMALL, textdatum_t::middle_left);
        continue;
      }
      bool has = (i - 1) < slen;
      float v = has ? snr[i - 1] / 4.0f : 0;
      if (i == n - 1 && lastFromLocal) { has = true; v = lastSnr; }
      if (has) {
        icSignal(x + 48, ry + 3, v);
        snprintf(buf, sizeof(buf), "%.1f dB", v);
        txt(x + 68, ry + 8, buf, snrColor(v), F_SMALL, textdatum_t::middle_left);
      } else {
        txt(x + 48, ry + 8, "?", C_FAINT, F_SMALL, textdatum_t::middle_left);
      }
    }
  };
  column(8, L("Ida", "Forward"), tr.rd.route, tr.rd.routeLen, tr.rd.snrTowards, tr.rd.snrTowardsLen,
         D.mesh->localNum(), tr.target, 0, false);
  column(166, L("Volta", "Back"), tr.rd.routeBack, tr.rd.routeBackLen, tr.rd.snrBack, tr.rd.snrBackLen, tr.target,
         D.mesh->localNum(), tr.snrBackLocal, true);
  drawHint(L("OK|repetir;30 s entre cada;nos N\xC3\xB3s: T", "OK|again;30 s apart;in Nodes: T"));
}

static void handleTrace(const InputEvent& ev) {
  if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) {
    if (!focusNode) { toast(L("Escolhe um n\xC3\xB3 primeiro", "Pick a node first")); return; }
    if (D.mesh->startTraceroute(focusNode)) toast(L("Traceroute enviado", "Traceroute sent"));
    else toast(L("Espera 30 s entre traceroutes", "Wait 30 s between traceroutes"));
  }
}

// ── Métricas ────────────────────────────────────────────────────────────────
// Gráfico de barras num cartão: título em cima, barras arredondadas.
static void chartCard(int x, int y, int w, int h, const char* title, const char* right, const float* v, int n,
                      float maxV, uint16_t color, float limit = -1) {
  cv.fillRoundRect(x, y, w, h, 7, C_PANEL);
  txt(x + 8, y + 5, title, C_DIM, F_SMALL);
  if (right) txt(x + w - 8, y + 5, right, C_FAINT, F_SMALL, textdatum_t::top_right);
  const int gx = x + 8, gy = y + 20, gw = w - 16, gh = h - 26;
  if (maxV <= 0) maxV = 1;
  const float bw = float(gw) / n;
  for (int i = 0; i < n; i++) {
    float f = v[i] > maxV ? 1.0f : v[i] / maxV;
    int bh = int(gh * f);
    int bx = gx + int(i * bw), bwi = max(1, int(bw) - (bw >= 4 ? 2 : 0));
    if (bh < 2) cv.fillRect(bx, gy + gh - 2, bwi, 2, C_LINE);
    else cv.fillRoundRect(bx, gy + gh - bh, bwi, bh, bwi >= 4 ? 2 : 0, color);
  }
  if (limit >= 0 && limit <= maxV) {
    int ly = gy + gh - int(gh * limit / maxV);
    for (int xx = gx; xx < gx + gw; xx += 5) cv.drawFastHLine(xx, ly, 3, C_RED);
  }
}

// Linha chave → valor dentro de um cartão, com divisória.
static void kvRow(int x, int y, int w, const char* k, const char* v, uint16_t vc = C_TEXT, bool line = true) {
  txt(x + 8, y + 10, k, C_DIM, F_SMALL, textdatum_t::middle_left);
  char f[64];
  fit(v, w - 16 - txtW(k, F_SMALL) - 10, f, sizeof(f), F_BOLD);
  txt(x + w - 8, y + 10, f, vc, F_BOLD, textdatum_t::middle_right);
  if (line) cv.drawFastHLine(x + 8, y + 20, w - 16, C_LINE);
}

// Cartão com um número grande.
static void kpi(int x, int y, int w, int h, const char* k, const char* v, const char* sub, uint16_t accent) {
  cv.fillRoundRect(x, y, w, h, 7, C_PANEL);
  cv.fillRoundRect(x, y + 8, 3, h - 16, 1, accent);
  char f[40];
  fit(k, w - 14, f, sizeof(f), F_SMALL);
  txt(x + 9, y + 5, f, C_DIM, F_SMALL);
  fit(v, w - 14, f, sizeof(f), F_TITLE);
  txt(x + 9, y + 17, f, C_TEXT, F_TITLE);
  fit(sub, w - 14, f, sizeof(f), F_SMALL);
  txt(x + 9, y + 35, f, C_FAINT, F_SMALL);
}

static void drawMetrics() {
  const Metrics& m = *D.metrics;
  const uint32_t now = millis();
  char buf[96], v[48], sub[48];
  static const char* titlesPt[] = {"Vis\xC3\xA3o geral", "N\xC3\xB3 local", "Canal e airtime", "Qualidade RF",
                                   "Tr\xC3\xA1" "fego", "Fiabilidade e lat\xC3\xAAncia", "Vizinhan\xC3\xA7" "a e alcance",
                                   "N\xC3\xB3s e bateria"};
  static const char* titlesEn[] = {"Overview", "Local node", "Channel & airtime", "RF quality",
                                   "Traffic", "Reliability & latency", "Neighbourhood & range", "Nodes & battery"};
  txt(8, TOP + 10, (config::get().lang ? titlesEn : titlesPt)[metricsPage], C_TEXT, F_BOLD, textdatum_t::middle_left);
  int px = W - 8 - (METRICS_PAGES - 1) * 6 - 12;
  for (int i = 0; i < METRICS_PAGES; i++) {
    if (i == metricsPage) cv.fillRoundRect(px, TOP + 8, 9, 4, 2, C_ACCENT);
    else cv.fillCircle(px + 1, TOP + 10, 1, C_FAINT);
    px += i == metricsPage ? 12 : 6;
  }
  int y = TOP + 22;
  const int CW = W - 16;
  switch (metricsPage) {
    case 0: {
      const int gw = (CW - 2 * 6) / 3, gh = 50;
      uint32_t lastHour = 0;
      if (const HourBucket* b = m.hour(now, 0)) lastHour = b->rx;
      snprintf(v, sizeof(v), "%u", unsigned(m.rxTotal));
      snprintf(sub, sizeof(sub), "+%u %s", unsigned(lastHour), L("esta hora", "this hour"));
      kpi(8, y, gw, gh, L("Pacotes RX", "Packets RX"), v, sub, C_BLUE);
      int direct = 0;
      for (size_t i = 0; i < D.nodes->count(); i++) {
        const Node& n = D.nodes->at(i);
        direct += n.hops == 0 && !n.viaMqtt && n.num != D.mesh->localNum() && now - n.lastHeardMs < 3600000;
      }
      snprintf(v, sizeof(v), "%u", unsigned(D.nodes->heardWithin(now, 3600000)));
      snprintf(sub, sizeof(sub), "%d %s \xC2\xB7 %u/24h", direct, L("diretos", "direct"), unsigned(D.nodes->heardWithin(now, 86400000)));
      kpi(8 + gw + 6, y, gw, gh, L("N\xC3\xB3s (1 h)", "Nodes (1 h)"), v, sub, C_ACCENT);
      snprintf(v, sizeof(v), "%.1f dB", m.avgSnr());
      kpi(8 + 2 * (gw + 6), y, gw, gh, L("SNR m\xC3\xA9" "dio", "Avg SNR"), m.snrN ? v : "-",
          m.avgSnr() < -10 ? L("sinal fraco", "weak signal") : L("sinal razo\xC3\xA1vel", "signal fine"), snrColor(m.avgSnr()));
      y += gh + 6;
      snprintf(v, sizeof(v), "%.1f%%", m.channelUtilization(now));
      snprintf(sub, sizeof(sub), "TX %.2f%% / %.0f%%", m.airUtilTx(now), D.mesh->region().dutyCycle);
      kpi(8, y, gw, gh, L("Canal (ChU)", "Channel (ChU)"), v, sub, m.airUtilTx(now) > 8 ? C_RED : C_CYAN);
      if (m.dmSent) {
        snprintf(v, sizeof(v), "%u%%", unsigned(m.dmAcked * 100 / m.dmSent));
        snprintf(sub, sizeof(sub), "%u %s %u", unsigned(m.dmAcked), L("de", "of"), unsigned(m.dmSent));
      } else {
        snprintf(v, sizeof(v), "-");
        snprintf(sub, sizeof(sub), "%s", L("nenhuma enviada", "none sent"));
      }
      kpi(8 + gw + 6, y, gw, gh, L("DMs entregues", "DMs delivered"), v, sub, C_ACCENT);
      snprintf(v, sizeof(v), "%.2f", m.avgHops());
      snprintf(sub, sizeof(sub), "hop limit %u", config::get().hopLimit);
      kpi(8 + 2 * (gw + 6), y, gw, gh, L("Saltos m\xC3\xA9" "dios", "Avg hops"), v, sub, C_PURPLE);
      y += gh + 6;
      float hrs[HOURS];
      float mx = 1;
      for (int i = 0; i < HOURS; i++) {
        const HourBucket* b = m.hour(now, HOURS - 1 - i);
        hrs[i] = b ? b->rx : 0;
        mx = max(mx, hrs[i]);
      }
      chartCard(8, y, CW, BOTTOM - 5 - y, L("Pacotes por hora", "Packets per hour"), "24 h", hrs, HOURS, mx, C_BLUE);
      break;
    }
    case 1: {
      cv.fillRoundRect(8, y, CW, 8 * 21 + 4, 7, C_PANEL);
      y += 2;
      char id[12];
      mesh::nodeIdString(D.mesh->localNum(), id);
      snprintf(v, sizeof(v), "%s %s", shortLabel(D.mesh->localNum()), id);
      kvRow(8, y, CW, L("N\xC3\xB3", "Node"), v, C_GOLD);
      y += 21;
      snprintf(v, sizeof(v), "%.3f MHz %s %s", D.mesh->frequency(), D.mesh->region().name, D.mesh->preset().name);
      kvRow(8, y, CW, L("R\xC3\xA1" "dio", "Radio"), v);
      y += 21;
      snprintf(v, sizeof(v), "%.2f V (%d%%)", power::voltage(), min(power::percent(), 100));
      kvRow(8, y, CW, L("Bateria", "Battery"), v);
      y += 21;
      uint32_t up = D.mesh->uptimeS();
      snprintf(v, sizeof(v), "%ud %02uh %02um", unsigned(up / 86400), unsigned(up % 86400 / 3600), unsigned(up % 3600 / 60));
      kvRow(8, y, CW, "Uptime", v);
      y += 21;
      snprintf(v, sizeof(v), "%u KB \xC2\xB7 PSRAM %u KB", unsigned(ESP.getFreeHeap() / 1024), unsigned(ESP.getFreePsram() / 1024));
      kvRow(8, y, CW, L("Mem\xC3\xB3ria livre", "Free memory"), v);
      y += 21;
      kvRow(8, y, CW, L("Cart\xC3\xA3o SD", "SD card"), D.sdOk() ? L("presente", "present") : L("ausente", "absent"),
            D.sdOk() ? C_ACCENT : C_DIM);
      y += 21;
      snprintf(v, sizeof(v), "%u", unsigned(D.mesh->queueLength()));
      kvRow(8, y, CW, L("Fila TX", "TX queue"), v);
      y += 21;
      size_t mine = 0, total = D.msgs->count();
      for (size_t i = 0; i < total; i++) mine += D.msgs->at(i).from == D.mesh->localNum();
      snprintf(v, sizeof(v), "%u %s \xC2\xB7 %u %s", unsigned(total - mine), L("recebidas", "received"), unsigned(mine),
               L("enviadas", "sent"));
      kvRow(8, y, CW, L("Mensagens", "Messages"), v, C_TEXT, false);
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
      snprintf(buf, sizeof(buf), "ChU %.1f%% %s", m.channelUtilization(now), L("agora", "now"));
      const int h1 = 92;
      if (n) chartCard(8, y, CW, h1, buf, L("a cada 10 min", "every 10 min"), s, n, mx, C_CYAN);
      else {
        cv.fillRoundRect(8, y, CW, h1, 7, C_PANEL);
        txt(16, y + 5, buf, C_DIM, F_SMALL);
        txt(W / 2, y + 46, L("primeira amostra aos 10 min", "first sample at 10 min"), C_FAINT, F_SMALL, textdatum_t::top_center);
      }
      y += h1 + 6;
      float duty[HOURS];
      for (int i = 0; i < HOURS; i++) {
        const HourBucket* b = m.hour(now, HOURS - 1 - i);
        duty[i] = b ? b->txAirMs / 36000.0f : 0;  // % da hora
      }
      const float limit = D.mesh->region().dutyCycle;
      snprintf(buf, sizeof(buf), "%s", L("Duty cycle TX por hora", "TX duty cycle per hour"));
      snprintf(v, sizeof(v), "%s %.0f%%", L("limite", "limit"), limit);
      chartCard(8, y, CW, BOTTOM - 5 - y, buf, limit < 100 ? v : nullptr, duty, HOURS, limit < 100 ? limit * 1.2f : 10,
                C_ORANGE, limit < 100 ? limit : -1);
      break;
    }
    case 3: {
      float s[SNR_BINS], r[RSSI_BINS], h[8];
      float ms = 1, mr = 1, mh = 1;
      for (int i = 0; i < SNR_BINS; i++) ms = max(ms, s[i] = float(m.snrHist[i]));
      for (int i = 0; i < RSSI_BINS; i++) mr = max(mr, r[i] = float(m.rssiHist[i]));
      for (int i = 0; i < 8; i++) mh = max(mh, h[i] = float(m.hopsHist[i]));
      const int hw = (CW - 6) / 2;
      chartCard(8, y, hw, 92, "SNR", "-20 \xE2\x80\xA6 +12 dB", s, SNR_BINS, ms, C_ACCENT);
      chartCard(8 + hw + 6, y, hw, 92, "RSSI", "-130 \xE2\x80\xA6 -30", r, RSSI_BINS, mr, C_BLUE);
      y += 98;
      chartCard(8, y, hw, BOTTOM - 5 - y, L("Saltos", "Hops"), "0 \xE2\x80\xA6 7", h, 8, mh, C_GOLD);
      const int kx = 8 + hw + 6;
      cv.fillRoundRect(kx, y, hw, BOTTOM - 5 - y, 7, C_PANEL);
      snprintf(v, sizeof(v), "%u", unsigned(m.hopExhausted));
      kvRow(kx, y + 2, hw, L("hop limit esgotado", "hop limit hit"), v, m.hopExhausted ? C_ORANGE : C_TEXT);
      snprintf(v, sizeof(v), "%u/%u", unsigned(m.rxDirect), unsigned(m.rxRelayed));
      kvRow(kx, y + 23, hw, L("diretos/relay", "direct/relayed"), v);
      if (m.snrN)
        txt(kx + 8, y + 54, m.avgSnr() < -10 ? L("sinal fraco: antena?", "weak: check antenna") : L("sinal razo\xC3\xA1vel", "signal fine"),
            m.avgSnr() < -10 ? C_ORANGE : C_ACCENT, F_SMALL);
      break;
    }
    case 4: {
      const int ch = BOTTOM - 5 - y - 48;
      cv.fillRoundRect(8, y, CW, ch, 7, C_PANEL);
      float mx = 1;
      int n = 0;
      for (int i = 0; i < PORT_SLOTS; i++) mx = max(mx, float(m.portCount[i]));
      for (int i = 0; i < PORT_SLOTS && 6 + n * 15 < ch - 12; i++) {
        if (!m.portCount[i]) continue;
        const int ry = y + 6 + n * 15;
        txt(16, ry + 6, mesh::portName(m.portId[i]), C_TEXT, F_SMALL, textdatum_t::middle_left);
        int bw = max(3, int(150 * m.portCount[i] / mx));
        cv.fillRoundRect(110, ry + 1, bw, 10, 3, C_BLUE);
        snprintf(buf, sizeof(buf), "%u", unsigned(m.portCount[i]));
        txt(116 + bw, ry + 6, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
        n++;
      }
      if (!n) txt(W / 2, y + ch / 2 - 6, L("ainda sem tr\xC3\xA1" "fego decifrado", "no decoded traffic yet"), C_FAINT, F_SMALL, textdatum_t::top_center);
      y += ch + 6;
      const int hw = (CW - 6) / 2;
      cv.fillRoundRect(8, y, hw, 42, 7, C_PANEL);
      cv.fillRoundRect(8 + hw + 6, y, hw, 42, 7, C_PANEL);
      snprintf(v, sizeof(v), "%u / %u", unsigned(m.rxTotal - m.rxMqtt), unsigned(m.rxMqtt));
      kvRow(8, y + 1, hw, "RF / MQTT", v);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxUndecodable));
      kvRow(8, y + 21, hw, L("n\xC3\xA3o decifrados", "undecoded"), v, C_TEXT, false);
      snprintf(v, sizeof(v), "%u", unsigned(m.txRebroadcast));
      kvRow(8 + hw + 6, y + 1, hw, L("retransmitidos", "rebroadcast"), v);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxDup));
      kvRow(8 + hw + 6, y + 21, hw, L("duplicados", "duplicates"), v, C_TEXT, false);
      break;
    }
    case 5: {
      sectionLabel(10, y + 5, L("Entregas", "Delivery"));
      y += 12;
      cv.fillRoundRect(8, y, CW, 4 * 21 + 2, 7, C_PANEL);
      if (m.dmSent) snprintf(v, sizeof(v), "%u/%u (%u%%)", unsigned(m.dmAcked), unsigned(m.dmSent), unsigned(m.dmAcked * 100 / m.dmSent));
      else snprintf(v, sizeof(v), "-");
      kvRow(8, y + 1, CW, L("DMs com ACK", "DMs ACKed"), v, C_ACCENT);
      snprintf(v, sizeof(v), "%u", unsigned(m.dmFailed));
      kvRow(8, y + 22, CW, L("DMs falhadas", "DMs failed"), v, m.dmFailed ? C_RED : C_TEXT);
      if (m.chSent) snprintf(v, sizeof(v), "%u/%u", unsigned(m.chConfirmed), unsigned(m.chSent));
      else snprintf(v, sizeof(v), "-");
      kvRow(8, y + 43, CW, L("Canal confirmadas", "Channel confirmed"), v);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxDup));
      kvRow(8, y + 64, CW, L("Duplicados ouvidos", "Duplicates heard"), v, C_TEXT, false);
      y += 4 * 21 + 10;
      sectionLabel(10, y + 5, L("Lat\xC3\xAAncia envio \xE2\x86\x92 ACK", "Send \xE2\x86\x92 ACK latency"));
      y += 12;
      uint32_t avg, med, p90;
      const int gw = (CW - 12) / 3;
      if (m.latency(avg, med, p90)) {
        const char* ks[] = {L("m\xC3\xA9" "dia", "average"), L("mediana", "median"), "P90"};
        uint32_t vs[] = {avg, med, p90};
        for (int i = 0; i < 3; i++) {
          snprintf(v, sizeof(v), "%.1f s", vs[i] / 1000.0f);
          kpi(8 + i * (gw + 6), y, gw, BOTTOM - 5 - y, ks[i], v, "", C_CYAN);
        }
      } else {
        cv.fillRoundRect(8, y, CW, BOTTOM - 5 - y, 7, C_PANEL);
        txt(W / 2, y + 14, L("sem DMs com ACK ainda", "no ACKed DMs yet"), C_FAINT, F_SMALL, textdatum_t::top_center);
      }
      break;
    }
    case 6: {
      const int hw = (CW - 6) / 2, h = BOTTOM - 5 - y;
      // quem retransmite mais (byte relay_node → nó com esse último byte)
      cv.fillRoundRect(8, y, hw, h, 7, C_PANEL);
      txt(16, y + 5, L("Quem retransmite", "Top relayers"), C_DIM, F_SMALL);
      uint8_t top[6] = {0};
      uint32_t cnt[6] = {0};
      for (int b = 1; b < 256; b++) {
        uint32_t c = m.relayCount[b];
        for (int k = 0; k < 6; k++) {
          if (c > cnt[k]) {
            for (int j = 5; j > k; j--) { cnt[j] = cnt[j - 1]; top[j] = top[j - 1]; }
            cnt[k] = c;
            top[k] = uint8_t(b);
            break;
          }
        }
      }
      uint32_t cmax = cnt[0] ? cnt[0] : 1;
      for (int k = 0; k < 6 && cnt[k]; k++) {
        const int ry = y + 20 + k * 21;
        uint32_t who = 0;
        for (size_t i = 0; i < D.nodes->count(); i++)
          if ((D.nodes->at(i).num & 0xFF) == top[k] && D.nodes->at(i).num != D.mesh->localNum()) { who = D.nodes->at(i).num; break; }
        if (who) nodeBadge(14, ry, who, 40, 16);
        else { snprintf(buf, sizeof(buf), "%02x", top[k]); badge(14, ry, buf, C_LINE, 40, 16, C_TEXT); }
        int bw = max(3, int((hw - 96) * cnt[k] / cmax));
        cv.fillRoundRect(60, ry + 4, bw, 8, 3, C_ACCENT);
        snprintf(buf, sizeof(buf), "%u", unsigned(cnt[k]));
        txt(8 + hw - 8, ry + 8, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
      }
      // alcance directo e ligações
      const int rx = 8 + hw + 6;
      cv.fillRoundRect(rx, y, hw, h, 7, C_PANEL);
      txt(rx + 8, y + 5, L("Alcance direto", "Direct range"), C_DIM, F_SMALL);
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
      int yr = y + 19;
      if (far) {
        fmtDist(farKm, v, sizeof(v));
        txt(rx + 8, yr, v, C_TEXT, F_TITLE);
        int bx = rx + 8 + txtW(v, F_TITLE) + 6;
        nodeBadge(bx, yr + 1, far->num, 0, 16);
      } else {
        txt(rx + 8, yr + 2, L("precisa de GPS", "needs GPS"), C_FAINT, F_SMALL);
      }
      yr += 26;
      txt(rx + 8, yr, L("Liga\xC3\xA7\xC3\xB5" "es NeighborInfo", "NeighborInfo links"), C_DIM, F_SMALL);
      yr += 15;
      for (uint8_t i = 0; i < m.linkCount && yr < y + h - 16; i++, yr += 19) {
        int bx = rx + 8;
        bx += nodeBadge(bx, yr, m.links[i].a, 0, 15) + 3;
        txt(bx, yr + 8, "\xE2\x86\x94", C_FAINT, F_SMALL, textdatum_t::middle_left);
        bx += txtW("\xE2\x86\x94", F_SMALL) + 3;
        bx += nodeBadge(bx, yr, m.links[i].b, 0, 15) + 4;
        snprintf(buf, sizeof(buf), "%.1f", m.links[i].snr);
        txt(rx + hw - 8, yr + 8, buf, snrColor(m.links[i].snr), F_SMALL, textdatum_t::middle_right);
      }
      if (!m.linkCount) txt(rx + 8, yr, L("nenhuma ouvida", "none heard"), C_FAINT, F_SMALL);
      break;
    }
    case 7: {
      int rows = 0;
      cv.fillRoundRect(8, y, CW, BOTTOM - 5 - y, 7, C_PANEL);
      y += 5;
      for (size_t i = 0; i < D.nodes->count() && y < BOTTOM - 24; i++) {
        const Node& n = D.nodes->at(i);
        if (!n.hasMetrics || n.num == D.mesh->localNum()) continue;
        nodeBadge(14, y, n.num, 40, 15);
        cv.fillRoundRect(62, y + 3, 90, 9, 4, C_LINE);
        if (n.metrics.hasBattery) {
          float pct = n.metrics.batteryLevel > 100 ? 100 : float(n.metrics.batteryLevel);
          uint16_t c = n.metrics.batteryLevel > 100 ? C_BLUE : (pct < 20 ? C_RED : pct < 40 ? C_GOLD : C_ACCENT);
          cv.fillRoundRect(62, y + 3, max(4, int(90 * pct / 100)), 9, 4, c);
        }
        batteryText(n, buf, sizeof(buf));
        if (n.metrics.hasVoltage) snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), " \xC2\xB7 %.2f V", n.metrics.voltage);
        txt(160, y + 8, buf, C_TEXT, F_SMALL, textdatum_t::middle_left);
        snprintf(buf, sizeof(buf), "up %uh", unsigned(n.metrics.uptimeSeconds / 3600));
        txt(W - 16, y + 8, buf, C_FAINT, F_SMALL, textdatum_t::middle_right);
        y += 19;
        rows++;
      }
      if (!rows) txt(W / 2, y + 20, L("nenhum n\xC3\xB3 enviou telemetria ainda", "no node sent telemetry yet"), C_FAINT, F_SMALL, textdatum_t::top_center);
      break;
    }
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|p\xC3\xA1gina;\xE2\x86\x90\xE2\x86\x92|separador", "\xE2\x86\x91\xE2\x86\x93|page;\xE2\x86\x90\xE2\x86\x92|tab"));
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
  int8_t on = -1;    // ponto ligado/desligado antes do nome (-1 = sem ponto)
  bool fav = false;  // estrela depois do nome
};

// Lista de campos em cartões agrupados por secção, como nas definições de um telemóvel.
static void drawFieldList(int count, int& sel, int& top, void (*get)(int, FieldView&), int bottom) {
  const int RH = 22, y0 = TOP + 3;
  const int visible = (bottom - y0) / RH;
  keepVisible(sel, top, visible);
  FieldView fv, nb;
  char f[200];
  for (int i = 0; i < visible && top + i < count; i++) {
    const int idx = top + i;
    fv = FieldView();
    get(idx, fv);
    const int y = y0 + i * RH;
    const bool s = idx == sel;
    if (fv.type == FT_HEADER) {
      char h[48];
      fit(fv.label, W - 30, h, sizeof(h), F_SMALLB);
      sectionLabel(10, y + 13, h);
      continue;
    }
    // fundo do grupo: cantos arredondados no primeiro e no último
    bool first = idx == 0, last = idx + 1 >= count;
    if (!first) { nb = FieldView(); get(idx - 1, nb); first = nb.type == FT_HEADER; }
    if (!last) { nb = FieldView(); get(idx + 1, nb); last = nb.type == FT_HEADER; }
    const int x = 6, w = W - 14;
    cv.fillRoundRect(x, y, w, RH, (first || last) ? 7 : 0, C_PANEL);
    if (first && !last) cv.fillRect(x, y + RH / 2, w, RH - RH / 2, C_PANEL);
    if (last && !first) cv.fillRect(x, y, w, RH / 2, C_PANEL);
    if (!last && !s) cv.drawFastHLine(x + 10, y + RH - 1, w - 20, C_LINE);
    if (s) {
      cv.fillRoundRect(x, y, w, RH, 7, editing ? C_BLUE_D : C_PANEL2);
      cv.drawRoundRect(x, y, w, RH, 7, editing ? C_BLUE : C_ACCENT);
    }
    // nome (com recuo para as linhas que começam por dois espaços)
    const char* label = fv.label;
    int lx = x + 10;
    if (label[0] == ' ' && label[1] == ' ') { label += 2; lx += 14; }
    if (fv.on >= 0) {
      if (fv.on) cv.fillCircle(lx + 3, y + RH / 2, 3, C_ACCENT);
      else cv.drawCircle(lx + 3, y + RH / 2, 3, C_FAINT);
      lx += 11;
    }
    fit(label, 170, f, sizeof(f), F_BODY);
    txt(lx, y + RH / 2, f, fv.type == FT_ACTION ? C_GOLD : C_TEXT, F_BODY, textdatum_t::middle_left);
    int labelEnd = lx + txtW(f, F_BODY);
    if (fv.fav) { icStar(labelEnd + 8, y + RH / 2, 4, C_GOLD); labelEnd += 14; }
    // valor
    const int vr = x + w - 10;
    const int maxV = vr - labelEnd - 14;
    if (fv.type == FT_BOOL && !(s && editing)) {
      const bool on = strcmp(fv.value, L("sim", "on")) == 0;
      const int sx = vr - 26;
      cv.fillRoundRect(sx, y + 4, 26, 14, 7, on ? C_ACCENT : C_LINE);
      cv.fillCircle(on ? sx + 19 : sx + 7, y + 11, 5, on ? C_BG : C_DIM);
      continue;
    }
    if (s && editing && fv.type == FT_TEXT) {
      const char* p = editBuf;
      while (txtW(p, F_BODY) > maxV - 4 && *p) { p++; while ((uint8_t(*p) & 0xC0) == 0x80) p++; }
      int tw = txtW(p, F_BODY);
      txt(vr - 4, y + RH / 2, p, C_TEXT, F_BODY, textdatum_t::middle_right);
      cv.fillRect(vr - 2, y + 5, 2, RH - 10, C_ACCENT);
      (void)tw;
      continue;
    }
    const bool arrows = fv.type == FT_NUM || fv.type == FT_ENUM;
    fit(fv.value, maxV - (arrows ? 18 : 0), f, sizeof(f), F_BODY);
    uint16_t vc = arrows ? C_ACCENT : C_DIM;
    if (s && editing) vc = C_TEXT;
    if (arrows) {
      txt(vr, y + RH / 2, "\xE2\x86\x94", C_FAINT, F_SMALL, textdatum_t::middle_right);
      txt(vr - 17, y + RH / 2, f, vc, F_BODY, textdatum_t::middle_right);
    } else {
      txt(vr, y + RH / 2, f, vc, F_BODY, textdatum_t::middle_right);
    }
  }
  scrollbar(top, visible, count, y0, bottom);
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
    if (config::get().channel[ch].enabled)
      snprintf(fv.label, sizeof(fv.label), "%s %d (%s)", L("Canal", "Channel"), ch, D.mesh->channelName(ch));
    else
      snprintf(fv.label, sizeof(fv.label), "%s %d (%s)", L("Canal", "Channel"), ch, L("desligado", "disabled"));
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
    fv.on = a.cmd[k].enabled;
    fv.fav = a.cmd[k].who == WHO_FAVORITES;
    snprintf(fv.label, sizeof(fv.label), "%s", autom::builtinLabel(k, config::get().lang));
    snprintf(fv.value, sizeof(fv.value), "%s", a.cmd[k].tpl[0] ? a.cmd[k].tpl : autom::defaultTemplate(k, config::get().lang));
  } else if (i == B_H_CUSTOM) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Personalizados: palavra=resposta", "Custom: word=reply")); }
  else if (isCustomRow(i)) {
    int k = i - B_CUSTOM;
    fv.type = FT_TEXT;
    fv.on = a.custom[k].enabled;
    fv.fav = a.custom[k].who == WHO_FAVORITES;
    snprintf(fv.label, sizeof(fv.label), "%s %d", L("Resposta", "Reply"), k + 1);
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
  const int previewH = isCmdRow(botSel) ? 44 : 0;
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
    snprintf(buf, sizeof(buf), "%s", out);
    const int py = BOTTOM - previewH;
    cv.fillRoundRect(6, py + 1, W - 12, previewH - 4, 7, C_PANEL);
    cv.fillRoundRect(6, py + 6, 3, previewH - 14, 1, C_CYAN);
    char head[32];
    snprintf(head, sizeof(head), "%s \xC2\xB7 %u bytes", L("Pr\xC3\xA9via", "Preview"), unsigned(strlen(out)));
    txt(14, py + 4, head, C_DIM, F_SMALL);
    char lines[2][120];
    int nl = wrap(buf, W - 30, lines, 2, F_SMALL);
    for (int i = 0; i < nl; i++) txt(14, py + 17 + i * 12, lines[i], C_CYAN, F_SMALL);
    (void)f;
  }
  drawHint(editing ? L("Enter|guardar;Del|apagar;OK|acento;vazio = modelo", "Enter|save;Del|delete;OK|accent;empty = default")
                   : L("OK|alterar;Espa\xC3\xA7o|liga/desliga;W|quem;\xE2\x86\x90\xE2\x86\x92|n\xC3\xBAmeros",
                       "OK|change;Space|on/off;W|who;\xE2\x86\x90\xE2\x86\x92|numbers"));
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
  drawHint(editing ? L("Enter|confirmar;Del|apagar;OK|acento", "Enter|confirm;Del|delete;OK|accent")
                   : L("\xE2\x86\x90\xE2\x86\x92|mudar;OK|editar;no fim: Guardar e aplicar",
                       "\xE2\x86\x90\xE2\x86\x92|change;OK|edit;then Save & apply"));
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
    // cabeçalho: direcção, de → para
    cv.fillRoundRect(6, y, W - 12, 30, 7, C_PANEL);
    badge(12, y + 7, p.tx ? "TX" : "RX", p.tx ? C_GOLD : C_BLUE, 28, 16);
    int x = 46;
    x += nodeBadge(x, y + 7, p.from, 0, 16) + 4;
    txt(x, y + 15, "\xE2\x86\x92", C_FAINT, F_BODY, textdatum_t::middle_left);
    x += txtW("\xE2\x86\x92", F_BODY) + 4;
    if (p.to == mesh::BROADCAST) badge(x, y + 7, L("todos", "all"), C_LINE, 0, 16, C_TEXT);
    else nodeBadge(x, y + 7, p.to, 0, 16);
    const char* port = p.port == 0xFFFF ? L("cifrado", "encrypted") : mesh::portName(p.port);
    txt(W - 14, y + 15, port, p.port == 0xFFFF ? C_FAINT : C_ACCENT, F_BOLD, textdatum_t::middle_right);
    y += 36;
    cv.fillRoundRect(6, y, W - 12, 6 * 21 + 2, 7, C_PANEL);
    char a[12], b[12];
    mesh::nodeIdString(p.from, a);
    if (p.to == mesh::BROADCAST) snprintf(b, sizeof(b), "^all");
    else mesh::nodeIdString(p.to, b);
    snprintf(buf, sizeof(buf), "%s \xE2\x86\x92 %s", a, b);
    kvRow(6, y + 1, W - 12, L("De / para", "From / to"), buf);
    snprintf(buf, sizeof(buf), "%08x \xC2\xB7 %u bytes", unsigned(p.id), p.len);
    kvRow(6, y + 22, W - 12, "ID", buf);
    snprintf(buf, sizeof(buf), "%u / %u \xC2\xB7 %s %d \xC2\xB7 relay %02x", p.hopLimit, p.hopStart, L("saltos", "hops"), p.hops, p.relayNode);
    kvRow(6, y + 43, W - 12, "Hop limit / start", buf);
    if (!p.tx) snprintf(buf, sizeof(buf), "%.2f dB \xC2\xB7 %d dBm \xC2\xB7 %s %d", p.snr, p.rssi, L("canal", "ch"), p.channel);
    else snprintf(buf, sizeof(buf), "%s %d", L("canal", "channel"), p.channel);
    kvRow(6, y + 64, W - 12, p.tx ? L("Canal", "Channel") : "SNR / RSSI", buf, p.tx ? C_TEXT : snrColor(p.snr));
    snprintf(buf, sizeof(buf), "ack %d \xC2\xB7 mqtt %d \xC2\xB7 dup %d", p.wantAck, p.viaMqtt, p.duplicate);
    kvRow(6, y + 85, W - 12, "Flags", buf);
    fit(p.summary[0] ? p.summary : "-", W - 120, f, sizeof(f), F_BODY);
    kvRow(6, y + 106, W - 12, L("Conte\xC3\xBA" "do", "Content"), f, C_CYAN, false);
    drawHint(L("\xE2\x86\x91\xE2\x86\x93|outro pacote;Del|voltar", "\xE2\x86\x91\xE2\x86\x93|other packet;Del|back"));
    return;
  }
  const int RH = 17, y0 = TOP + 2;
  const int visible = (BOTTOM - y0) / RH;
  int top = 0;
  keepVisible(snifSel, top, visible);
  for (int i = 0; i < visible && top + i < int(n); i++) {
    const PacketLog& p = m.log(top + i);
    const int y = y0 + i * RH;
    if (top + i == snifSel) cv.fillRoundRect(3, y, W - 9, RH, 5, C_PANEL2);
    else if (i % 2) cv.fillRect(3, y, W - 9, RH, C_PANEL);
    char clock[16];
    fmtClock(p.epoch ? p.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    txt(8, y + 9, clock, C_FAINT, F_SMALL, textdatum_t::middle_left);
    badge(40, y + 2, p.tx ? "TX" : "RX", p.tx ? C_GOLD : C_BLUE, 22, 13, C_BG, F_SMALLB);
    const uint32_t who = p.tx ? (p.to == mesh::BROADCAST ? D.mesh->localNum() : p.to) : p.from;
    nodeBadge(66, y + 2, who, 38, 13);
    const char* port = p.port == 0xFFFF ? L("cifrado", "crypt") : mesh::portName(p.port);
    fit(port, 70, f, sizeof(f), F_SMALL);
    txt(110, y + 9, f, p.port == 0xFFFF || p.duplicate ? C_FAINT : C_TEXT, F_SMALL, textdatum_t::middle_left);
    if (!p.tx) {
      snprintf(buf, sizeof(buf), "%.1f", p.snr);
      txt(206, y + 9, buf, snrColor(p.snr), F_SMALL, textdatum_t::middle_right);
      snprintf(buf, sizeof(buf), "%d", p.hops);
      txt(218, y + 9, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
    }
    fit(p.summary, W - 232, f, sizeof(f), F_SMALL);
    txt(224, y + 9, f, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  if (!n) txt(W / 2, 100, L("\xC3\x80 escuta\xE2\x80\xA6", "Listening\xE2\x80\xA6"), C_DIM, F_BODY, textdatum_t::top_center);
  scrollbar(top, visible, int(n), y0, BOTTOM);
  drawHint(L("OK|detalhes;tamb\xC3\xA9m em /meshdeck/packets.csv", "OK|details;also in /meshdeck/packets.csv"));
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
  static int y = 92;
  if (y == 92) {
    cv.fillScreen(C_BG);
    txt(W / 2, 22, "MeshDeck", C_ACCENT, F_BIG, textdatum_t::top_center);
    txt(W / 2, 64, "T-Deck \xC2\xB7 Meshtastic standalone", C_DIM, F_BODY, textdatum_t::top_center);
    cv.drawFastHLine(W / 2 - 60, 84, 120, C_LINE);
  }
  cv.fillCircle(28, y + 7, 3, C_ACCENT);
  txt(38, y + 7, line, C_TEXT, F_BODY, textdatum_t::middle_left);
  y += 18;
  cv.pushSprite(0, 0);
}

void begin(const Deps& deps) {
  D = deps;
  loadFonts();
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
