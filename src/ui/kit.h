// kit.h — peças comuns da interface do FieldDeck (Meshtastic e MeshCore).
//
// Paleta, tipos de letra, ícones, rótulos, barras de topo e de teclas, listas
// de definições, gráficos, mapa (mosaicos do SD ou radar), bússola e balões de
// conversa. Só de cabeçalho: cada firmware tem uma única interface (ui.cpp ou
// mc/ui_mc.cpp) que o inclui uma vez, dentro do namespace ui.
#pragma once
#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <functional>

#include "ui/mpowered_logo.h"
#include "app/airledger.h"
#include "app/appinfo.h"
#include "app/geo.h"
#include "app/platform.h"
#include "app/psram.h"
#include "hw/rxpump.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/nvsroom.h"
#include "hw/power.h"
#include "hw/storage.h"
#include "hw/tilenet.h"
#include "ui/display.h"
#include "ui/gesture.h"
#include "ui/fonts/inter_10.h"
#include "ui/fonts/inter_12.h"
#include "ui/fonts/interb_10.h"
#include "ui/fonts/interb_12.h"
#include "ui/fonts/interb_16.h"
#include "ui/fonts/interb_34.h"
#include "ui/emoji_data.h"  // Twemoji 14 px (tools/mkemoji.py)

namespace ui {

// ── aparência ───────────────────────────────────────────────────────────────
// Superfícies em camadas e verde como destaque, em tema escuro ou claro.
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
// As cores são variáveis: o tema (escuro ou claro) escolhe-se nas definições
// de cada app e muda com applyTheme(). Os *_D são os fundos das etiquetas.
static uint16_t C_BG, C_PANEL, C_PANEL2, C_LINE;  // fundo; superfície; elevada (seleção); divisórias
static uint16_t C_TEXT, C_DIM, C_FAINT;
static uint16_t C_ACCENT, C_ACCENT_D;              // verde
static uint16_t C_BLUE, C_BLUE_D, C_GOLD, C_GOLD_D;
static uint16_t C_RED, C_RED_D, C_ORANGE, C_ORANGE_D, C_CYAN, C_CYAN_D, C_PURPLE, C_PURPLE_D;
static uint16_t C_SEL, C_MINE;
static bool themeLight = false;

static void applyTheme(bool light) {
  themeLight = light;
  if (!light) {  // escuro (o original)
    C_BG = rgb(13, 16, 21);
    C_PANEL = rgb(22, 27, 34);
    C_PANEL2 = rgb(30, 37, 47);
    C_LINE = rgb(41, 49, 61);
    C_TEXT = rgb(232, 235, 240);
    C_DIM = rgb(139, 149, 165);
    C_FAINT = rgb(90, 100, 116);
    C_ACCENT = rgb(103, 234, 148);
    C_ACCENT_D = rgb(31, 59, 43);
    C_BLUE = rgb(74, 163, 255);
    C_BLUE_D = rgb(27, 51, 80);
    C_GOLD = rgb(245, 197, 66);
    C_GOLD_D = rgb(58, 46, 18);
    C_RED = rgb(255, 92, 92);
    C_RED_D = rgb(64, 24, 24);
    C_ORANGE = rgb(255, 169, 77);
    C_ORANGE_D = rgb(70, 45, 20);
    C_CYAN = rgb(77, 216, 230);
    C_CYAN_D = rgb(18, 52, 58);
    C_PURPLE = rgb(180, 140, 255);
    C_PURPLE_D = rgb(45, 35, 70);
  } else {  // claro: papel, texto escuro e destaques mais carregados (contraste ao sol)
    C_BG = rgb(246, 247, 249);
    C_PANEL = rgb(231, 234, 239);
    C_PANEL2 = rgb(212, 218, 227);
    C_LINE = rgb(194, 201, 211);
    C_TEXT = rgb(20, 24, 31);
    C_DIM = rgb(78, 88, 104);
    C_FAINT = rgb(122, 132, 147);
    C_ACCENT = rgb(18, 140, 70);
    C_ACCENT_D = rgb(204, 238, 214);
    C_BLUE = rgb(22, 104, 210);
    C_BLUE_D = rgb(208, 225, 249);
    C_GOLD = rgb(170, 118, 0);
    C_GOLD_D = rgb(250, 233, 190);
    C_RED = rgb(200, 36, 36);
    C_RED_D = rgb(250, 214, 214);
    C_ORANGE = rgb(200, 98, 0);
    C_ORANGE_D = rgb(252, 225, 198);
    C_CYAN = rgb(0, 128, 145);
    C_CYAN_D = rgb(204, 237, 242);
    C_PURPLE = rgb(112, 72, 205);
    C_PURPLE_D = rgb(228, 219, 250);
  }
  // Linha escolhida: fundo mais claro que as superfícies e borda verde (selRow).
  C_SEL = light ? C_PANEL2 : rgb(36, 47, 60);
  C_MINE = C_BLUE_D;
}
// Chamado a cada volta: muda as cores se a definição mudou (true = redesenhar).
static bool useTheme(bool light) {
  static bool applied = false;
  if (applied && light == themeLight) return false;
  applied = true;
  applyTheme(light);
  return true;
}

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
// Barra de separadores em ícones no fundo do ecrã; as teclas de cada ecrã
// ficam na ajuda (ⓘ ao lado do título, ou a tecla ?).
static bool helpOpen = false;
static constexpr int TOP = 23;
static constexpr int BOTTOM = H - 28;  // área útil: TOP … BOTTOM (por baixo, a barra de separadores)
static constexpr int ROW = 16;

// Idioma da interface: cada app actualiza langEn a partir das suas definições.
static bool langEn = false;
#define L(pt, en) (langEn ? (en) : (pt))

static LGFX_TDeck tft;
static LGFX_Sprite cv(&tft);
// Destaque da linha escolhida nas listas: fundo e borda verde, bem arredondada
// (até meia altura nas linhas baixas). O conteúdo da linha deve ficar a ≥ 2 px
// da borda: as listas desenham-no por cima.
static void selRow(int x, int y, int w, int h, int r) {
  const int half = h / 2 < 10 ? h / 2 : 10;
  const int rr = r > half ? r : half;
  cv.fillRoundRect(x, y, w, h, rr, C_SEL);
  cv.drawRoundRect(x, y, w, h, rr, C_ACCENT);
}

// Listas em cartões, duas colunas (Nós, Contactos).
static constexpr int cardCols = 2;
struct CardGeo {
  int cols, rows, cw, ch, gap, y0;
  int x(int i) const { return 5 + (i % cols) * (cw + gap); }
  int y(int i) const { return y0 + (i / cols) * (ch + gap); }
  int yEnd() const { return y0 + rows * ch + (rows - 1) * gap; }  // fim da página
};
static CardGeo cardGeo(int y0, int bottom) {
  CardGeo g;
  g.cols = cardCols;
  g.gap = 5;
  g.y0 = y0 + 1;
  const int avail = bottom - g.y0 - 3;
  g.rows = avail / 50 < 1 ? 1 : avail / 50;
  g.ch = (avail - g.gap * (g.rows - 1)) / g.rows;
  g.cw = (W - 10 - 4 - g.gap * (g.cols - 1)) / g.cols;  // 4: barra de deslocamento
  return g;
}
static void cardBox(int x, int y, int w, int h, bool sel) {
  if (sel) {
    selRow(x, y, w, h, 8);
  } else {
    cv.fillRoundRect(x, y, w, h, 10, C_PANEL);
    cv.drawRoundRect(x, y, w, h, 10, C_LINE);
  }
}
// ── estado comum ────────────────────────────────────────────────────────────
static char toastText[160] = "";  // até 3 linhas
static uint32_t toastUntil = 0;
static int16_t toastBox[4] = {};  // onde ficou o aviso (x, y, l, a): um toque lá fecha-o

// Verificação dos textos (só nos simuladores, com -DUI_LAYOUT_CHECK): um texto
// cortado ou fora da caixa fica escrito na saída e conta como falha.
#ifdef UI_LAYOUT_CHECK
static int layoutIssues = 0;
static void layoutIssue(const char* what, const char* text) {
  printf("LAYOUT %s: %s\n", what, text);
  layoutIssues++;
}
#else
static inline void layoutIssue(const char*, const char*) {}
#endif
static constexpr int FIELD_VALUE_LEN = 190;
static bool editing = false;
static char editBuf[FIELD_VALUE_LEN] = "";
// Valores numéricos e listas: ←→ só mudam o valor depois de OK (e até OK
// outra vez), para um toque no trackball não mudar nada sem querer.
static bool adjusting = false;
static bool touchAdjust = false;  // o evento vem de um gesto de ajuste no ecrã

// ── zonas tocáveis ──────────────────────────────────────────────────────────
// Cada ecrã regista, enquanto desenha, onde estão as coisas em que se pode
// tocar; o toque procura a última zona registada debaixo do dedo.
enum HitKind : uint8_t { HK_ROW, HK_TAB, HK_KEY, HK_BACK, HK_GRID, HK_PIN, HK_HELP };
enum : uint8_t { HF_DIRECT = 1, HF_ADJ = 2, HF_CYCLE = 4 };  // abrir logo; ←→ a arrastar; toque = →
struct Hit {
  int16_t x, y, w, h;
  uint8_t kind, flags;
  int16_t value;  // linha, separador, pino; HK_KEY: tecla, ou 0x100 + InputKind
  int* sel;       // HK_ROW: a selecção da lista
};
static Hit hits[72];
static int nHits = 0;
static int topTab = 0, topTabs = 1;  // para os deslizes entre separadores
static char hintText[400];  // teclas do ecrã (vão para a ajuda ⓘ)
static bool touchUi = false;  // há ecrã tátil: desenhar os botões do mapa
static bool tabGrid = false;  // grelha dos separadores aberta

// Linhas de uma lista a rolar: as zonas tocáveis ficam cortadas à parte visível.
static int hitClipY0 = 0, hitClipY1 = 0;  // 0, 0 = sem corte
static int nScrollAreas = 0;
static bool uiAnim = false;  // há uma animação a correr: desenhar a ~30 fps
static void hitReset() {
  nHits = 0;
  hintText[0] = 0;
  hitClipY0 = hitClipY1 = 0;
  nScrollAreas = 0;
  uiAnim = false;
}
static void hitAdd(int x, int y, int w, int h, uint8_t kind, int value = 0, int* sel = nullptr, uint8_t flags = 0) {
  if (hitClipY1 > hitClipY0) {
    const int y1 = y + h < hitClipY1 ? y + h : hitClipY1;
    if (y < hitClipY0) y = hitClipY0;
    if (y1 <= y) return;  // fora da parte visível
    h = y1 - y;
  }
  if (nHits < int(sizeof(hits) / sizeof(hits[0])))
    hits[nHits++] = Hit{int16_t(x), int16_t(y), int16_t(w), int16_t(h), kind, flags, int16_t(value), sel};
}
static const Hit* hitAt(int x, int y, int slop = 3) {
  for (int i = nHits; i-- > 0;) {
    const Hit& h = hits[i];
    if (x >= h.x - slop && x < h.x + h.w + slop && y >= h.y - slop && y < h.y + h.h + slop) return &h;
  }
  return nullptr;
}

// ── rolagem suave das listas ────────────────────────────────────────────────
// Cada lista tem a sua posição em píxeis. Com o trackball a escolha anda e a
// lista desliza até ela; com o dedo a lista segue o dedo (e continua com
// inércia ao largar) sem escolher nada: fica "solta" até um toque numa linha
// ou até mexer no trackball, que escolhe a primeira linha à vista.
struct Scroll {
  int* key = nullptr;   // a selecção da lista (identifica-a)
  float pos = 0;        // px rolados (topo da lista)
  float vel = 0;        // px/s, inércia depois de largar o dedo
  bool free = false;    // rolada com o dedo: nada escolhido
  bool held = false;    // o dedo está na lista
  bool rest = true;     // parada no último desenho
  uint32_t ms = 0;      // último desenho
  float target = -1;    // alturas variáveis: onde a lista quer ficar
};
static Scroll scrolls[24];
static Scroll& scrollOf(int* sel) {
  for (Scroll& s : scrolls)
    if (s.key == sel) return s;
  for (Scroll& s : scrolls)
    if (!s.key) { s.key = sel; return s; }
  static Scroll spare;  // não deve acontecer: mais listas do que lugares
  spare = Scroll();
  return spare;
}
// Listas desenhadas no último ecrã (para o toque e para o trackball).
struct ScrollArea {
  Scroll* s;
  int* sel;
  int* top;
  int16_t y0, y1, pitch, cols, count, maxPos;
  bool (*skip)(void* aux, int idx);  // opcional: linhas que não se escolhem (títulos)
  void* aux;
  int (*indexAt)(int px);  // alturas variáveis (pitch 0): a linha nessa posição
  bool chat;               // conversa: rolada a contar de baixo, e sempre com o dedo
};
static bool chatTyping = false;  // há texto na caixa de escrita
static ScrollArea scrollAreas[3];

struct ScrollRows {
  Scroll* s;
  int* sel;
  int first, last;  // índices a desenhar: [first, last)
  int cols, pitch, y0, y1, off, count, maxPos;
  int y(int idx) const { return y0 + (idx / cols) * pitch - off; }
  bool selected(int idx) const { return !s->free && idx == *sel; }
};

static constexpr float SCROLL_EASE_MS = 45;    // trackball: chega à linha em ~150 ms
static constexpr float SCROLL_FLING_MS = 325;  // inércia do dedo (como num telemóvel)

// Tempo desde o último desenho da lista (depois de parada conta um quadro: não salta).
static float scrollDt(Scroll& s) {
  const uint32_t now = millis();
  float dt = s.rest ? 33.0f : float(now - s.ms);
  if (dt > 250) dt = 250;
  if (dt < 0) dt = 0;
  s.ms = now;
  return dt;
}
// Solta: inércia depois de largar o dedo, travada nas pontas.
static void scrollFling(Scroll& s, float dt, int maxPos) {
  if (!s.held && s.vel != 0) {
    const float k = expf(-dt / SCROLL_FLING_MS);
    s.pos += s.vel * (SCROLL_FLING_MS / 1000.0f) * (1 - k);
    s.vel *= k;
    if (fabsf(s.vel) < 25) s.vel = 0;
  }
  if (s.pos < 0) { s.pos = 0; s.vel = 0; }
  if (s.pos > maxPos) { s.pos = float(maxPos); s.vel = 0; }
  s.rest = s.vel == 0;  // com o dedo na lista, cada movimento já pede um quadro
}
// Com escolha: desliza até `target`.
static void scrollEase(Scroll& s, float dt, float target, int maxPos) {
  if (target > maxPos) target = float(maxPos);
  if (target < 0) target = 0;
  const float d = target - s.pos;
  if (fabsf(d) < 0.6f) s.pos = target;
  else s.pos += d * (1 - expf(-dt / SCROLL_EASE_MS));
  s.vel = 0;
  s.held = false;
  s.rest = s.pos == target;
}
static void scrollArea(Scroll& s, int& sel, int* top, int y0, int y1, int pitch, int cols, int count, int maxPos,
                       int (*indexAt)(int)) {
  if (nScrollAreas < int(sizeof(scrollAreas) / sizeof(scrollAreas[0])))
    scrollAreas[nScrollAreas++] = ScrollArea{&s, &sel, top, int16_t(y0), int16_t(y1), int16_t(pitch), int16_t(cols),
                                             int16_t(count), int16_t(maxPos), nullptr, nullptr, indexAt, false};
  cv.setClipRect(0, y0, W, y1 - y0);
  hitClipY0 = y0;
  hitClipY1 = y1;
}

// Começa a desenhar uma lista com `count` itens em `cols` colunas, uma linha a
// cada `pitch` px, na faixa y0 … y1. `top` é o primeiro item da linha de cima
// (mantido como antes, para quem o usa). `gap` = espaço depois da última linha
// que não conta (o intervalo entre cartões).
static ScrollRows scrollBegin(int& sel, int& top, int count, int cols, int pitch, int y0, int y1, int gap = 0) {
  Scroll& s = scrollOf(&sel);
  const int viewH = y1 - y0;
  const int rows = (count + cols - 1) / cols;
  const int content = rows * pitch - gap;
  const int maxPos = content > viewH ? content - viewH : 0;
  const int fullRows = (viewH + gap) / pitch < 1 ? 1 : (viewH + gap) / pitch;
  const float dt = scrollDt(s);
  if (sel >= count) sel = count - 1;
  if (sel < 0) sel = 0;
  if (s.free) {
    scrollFling(s, dt, maxPos);
    top = int(s.pos) / pitch * cols;
  } else {
    // a escolha à vista, com a linha de cima inteira
    int tr = top / cols;
    const int r = sel / cols;
    if (r < tr) tr = r;
    if (r >= tr + fullRows) tr = r - fullRows + 1;
    if (tr < 0) tr = 0;
    top = tr * cols;
    scrollEase(s, dt, float(tr * pitch), maxPos);
  }
  if (!s.rest) uiAnim = true;
  ScrollRows r;
  r.s = &s;
  r.sel = &sel;
  r.cols = cols;
  r.pitch = pitch;
  r.y0 = y0;
  r.y1 = y1;
  r.count = count;
  r.maxPos = maxPos;
  r.off = int(lroundf(s.pos));
  r.first = (r.off / pitch) * cols;
  r.last = ((r.off + viewH + pitch - 1) / pitch + 1) * cols;
  if (r.last > count) r.last = count;
  if (r.first > count) r.first = count;
  scrollArea(s, sel, &top, y0, y1, pitch, cols, count, maxPos, nullptr);
  return r;
}

// Lista com linhas de alturas diferentes (as conversas, com títulos de secção):
// quem desenha dá a altura total, onde está a linha escolhida e como achar a
// linha numa posição. Devolve os px rolados em `off` (first/last: a lista toda).
static ScrollRows scrollBeginVar(int& sel, int count, int content, int y0, int y1, int selTop, int selBottom,
                                 int (*indexAt)(int px)) {
  static int noTop = 0;
  Scroll& s = scrollOf(&sel);
  const int viewH = y1 - y0;
  const int maxPos = content > viewH ? content - viewH : 0;
  const float dt = scrollDt(s);
  if (s.free) {
    scrollFling(s, dt, maxPos);
    s.target = s.pos;
  } else {
    // mexe o menos possível para a escolha ficar à vista
    float t = s.target < 0 ? s.pos : s.target;
    if (selBottom > t + viewH) t = float(selBottom - viewH);
    if (selTop < t) t = float(selTop);
    if (t > maxPos) t = float(maxPos);
    if (t < 0) t = 0;
    s.target = t;
    scrollEase(s, dt, t, maxPos);
  }
  if (!s.rest) uiAnim = true;
  ScrollRows r;
  r.s = &s;
  r.sel = &sel;
  r.cols = 1;
  r.pitch = 1;
  r.y0 = y0;
  r.y1 = y1;
  r.count = count;
  r.maxPos = maxPos;
  r.off = int(lroundf(s.pos));
  r.first = 0;
  r.last = count;
  scrollArea(s, sel, &noTop, y0, y1, 0, 1, count, maxPos, indexAt);
  return r;
}

// Lista solta → escolhe a linha mais perto do topo à vista (fica inteira).
// keepView: a lista fica onde está (só acerta se a linha estiver cortada).
static void scrollPin(const ScrollArea& a, int idx, bool keepView = false) {
  if (a.skip) {  // à frente, a primeira linha que se escolhe; senão, para trás
    int j = idx;
    while (j < a.count && a.skip(a.aux, j)) j++;
    if (j >= a.count)
      for (j = idx; j > 0 && a.skip(a.aux, j); j--) {}
    idx = j;
  }
  if (idx >= a.count) idx = a.count - 1;
  if (idx < 0) idx = 0;
  *a.sel = idx;
  if (a.pitch > 0) *a.top = (keepView ? int(a.s->pos) / a.pitch : idx / a.cols) * a.cols;
  else a.s->target = a.s->pos;  // alturas variáveis: fica onde está e acerta o mínimo
  a.s->free = false;
  a.s->held = false;
  a.s->vel = 0;
}
static int scrollFirstVisible(const ScrollArea& a) {
  if (a.indexAt) return a.indexAt(int(lroundf(a.s->pos)));
  return int(lroundf(a.s->pos / a.pitch)) * a.cols;
}
// Trackball ou teclas com uma lista solta: a escolha volta, na primeira linha à
// vista. ↑↓ e OK só a mostram (true = consumido); ←→ mudam de separador.
static bool scrollWake(const InputEvent& ev) {
  if (ev.kind == IN_LEFT || ev.kind == IN_RIGHT || ev.kind == IN_LOCK) return false;
  for (int i = 0; i < nScrollAreas; i++) {
    const ScrollArea& a = scrollAreas[i];
    if (!a.s->free) continue;
    // numa conversa escreve-se e envia-se sem sair de onde se está a ler
    if (a.chat && (ev.kind == IN_KEY || (ev.kind == IN_CLICK && chatTyping))) return false;
    scrollPin(a, scrollFirstVisible(a));
    return ev.kind == IN_UP || ev.kind == IN_DOWN || ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  }
  return false;
}
static const ScrollArea* scrollAreaAt(int y) {
  for (int i = nScrollAreas; i-- > 0;)
    if (y >= scrollAreas[i].y0 && y < scrollAreas[i].y1) return &scrollAreas[i];
  return nullptr;
}
static const ScrollArea* scrollAreaOf(const int* sel) {
  for (int i = 0; i < nScrollAreas; i++)
    if (scrollAreas[i].sel == sel) return &scrollAreas[i];
  return nullptr;
}

// Fim da lista: tira o corte e desenha a barra de deslocamento.
static void scrollEnd(const ScrollRows& r) {
  cv.clearClipRect();
  hitClipY0 = hitClipY1 = 0;
  const Scroll& s = *r.s;
  if (r.maxPos > 0) {
    const int viewH = r.y1 - r.y0;
    const int h = viewH - 4;
    int bh = int(long(h) * viewH / (viewH + r.maxPos));
    if (bh < 10) bh = 10;
    const int by = r.y0 + 2 + int(long(h - bh) * r.off / r.maxPos);
    cv.fillRoundRect(W - 4, by, 3, bh, 1, s.free || s.vel != 0 ? C_DIM : C_FAINT);
  }
}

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

// Cores do SNR como no MeshDeckWeb: medem a margem até ao SNR mínimo que o
// LoRa ainda descodifica, que depende do spreading factor (datasheets Semtech:
// −7,5 dB em SF7 e menos 2,5 dB por SF acima). −8 dB é confortável em LongFast
// (SF11) e quase inaudível em SF7. Verde ≥ limite+10, laranja ≥ limite+5.
static float snrFloorDb = -17.5f;  // LongFast por omissão
static void setSnrSpreadingFactor(int sf) {
  if (sf < 7 || sf > 12) sf = 11;
  snrFloorDb = -7.5f - 2.5f * (sf - 7);
}
static float snrGoodDb() { return snrFloorDb + 10; }
static float snrFairDb() { return snrFloorDb + 5; }
static uint16_t snrColor(float snr) {
  if (snr >= snrGoodDb()) return C_ACCENT;
  if (snr >= snrFairDb()) return C_ORANGE;
  return C_RED;
}

// Restantes cores por valor, com os limites do MeshDeckWeb (verde/laranja/vermelho).
static uint16_t rssiColor(float dbm) { return dbm > -100 ? C_ACCENT : dbm > -115 ? C_ORANGE : C_RED; }
static uint16_t chutilColor(float pct) { return pct < 25 ? C_ACCENT : pct < 50 ? C_ORANGE : C_RED; }
// Duty cycle TX da última hora: laranja a 70 % do limite, vermelho no limite.
static uint16_t dutyColor(float pct, float limit) {
  if (limit >= 100) return C_ACCENT;
  return pct >= limit ? C_RED : pct >= limit * 0.7f ? C_ORANGE : C_ACCENT;
}
// Bateria em %; acima de 100 = alimentado por USB.
static uint16_t battColor(int pct) { return pct > 100 ? C_BLUE : pct > 60 ? C_ACCENT : pct > 20 ? C_ORANGE : C_RED; }
static uint16_t battVoltColor(float v) { return v >= 3.7f ? C_ACCENT : v >= 3.5f ? C_ORANGE : C_RED; }
// Taxa de entrega (ACK) em %.
static uint16_t rateColor(float pct) { return pct >= 90 ? C_ACCENT : pct >= 70 ? C_ORANGE : C_RED; }
// Percentagem "má" (hop limit esgotado, duplicados…): verde abaixo de warn.
static uint16_t badPctColor(float pct, float warn, float crit) { return pct < warn ? C_ACCENT : pct < crit ? C_ORANGE : C_RED; }
// Ruído de fundo (dBm): acima de −105 já incomoda, acima de −95 é alto.
static uint16_t noiseColor(int dbm) { return dbm < -105 ? C_ACCENT : dbm < -95 ? C_ORANGE : C_RED; }
// A pior de duas cores (vermelho > laranja > verde), para um KPI com duas medidas.
static uint16_t worseColor(uint16_t a, uint16_t b) {
  auto rank = [](uint16_t c) { return c == C_RED ? 2 : c == C_ORANGE ? 1 : 0; };
  return rank(b) > rank(a) ? b : a;
}

// ── emoji ──────────────────────────────────────────────────────────────────
// O Inter não tem emoji: desenham-se a partir das imagens do Twemoji guardadas
// no firmware (emoji_data.h). Tons de pele, selectores de variação e o resto
// das sequências com ZWJ não se desenham (fica o emoji de base).

static int utf8Next(const char* s, uint32_t& cp) {
  const uint8_t* p = (const uint8_t*)s;
  int n;
  if (*p < 0x80) { cp = *p; return 1; }
  if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; n = 2; }
  else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; n = 3; }
  else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; n = 4; }
  else { cp = '?'; return 1; }
  for (int i = 1; i < n; i++) {
    if ((p[i] & 0xC0) != 0x80) { cp = '?'; return i; }
    cp = (cp << 6) | (p[i] & 0x3F);
  }
  return n;
}

static int emojiIndex(uint32_t key) {
  int lo = 0, hi = EMOJI_COUNT - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    if (EMOJI_KEYS[mid] == key) return mid;
    if (EMOJI_KEYS[mid] < key) lo = mid + 1;
    else hi = mid - 1;
  }
  return -1;
}

// Símbolos abaixo de U+1F000 que já são emoji sem o FE0F (Emoji_Presentation).
static bool bmpEmojiDefault(uint32_t c) {
  static const uint16_t R[][2] = {{0x231A, 0x231B}, {0x23E9, 0x23EC}, {0x23F0, 0x23F0}, {0x23F3, 0x23F3},
                                  {0x25FD, 0x25FE}, {0x2614, 0x2615}, {0x2648, 0x2653}, {0x267F, 0x267F},
                                  {0x2693, 0x2693}, {0x26A1, 0x26A1}, {0x26AA, 0x26AB}, {0x26BD, 0x26BE},
                                  {0x26C4, 0x26C5}, {0x26CE, 0x26CE}, {0x26D4, 0x26D4}, {0x26EA, 0x26EA},
                                  {0x26F2, 0x26F3}, {0x26F5, 0x26F5}, {0x26FA, 0x26FA}, {0x26FD, 0x26FD},
                                  {0x2705, 0x2705}, {0x270A, 0x270B}, {0x2728, 0x2728}, {0x274C, 0x274C},
                                  {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797},
                                  {0x27B0, 0x27B0}, {0x27BF, 0x27BF}, {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50},
                                  {0x2B55, 0x2B55}};
  for (auto& r : R)
    if (c >= r[0] && c <= r[1]) return true;
  return false;
}

static bool emojiTail(uint32_t c) {  // não se desenham: variação, tons de pele, etiquetas
  return c == 0xFE0F || c == 0xFE0E || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0020 && c <= 0xE007F);
}

// Há um emoji em s? Devolve os bytes que ocupa (com o que vem agarrado) e o
// índice da imagem em idx (-1 = invisível: só se salta). 0 = texto normal.
static int emojiAt(const char* s, int& idx) {
  idx = -1;
  uint32_t c1, c2 = 0;
  const int n1 = utf8Next(s, c1);
  int n = n1;
  if (c1 < 0x80) {  // tecla: 1 + [FE0F] + U+20E3
    if (!((c1 >= '0' && c1 <= '9') || c1 == '#' || c1 == '*')) return 0;
    int m = n1, n2 = utf8Next(s + m, c2);
    if (c2 == 0xFE0F) { m += n2; n2 = utf8Next(s + m, c2); }
    if (c2 != 0x20E3) return 0;
    idx = emojiIndex(0x40000000 | c1);
    return idx >= 0 ? m + n2 : 0;
  }
  if (c1 < 0x2000) return 0;
  if (c1 == 0x200D || emojiTail(c1)) return n1;  // pedaço solto de uma sequência
  if (c1 >= 0x1F1E6 && c1 <= 0x1F1FF) {          // bandeira: dois indicadores regionais
    const int n2 = utf8Next(s + n1, c2);
    if (c2 >= 0x1F1E6 && c2 <= 0x1F1FF) {
      idx = emojiIndex(0x80000000 | (c1 - 0x1F1E6) << 8 | (c2 - 0x1F1E6));
      return n1 + n2;
    }
    return n1;
  }
  uint32_t next = 0;
  utf8Next(s + n1, next);
  if (c1 < 0x1F000 && next != 0xFE0F && !bmpEmojiDefault(c1)) return 0;  // símbolo de texto (↔, ★…)
  idx = emojiIndex(c1);
  if (idx < 0 && c1 < 0x1F000) return 0;
  for (;;) {  // o que vem agarrado: variação, tom de pele, ZWJ + outro emoji
    uint32_t c;
    const int k = utf8Next(s + n, c);
    if (!s[n]) break;
    if (emojiTail(c)) { n += k; continue; }
    if (c == 0x200D) {
      n += k;
      if (s[n]) n += utf8Next(s + n, c);
      continue;
    }
    break;
  }
  return n;
}

// Tira o que não se consegue mostrar (sequências sem imagem, \r) e espaços duplos.
static void displayText(const char* in, char* out, size_t cap) {
  size_t o = 0;
  const char* p = in;
  while (*p && o + 1 < cap) {
    int idx;
    const int e = emojiAt(p, idx);
    if (e) {
      if (idx >= 0 && o + e < cap) {
        memcpy(out + o, p, e);
        o += e;
      }
      p += e;
      continue;
    }
    uint32_t cp;
    const int n = utf8Next(p, cp);
    if (cp == '\r') { p += n; continue; }
    if (cp == ' ' || cp == '\n' || cp == '\t') {
      if (o && out[o - 1] != ' ') out[o++] = ' ';
    } else if (o + n < cap) {
      memcpy(out + o, p, n);
      o += n;
    }
    p += n;
  }
  out[o] = 0;
  size_t lead = 0;
  while (out[lead] == ' ') lead++;
  if (lead) memmove(out, out + lead, strlen(out + lead) + 1);
}

static bool mayHaveEmoji(const char* s) {
  for (const uint8_t* p = (const uint8_t*)s; *p; p++)
    if (*p >= 0xE2) return true;  // U+2000 em diante (e as teclas 1️⃣, que trazem U+20E3)
  return false;
}

// Tamanho do emoji para a letra atual: acompanha a altura do texto, para não
// sair da linha (no texto pequeno das listas fica mais pequeno do que a imagem).
static int emojiPx() {
  const int fh = cv.fontHeight();
  if (fh >= 28) return EMOJI_SIZE * 2;
  if (fh >= 16) return EMOJI_SIZE;
  return fh >= 13 ? 12 : 11;
}

// Desenha a imagem idx com T × T px e o canto em (x, y), misturada com o que
// está por baixo. Para outros tamanhos que não 14 ou 28, cada píxel é a média
// de 3 × 3 amostras (com o alfa a pesar a cor), para o desenho não ficar serrilhado.
static void drawEmoji(int idx, int x, int y, int T) {
  uint16_t* buf = static_cast<uint16_t*>(cv.getBuffer());
  if (!buf) return;
  int32_t clx, cly, clw, clh;
  cv.getClipRect(&clx, &cly, &clw, &clh);
  const int S = EMOJI_SIZE, BW = cv.width();
  const uint16_t* rgb = EMOJI_RGB + size_t(idx) * S * S;
  const uint8_t* al = EMOJI_ALPHA + size_t(idx) * (S * S / 2);
  auto alphaAt = [&](int k) { return (al[k >> 1] >> ((k & 1) * 4)) & 15; };
  const bool exact = T % S == 0;
  const int sc = exact ? T / S : 1;
  for (int j = 0; j < T; j++)
    for (int i = 0; i < T; i++) {
      const int px = x + i, py = y + j;
      if (px < clx || py < cly || px >= clx + clw || py >= cly + clh) continue;
      int a, cr, cg, cb;
      if (exact) {
        const int k = (j / sc) * S + i / sc;
        a = alphaAt(k);
        if (!a) continue;
        const uint16_t c = rgb[k];
        cr = c >> 11; cg = (c >> 5) & 63; cb = c & 31;
      } else {
        int sa = 0, sr = 0, sg = 0, sb = 0;
        for (int v = 0; v < 3; v++)
          for (int u = 0; u < 3; u++) {
            const int sx = ((i * 3 + u) * 2 + 1) * S / (T * 6), sy = ((j * 3 + v) * 2 + 1) * S / (T * 6);
            const int k = sy * S + sx, ak = alphaAt(k);
            if (!ak) continue;
            const uint16_t c = rgb[k];
            sa += ak; sr += (c >> 11) * ak; sg += ((c >> 5) & 63) * ak; sb += (c & 31) * ak;
          }
        if (!sa) continue;
        cr = sr / sa; cg = sg / sa; cb = sb / sa;
        a = (sa + 4) / 9;
        if (!a) continue;
      }
      uint16_t& d = buf[py * BW + px];
      if (a == 15) { const uint16_t m = uint16_t(cr << 11 | cg << 5 | cb); d = uint16_t((m >> 8) | (m << 8)); continue; }
      const uint16_t b = uint16_t((d >> 8) | (d << 8));
      const int r = ((cr * a) + ((b >> 11) * (15 - a))) / 15;
      const int g = ((cg * a) + (((b >> 5) & 63) * (15 - a))) / 15;
      const int bl = ((cb * a) + ((b & 31) * (15 - a))) / 15;
      const uint16_t m = uint16_t(r << 11 | g << 5 | bl);
      d = uint16_t((m >> 8) | (m << 8));
    }
}

// Imagem RGB565 com alfa de 4 bits (como os emoji), misturada no ecrã com uma
// opacidade extra 0–256 (para aparecer aos poucos).
static void drawImageA(const uint16_t* rgb, const uint8_t* al, int w, int h, int x, int y, int fade = 256) {
  uint16_t* buf = static_cast<uint16_t*>(cv.getBuffer());
  if (!buf || fade <= 0) return;
  if (fade > 256) fade = 256;
  int32_t clx, cly, clw, clh;
  cv.getClipRect(&clx, &cly, &clw, &clh);
  const int BW = cv.width();
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) {
      const int px = x + i, py = y + j;
      if (px < clx || py < cly || px >= clx + clw || py >= cly + clh) continue;
      const int k = j * w + i;
      const int a = ((al[k >> 1] >> ((k & 1) * 4)) & 15) * fade / 16;  // 0–240
      if (!a) continue;
      const uint16_t c = rgb[k];
      uint16_t& d = buf[py * BW + px];
      const uint16_t b = uint16_t((d >> 8) | (d << 8));
      const int r = (((c >> 11) * a) + ((b >> 11) * (240 - a))) / 240;
      const int g = ((((c >> 5) & 63) * a) + (((b >> 5) & 63) * (240 - a))) / 240;
      const int bl = (((c & 31) * a) + ((b & 31) * (240 - a))) / 240;
      const uint16_t m = uint16_t(r << 11 | g << 5 | bl);
      d = uint16_t((m >> 8) | (m << 8));
    }
}

// Logótipo "M-Powered" oficial: mostra que a app funciona na rede M-Powered,
// sem usar o nome nem o logótipo principal (que pedem autorização).
static void drawMPowered(int x, int y, bool big, int fade = 256) {
  if (big) drawImageA(MPWR_BIG_RGB, MPWR_BIG_ALPHA, MPWR_BIG_W, MPWR_BIG_H, x, y, fade);
  else drawImageA(MPWR_SMALL_RGB, MPWR_SMALL_ALPHA, MPWR_SMALL_W, MPWR_SMALL_H, x, y, fade);
}

// Percorre s em pedaços de texto e emoji: run(texto) / emo(idx). Fonte já escolhida.
template <class TextFn, class EmoFn>
static void emojiRuns(const char* s, TextFn run, EmoFn emo) {
  char part[160];
  size_t n = 0;
  while (*s) {
    int idx;
    const int e = emojiAt(s, idx);
    if (e) {
      if (n) { part[n] = 0; run(part); n = 0; }
      if (idx >= 0) emo(idx);
      s += e;
      continue;
    }
    uint32_t cp;
    const int k = utf8Next(s, cp);
    if (n + k >= sizeof(part) - 1) { part[n] = 0; run(part); n = 0; }
    memcpy(part + n, s, k);
    n += k;
    s += k;
  }
  if (n) { part[n] = 0; run(part); }
}

static int richWidth(const char* s) {
  const int adv = emojiPx() + 2;
  int w = 0;
  emojiRuns(s, [&](const char* t) { w += cv.textWidth(t); }, [&](int) { w += adv; });
  return w;
}

static void txt(int x, int y, const char* s, uint16_t color, const lgfx::IFont* f = F_BODY,
                textdatum_t datum = textdatum_t::top_left) {
  cv.setFont(f);
  cv.setTextColor(color);
  if (!mayHaveEmoji(s)) {
    cv.setTextDatum(datum);
    cv.drawString(s, x, y);
    return;
  }
  // com emoji: desenha-se pedaço a pedaço, alinhado como um texto só
  const int w = richWidth(s), fh = cv.fontHeight(), ep = emojiPx();
  const int hz = datum & 3, vt = datum & ~3;
  int cx = hz == 1 ? x - w / 2 : hz == 2 ? x - w : x;
  int top = vt == 0 ? y : vt == 4 ? y - fh / 2 : vt == 8 ? y - fh : y - fh * 4 / 5;
  const int ey = top + (fh - ep + 1) / 2;
  cv.setTextDatum(textdatum_t(vt));
  emojiRuns(
      s,
      [&](const char* t) {
        cv.drawString(t, cx, y);
        cx += cv.textWidth(t);
      },
      [&](int idx) {
        drawEmoji(idx, cx + 1, ey, ep);
        cx += ep + 2;
      });
}

static int txtW(const char* s, const lgfx::IFont* f = F_BODY) {
  cv.setFont(f);
  return mayHaveEmoji(s) ? richWidth(s) : cv.textWidth(s);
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
      if ((mayHaveEmoji(line) ? richWidth(line) : cv.textWidth(line)) > maxW) { line[len] = 0; break; }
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
  uint16_t c = battColor(usb ? 101 : pct);
  cv.drawRoundRect(x, y, 19, 10, 2, C_DIM);
  cv.fillRect(x + 19, y + 3, 2, 4, C_DIM);
  int w = usb ? 15 : 15 * (pct < 0 ? 0 : pct) / 100;
  if (w > 0) cv.fillRoundRect(x + 2, y + 2, w, 6, 1, c);
}
static void icSignal(int x, int y, float snr, bool mqtt = false) {  // 15×9
  // 4 barras: excelente (limite+15), boa, razoável, ainda descodificável.
  int lvl = snr >= snrFloorDb + 15 ? 4 : snr >= snrGoodDb() ? 3 : snr >= snrFairDb() ? 2 : snr >= snrFloorDb ? 1 : 0;
  uint16_t on = mqtt ? C_PURPLE : snrColor(snr);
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
static void icBluetooth(int x, int y, uint16_t c) {  // 7×11, a runa do Bluetooth
  cv.drawFastVLine(x + 3, y, 11, c);
  cv.drawLine(x + 3, y, x + 6, y + 3, c);
  cv.drawLine(x + 6, y + 3, x, y + 8, c);
  cv.drawLine(x + 3, y + 10, x + 6, y + 7, c);
  cv.drawLine(x + 6, y + 7, x, y + 2, c);
}
static void icBellOff(int x, int y, uint16_t c) {  // 10×11, sino riscado (sem som)
  cv.fillRoundRect(x + 2, y + 1, 6, 7, 3, c);
  cv.drawFastHLine(x + 1, y + 7, 8, c);
  cv.fillRect(x + 4, y + 9, 2, 2, c);
  cv.drawLine(x, y, x + 9, y + 10, C_BG);
  cv.drawLine(x, y + 1, x + 9, y + 11, c);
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

// Teclas do ecrã: "Tecla|o que faz;Tecla|o que faz;texto solto". Não se
// desenham: vão para a ajuda (ⓘ no título).
static void drawHint(const char* s) {
  if (snprintf(hintText, sizeof(hintText), "%s", s) >= int(sizeof(hintText))) layoutIssue("ajuda cortada", s);
}

// ── ícones dos separadores (16×16, centro em cx, cy) ─────────────────────────
enum TabIcon : uint8_t { TI_PEOPLE, TI_CHAT, TI_HASH, TI_MAP, TI_COMPASS, TI_TOWER, TI_CHART, TI_SNIFF, TI_WAVE,
                         TI_GEAR, TI_ROUTE, TI_ROBOT, TI_SAT, TI_SUN, TI_BOOK, TI_GLOBE, TI_TOOLS, TI_TARGET,
                         TI_PULSE, TI_LIST, TI_MIC };
static uint16_t mix565(uint16_t a, uint16_t b, int t256) {  // a→b, t em 0…256
  int r = ((a >> 11) * (256 - t256) + (b >> 11) * t256) >> 8;
  int g = (((a >> 5) & 63) * (256 - t256) + ((b >> 5) & 63) * t256) >> 8;
  int bl = ((a & 31) * (256 - t256) + (b & 31) * t256) >> 8;
  return uint16_t((r << 11) | (g << 5) | bl);
}
static void wl(float x0, float y0, float x1, float y1, float r, uint16_t c) { cv.drawWideLine(x0, y0, x1, y1, r, c); }
// Ícones em dois tons: c (traço) e m (enchimento, c a meio caminho do fundo).
static void tabIcon(uint8_t ic, int cx, int cy, uint16_t c, uint16_t bg) {
  const uint16_t m = mix565(c, bg, 150);
  switch (ic) {
    case TI_PEOPLE:  // duas pessoas, a de trás em meio tom
      cv.fillCircle(cx + 4, cy - 4, 3, m);
      cv.fillArc(cx + 4, cy + 8, 7, 0, 180, 360, m);
      cv.fillCircle(cx - 2, cy - 3, 5, bg);
      cv.fillCircle(cx - 2, cy - 3, 4, c);
      cv.fillArc(cx - 2, cy + 8, 8, 0, 180, 360, bg);
      cv.fillArc(cx - 2, cy + 8, 7, 0, 180, 360, c);
      break;
    case TI_CHAT:  // balão com reticências e outro atrás
      cv.fillRoundRect(cx - 2, cy - 8, 11, 9, 3, m);
      cv.fillRoundRect(cx - 10, cy - 5, 15, 11, 4, bg);
      cv.fillRoundRect(cx - 9, cy - 4, 13, 9, 3, c);
      cv.fillTriangle(cx - 7, cy + 4, cx - 7, cy + 8, cx - 3, cy + 4, c);
      for (int i = 0; i < 3; i++) cv.fillRect(cx - 6 + i * 3, cy, 2, 2, bg);
      break;
    case TI_HASH:
      wl(cx - 1.5f, cy - 8, cx - 4.5f, cy + 8, 1.2f, c);
      wl(cx + 4.5f, cy - 8, cx + 1.5f, cy + 8, 1.2f, c);
      wl(cx - 8, cy - 3, cx + 8, cy - 3, 1.1f, c);
      wl(cx - 8, cy + 3, cx + 8, cy + 3, 1.1f, c);
      break;
    case TI_MAP: {  // mapa dobrado em três painéis
      const int xs[4] = {cx - 9, cx - 3, cx + 3, cx + 9}, tp[4] = {-6, -8, -6, -8};
      for (int i = 0; i < 3; i++) {
        const uint16_t f = i == 1 ? m : c;
        cv.fillTriangle(xs[i], cy + tp[i], xs[i + 1], cy + tp[i + 1], xs[i], cy + tp[i] + 14, f);
        cv.fillTriangle(xs[i + 1], cy + tp[i + 1], xs[i + 1], cy + tp[i + 1] + 14, xs[i], cy + tp[i] + 14, f);
      }
      break;
    }
    case TI_COMPASS:
      cv.fillCircle(cx, cy, 9, m);
      cv.fillCircle(cx, cy, 7, bg);
      cv.fillTriangle(cx, cy - 7, cx - 3, cy, cx + 3, cy, c);
      cv.fillTriangle(cx, cy + 7, cx - 3, cy, cx + 3, cy, m);
      cv.fillCircle(cx, cy, 1, bg);
      break;
    case TI_TOWER:  // mastro com ondas
      wl(cx, cy - 2, cx - 5, cy + 8, 1.0f, c);
      wl(cx, cy - 2, cx + 5, cy + 8, 1.0f, c);
      wl(cx - 3, cy + 4, cx + 3, cy + 4, 0.8f, c);
      cv.fillCircle(cx, cy - 3, 2, c);
      cv.drawArc(cx, cy - 3, 6, 5, 140, 220, c);
      cv.drawArc(cx, cy - 3, 6, 5, 320, 400, c);
      cv.drawArc(cx, cy - 3, 9, 8, 150, 210, m);
      cv.drawArc(cx, cy - 3, 9, 8, 330, 390, m);
      break;
    case TI_CHART:  // barras a subir
      cv.fillRoundRect(cx - 9, cy + 1, 5, 7, 1, m);
      cv.fillRoundRect(cx - 2, cy - 3, 5, 11, 1, m);
      cv.fillRoundRect(cx + 5, cy - 8, 5, 16, 1, c);
      break;
    case TI_SNIFF:  // lupa sobre um pacote
      cv.fillCircle(cx - 2, cy - 2, 6, c);
      cv.fillCircle(cx - 2, cy - 2, 4, m);
      cv.fillRect(cx - 4, cy - 4, 5, 1, bg);
      cv.fillRect(cx - 4, cy - 2, 3, 1, bg);
      wl(cx + 3, cy + 3, cx + 8, cy + 8, 1.7f, c);
      break;
    case TI_WAVE: {  // espectro: um pico com enchimento
      int px = cx - 9, py = cy + 6;
      for (int i = 0; i <= 18; i++) {
        float t = (i - 9) / 3.0f;
        int x = cx - 9 + i, y = cy + 6 - int(lroundf(13 * expf(-t * t) + 2 * sinf(i * 1.7f) * (i % 3 == 0)));
        cv.drawFastVLine(x, y, cy + 7 - y, m);
        if (i) wl(px, py, x, y, 0.8f, c);
        px = x;
        py = y;
      }
      break;
    }
    case TI_GEAR:
      for (int i = 0; i < 8; i++) {
        float a = i * 0.785f;
        wl(cx + 5 * cosf(a), cy + 5 * sinf(a), cx + 8 * cosf(a), cy + 8 * sinf(a), 1.7f, c);
      }
      cv.fillCircle(cx, cy, 6, c);
      cv.fillCircle(cx, cy, 3, m);
      cv.fillCircle(cx, cy, 2, bg);
      break;
    case TI_ROUTE:  // percurso tracejado entre nós
      for (int i = 0; i < 4; i++) wl(cx - 7 + i * 2, cy + 6 - i * 3, cx - 6 + i * 2, cy + 4.5f - i * 3, 0.7f, m);
      for (int i = 0; i < 4; i++) wl(cx - 1 + i * 2, cy - 5 + i * 2, cx + i * 2, cy - 4 + i * 2, 0.7f, m);
      cv.drawCircle(cx - 7, cy + 6, 2, c);
      cv.fillCircle(cx - 1, cy - 5, 2, c);
      cv.fillCircle(cx + 7, cy + 3, 3, c);
      cv.fillCircle(cx + 7, cy + 3, 1, bg);
      break;
    case TI_ROBOT:
      cv.fillRoundRect(cx - 8, cy - 4, 16, 12, 4, c);
      cv.fillRect(cx - 10, cy - 1, 2, 5, m);
      cv.fillRect(cx + 8, cy - 1, 2, 5, m);
      cv.fillCircle(cx - 3, cy + 1, 2, bg);
      cv.fillCircle(cx + 3, cy + 1, 2, bg);
      cv.drawFastHLine(cx - 2, cy + 5, 5, bg);
      cv.drawFastVLine(cx, cy - 8, 4, m);
      cv.fillCircle(cx, cy - 8, 2, c);
      break;
    case TI_SAT: {  // satélite: corpo e dois painéis com grelha, inclinado
      const float k = 0.7071f;
      auto P = [&](float u, float v, float& x, float& y) { x = cx + (u - v) * k; y = cy + (u + v) * k; };
      float x0, y0, x1, y1;
      P(-2.5f, 0, x0, y0); P(2.5f, 0, x1, y1); wl(x0, y0, x1, y1, 2.6f, c);
      for (int sd = -1; sd <= 1; sd += 2) {
        P(0, sd * 5.0f, x0, y0); P(0, sd * 11.0f, x1, y1); wl(x0, y0, x1, y1, 3.0f, c);
        P(0, sd * 8.0f, x0, y0);
        cv.fillCircle(int(lroundf(x0)), int(lroundf(y0)), 1, bg);
      }
      P(-4.5f, 0, x0, y0);
      cv.fillCircle(int(lroundf(x0)), int(lroundf(y0)), 2, m);
      break;
    }
    case TI_SUN:  // sol e lua
      for (int i = 0; i < 8; i++) {
        float a = i * 0.785f;
        wl(cx - 2 + 6 * cosf(a), cy + 2 + 6 * sinf(a), cx - 2 + 8 * cosf(a), cy + 2 + 8 * sinf(a), 0.8f, c);
      }
      cv.fillCircle(cx - 2, cy + 2, 4, c);
      cv.fillCircle(cx + 5, cy - 5, 5, m);
      cv.fillCircle(cx + 7, cy - 7, 4, bg);
      break;
    case TI_BOOK:  // caderno aberto
      cv.fillRoundRect(cx - 9, cy - 7, 9, 14, 2, c);
      cv.fillRoundRect(cx + 1, cy - 7, 9, 14, 2, m);
      for (int i = 0; i < 3; i++) {
        cv.drawFastHLine(cx - 7, cy - 3 + i * 3, 5, bg);
        cv.drawFastHLine(cx + 3, cy - 3 + i * 3, 5, bg);
      }
      break;
    case TI_GLOBE:
      cv.fillCircle(cx, cy, 9, m);
      cv.drawCircle(cx, cy, 9, c);
      cv.drawEllipse(cx, cy, 4, 9, c);
      cv.drawFastVLine(cx, cy - 9, 18, c);
      cv.drawFastHLine(cx - 9, cy, 18, c);
      cv.drawFastHLine(cx - 7, cy - 5, 14, c);
      cv.drawFastHLine(cx - 7, cy + 5, 14, c);
      break;
    case TI_TOOLS:  // chave inglesa
      wl(cx - 7, cy + 7, cx + 1, cy - 1, 1.9f, c);
      cv.fillCircle(cx + 3, cy - 3, 5, c);
      cv.fillCircle(cx + 5, cy - 5, 3, bg);
      cv.fillCircle(cx - 6, cy + 6, 1, bg);
      break;
    case TI_TARGET:  // posição: mira
      cv.fillCircle(cx, cy, 7, m);
      cv.fillCircle(cx, cy, 5, bg);
      cv.fillCircle(cx, cy, 3, c);
      wl(cx, cy - 10, cx, cy - 6, 0.9f, c);
      wl(cx, cy + 6, cx, cy + 10, 0.9f, c);
      wl(cx - 10, cy, cx - 6, cy, 0.9f, c);
      wl(cx + 6, cy, cx + 10, cy, 0.9f, c);
      break;
    case TI_PULSE: {  // medição ao vivo: batimento
      const int xs[] = {-9, -5, -3, 0, 3, 5, 9}, ys[] = {1, 1, -7, 7, -3, 1, 1};
      for (int i = 0; i < 6; i++) wl(cx + xs[i], cy + ys[i], cx + xs[i + 1], cy + ys[i + 1], 1.1f, c);
      break;
    }
    case TI_LIST:
      for (int i = 0; i < 3; i++) {
        cv.fillRoundRect(cx - 9, cy - 7 + i * 5, 4, 4, 1, c);
        cv.fillRoundRect(cx - 3, cy - 6 + i * 5, 12, 2, 1, m);
      }
      break;
    case TI_MIC:  // micro: cápsula, garfo e pé
      cv.fillRoundRect(cx - 4, cy - 10, 9, 14, 4, c);
      cv.drawFastHLine(cx - 2, cy - 6, 5, bg);
      cv.drawFastHLine(cx - 2, cy - 3, 5, bg);
      cv.drawArc(cx, cy - 2, 8, 7, 0, 180, m);
      cv.fillRect(cx, cy + 6, 1, 3, m);
      cv.fillRoundRect(cx - 4, cy + 8, 9, 2, 1, m);
      break;
  }
}

// Barra de separadores em ícones e ajuda de teclas.
static const uint8_t* navIcons = nullptr;
static unsigned navUnread = 0;
static void drawNavBar() {
  if (!navIcons || topTabs < 2) return;
  cv.fillRect(0, BOTTOM, W, H - BOTTOM, C_PANEL);
  cv.drawFastHLine(0, BOTTOM, W, C_LINE);
  const int sw = W / topTabs, x0 = (W - sw * topTabs) / 2, cy = BOTTOM + (H - BOTTOM) / 2;
  for (int i = 0; i < topTabs; i++) {
    const int sx = x0 + i * sw, cx = sx + sw / 2;
    const bool on = i == topTab;
    if (on) {  // pílula à volta do ícone, no máximo 44 px
      const int pw = sw - 4 < 44 ? sw - 4 : 44;
      cv.fillRoundRect(cx - pw / 2, BOTTOM + 3, pw, H - BOTTOM - 5, 10, C_SEL);
      cv.drawRoundRect(cx - pw / 2, BOTTOM + 3, pw, H - BOTTOM - 5, 10, C_ACCENT);
    }
    tabIcon(navIcons[i], cx, cy, on ? C_ACCENT : C_DIM, on ? C_SEL : C_PANEL);
    if (navIcons[i] == TI_CHAT && navUnread) {
      cv.fillCircle(cx + 7, cy - 6, 5, on ? C_SEL : C_PANEL);
      cv.fillCircle(cx + 7, cy - 6, 3, C_RED);
    }
    hitAdd(sx, BOTTOM, sw, H - BOTTOM, HK_TAB, i);
  }
}

// Mostra um aviso em baixo; os compridos ficam mais tempo, para dar para ler.
static void toastSet(const char* text, uint32_t ms) {
  snprintf(toastText, sizeof(toastText), "%s", text);
  const size_t n = strlen(toastText);
  toastUntil = millis() + ms + (n > 48 ? uint32_t(n - 48) * 30 : 0);
#ifdef UI_LAYOUT_CHECK
  static char lines[4][120];
  if (strlen(text) >= sizeof(toastText) || wrap(text, W - 44, lines, 4, F_BODY) > 3) layoutIssue("aviso n\xC3\xA3o cabe", text);
#endif
}

// Confirmação de acções destrutivas: a mesma tecla duas vezes em 3 s.
static int confirmWhat = 0;
static uint32_t confirmUntil = 0;
static bool confirmed(int what, const char* ask) {
  const uint32_t now = millis();
  if (confirmWhat == what && int32_t(confirmUntil - now) > 0) {
    confirmWhat = 0;
    return true;
  }
  confirmWhat = what;
  confirmUntil = now + 3000;
  toast(ask);
  return false;
}

static const char* helpTitle = "";
// A ajuda ⓘ: "Tecla|o que faz;…". Os textos compridos passam à linha (até 3);
// se a caixa não couber, a letra fica mais pequena. Fecha com qualquer tecla ou
// com um toque em qualquer sítio do ecrã.
static void drawHelp() {
  if (!helpOpen || !hintText[0] || tabGrid) return;
  constexpr int MAX_SEGS = 12, MAX_LINES = 3;
  struct Seg { char key[24], label[160]; };
  static Seg (&segs)[MAX_SEGS] = psram::cold<Seg[MAX_SEGS]>();
  static char (&lines)[MAX_SEGS][MAX_LINES + 1][120] = psram::cold<char[MAX_SEGS][MAX_LINES + 1][120]>();
  static int nLines[MAX_SEGS];
  int n = 0;
  for (const char* s = hintText; *s;) {
    const char* e = strchr(s, ';');
    size_t len = e ? size_t(e - s) : strlen(s);
    if (n == MAX_SEGS) { layoutIssue("ajuda com teclas a mais", hintText); break; }
    char tmp[200];
    if (len >= sizeof(tmp)) { layoutIssue("tecla da ajuda comprida", s); len = sizeof(tmp) - 1; }
    memcpy(tmp, s, len);
    tmp[len] = 0;
    s += len + (e ? 1 : 0);
    char* bar = strchr(tmp, '|');
    if (bar) {
      *bar = 0;
      snprintf(segs[n].key, sizeof(segs[n].key), "%s", tmp);
      snprintf(segs[n].label, sizeof(segs[n].label), "%s", bar + 1);
    } else {
      segs[n].key[0] = 0;
      snprintf(segs[n].label, sizeof(segs[n].label), "%s", tmp);
    }
    n++;
  }
  const int w = W - 28, x = (W - w) / 2, avail = BOTTOM - TOP - 6;
  int kwMax = 0;
  for (int i = 0; i < n; i++) {
    int kw = segs[i].key[0] ? txtW(segs[i].key, F_SMALL) + 12 : 0;
    if (kw && kw < 22) kw = 22;
    if (kw > kwMax) kwMax = kw;
  }
  const int lx = x + 12 + (kwMax ? kwMax + 8 : 0), labelW = x + w - 10 - lx;
  // primeiro com a letra normal; se não couber, com a pequena
  const lgfx::IFont* f = F_BODY;
  int lineH = 15, h = 0;
  for (int pass = 0; pass < 2; pass++) {
    f = pass ? F_SMALL : F_BODY;
    lineH = pass ? 13 : 15;
    h = 30 + 18;
    for (int i = 0; i < n; i++) {
      nLines[i] = wrap(segs[i].label, labelW, lines[i], MAX_LINES + 1, f);
      if (!nLines[i]) nLines[i] = 1, lines[i][0][0] = 0;
      h += (nLines[i] > MAX_LINES ? MAX_LINES : nLines[i]) * lineH + 5;
    }
    if (h <= avail) break;
  }
  for (int i = 0; i < n; i++)
    if (nLines[i] > MAX_LINES) {
      layoutIssue("texto da ajuda n\xC3\xA3o cabe", segs[i].label);
      nLines[i] = MAX_LINES;
    }
  if (h > avail) {
    layoutIssue("ajuda maior do que o ecr\xC3\xA3", hintText);
    h = avail;
  }
  const int y = TOP + (BOTTOM - TOP - h) / 2;
  cv.fillRoundRect(x + 3, y + 4, w, h, 10, C_BG);  // sombra
  cv.fillRoundRect(x, y, w, h, 10, C_PANEL);
  cv.drawRoundRect(x, y, w, h, 10, C_ACCENT);
  const char* keysWord = L("Teclas", "Keys");
  const int tx = x + 12 + txtW(keysWord, F_SMALLB) + 6;
  char title[64];
  fit(helpTitle, x + w - 10 - tx, title, sizeof(title), F_BOLD);
  txt(x + 12, y + 14, keysWord, C_DIM, F_SMALLB, textdatum_t::middle_left);
  txt(tx, y + 14, title, C_TEXT, F_BOLD, textdatum_t::middle_left);
  cv.drawFastHLine(x + 10, y + 27, w - 20, C_LINE);
  int ry = y + 31;
  for (int i = 0; i < n; i++) {
    const int rh = nLines[i] * lineH + 5;
    if (ry + rh > y + h - 16) break;  // (só se a ajuda for maior do que o ecrã)
    if (segs[i].key[0]) {
      int kw = txtW(segs[i].key, F_SMALL) + 12;
      if (kw < 22) kw = 22;
      const int kx = x + 12 + (kwMax - kw) / 2;
      cv.fillRoundRect(kx, ry + 2 + (lineH - 15) / 2, kw, 15, 4, C_PANEL2);
      cv.drawRoundRect(kx, ry + 2 + (lineH - 15) / 2, kw, 15, 4, C_LINE);
      txt(kx + kw / 2, ry + 2 + lineH / 2, segs[i].key, C_TEXT, F_SMALL, textdatum_t::middle_center);
    }
    for (int k = 0; k < nLines[i]; k++)
      txt(lx, ry + 2 + lineH / 2 + k * lineH, lines[i][k], C_TEXT, f, textdatum_t::middle_left);
    ry += rh;
  }
  txt(x + w / 2, y + h - 10, L("Qualquer tecla ou toque fecha", "Any key or tap closes"), C_FAINT, F_SMALL,
      textdatum_t::middle_center);
}

// O aviso de baixo: até 3 linhas, partidas nas palavras.
static void drawToast() {
  drawNavBar();
  drawHelp();
  toastBox[2] = 0;
  if (!toastText[0] || millis() > toastUntil) return;
  static char lines[4][120];
  int nl = wrap(toastText, W - 44, lines, 4, F_BODY);
  if (nl > 3) {
    layoutIssue("aviso n\xC3\xA3o cabe", toastText);
    nl = 3;
  }
  int lw = 0;
  for (int i = 0; i < nl; i++) {
    const int tw = txtW(lines[i], F_BODY);
    if (tw > lw) lw = tw;
  }
  const int w = lw + 24, h = 22 + (nl - 1) * 15, x = (W - w) / 2, y = BOTTOM - 8 - h;
  cv.fillRoundRect(x, y, w, h, nl > 1 ? 9 : 11, C_PANEL2);
  cv.drawRoundRect(x, y, w, h, nl > 1 ? 9 : 11, C_ACCENT);
  for (int i = 0; i < nl; i++) txt(W / 2, y + 11 + i * 15, lines[i], C_TEXT, F_BODY, textdatum_t::middle_center);
  toastBox[0] = int16_t(x), toastBox[1] = int16_t(y), toastBox[2] = int16_t(w), toastBox[3] = int16_t(h);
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

// ── mapa: mosaicos ──────────────────────────────────────────────────────────
// Os mosaicos vêm do cartão: primeiro os do mapa online, guardados em
// /maps/osm/{z}/{x}/{y}.png (OpenStreetMap, com o estilo escuro ou claro
// aplicado aqui); depois um pacote antigo em /maps/{z}/{x}/{y}.jpg (já no
// estilo escuro, ver tools/vecmap.py). Com o mapa online ligado, o que falta
// pede-se ao tilenet, que o descarrega pelo Wi-Fi e o grava no cartão.
// Sem mosaicos nenhuns, um radar à volta da nossa posição.
static constexpr int MAP_TOP = TOP, MAP_BOTTOM = BOTTOM;
static constexpr int MAP_AUTO_MAX_Z = 16;  // o zoom automático não passa daqui (↑ vai até 18)
static uint32_t mapZoomsMask = 0;  // bit z = existe /maps/z ou /maps/osm/z (online: todos)
static uint32_t mapZoomsCheckedMs = 0;
static bool mapZoomsChecked = false;

struct TileSlot {
  int8_t z = -1;
  uint32_t x = 0, y = 0;
  bool ok = false;
  bool missing = false;  // não há no cartão (com o mapa online: pedido)
  int8_t style = -1;     // com que estilo e modo (mapStyleKey) se desenhou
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
  if (!storage::ok()) return;
  char p[24];
  for (int z = 1; z <= 18; z++) {
    snprintf(p, sizeof(p), MD_MAPS_DIR "/%d", z);
    if (storage::exists(p)) mapZoomsMask |= 1UL << z;
    snprintf(p, sizeof(p), MD_TILES_DIR "/%d", z);
    if (storage::exists(p)) mapZoomsMask |= 1UL << z;
  }
}
// Zooms que se podem escolher: com o mapa online, todos (o que falta descarrega-se).
static uint32_t mapZooms() {
  checkMapZooms();
  return tilenet::active() ? 0x7FFFEu : mapZoomsMask;  // 1 … 18
}

// Estilo do mapa online, menos colorido do que o OpenStreetMap para os nós e as
// rotas se verem bem: escuro (claro ↔ escuro, como o tools/maptiles.py) ou
// claro. Uma tabela de 64 K cores (RGB565, na ordem de bytes do sprite).
static uint16_t* mapStyleLut = nullptr;
static int8_t mapStyleLutOf = -1;
static void buildMapStyle(uint8_t style) {
  if (mapStyleLutOf == int8_t(style) && mapStyleLut) return;
  if (!mapStyleLut) mapStyleLut = (uint16_t*)malloc(65536 * sizeof(uint16_t));
  if (!mapStyleLut) return;
  for (uint32_t raw = 0; raw < 65536; raw++) {
    const uint16_t c = uint16_t((raw >> 8) | (raw << 8));  // o sprite guarda big-endian
    float r = ((c >> 11) & 31) / 31.0f, g = ((c >> 5) & 63) / 63.0f, b = (c & 31) / 31.0f;
    // HLS
    const float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b));
    float l = (mx + mn) / 2, h = 0, sat = 0;
    if (mx > mn) {
      const float d = mx - mn;
      sat = l > 0.5f ? d / (2 - mx - mn) : d / (mx + mn);
      h = mx == r ? (g - b) / d + (g < b ? 6 : 0) : mx == g ? (b - r) / d + 2 : (r - g) / d + 4;
      h /= 6;
    }
    if (style == tilenet::STYLE_DARK) {
      l = 0.06f + (1 - l) * 0.60f;
      sat *= 0.35f;
    } else {
      l = 0.10f + l * 0.84f;
      sat *= 0.35f;
    }
    auto hue = [](float p, float q, float t) {
      if (t < 0) t += 1;
      if (t > 1) t -= 1;
      if (t < 1 / 6.0f) return p + (q - p) * 6 * t;
      if (t < 0.5f) return q;
      if (t < 2 / 3.0f) return p + (q - p) * (2 / 3.0f - t) * 6;
      return p;
    };
    if (sat <= 0) r = g = b = l;
    else {
      const float q = l < 0.5f ? l * (1 + sat) : l + sat - l * sat, pp = 2 * l - q;
      r = hue(pp, q, h + 1 / 3.0f);
      g = hue(pp, q, h);
      b = hue(pp, q, h - 1 / 3.0f);
    }
    if (style == tilenet::STYLE_DARK) {  // um toque do fundo da interface
      r = r * 0.85f + 13 / 255.0f * 0.15f;
      g = g * 0.85f + 16 / 255.0f * 0.15f;
      b = b * 0.85f + 21 / 255.0f * 0.15f;
    }
    const uint16_t o = uint16_t((uint16_t(r * 31 + 0.5f) << 11) | (uint16_t(g * 63 + 0.5f) << 5) | uint16_t(b * 31 + 0.5f));
    mapStyleLut[raw] = uint16_t((o >> 8) | (o << 8));
  }
  mapStyleLutOf = int8_t(style);
}
static void styleTile(LGFX_Sprite* spr) {
  buildMapStyle(tilenet::prefs().style);
  uint16_t* px = (uint16_t*)spr->getBuffer();
  if (!mapStyleLut || !px) return;
  for (int i = 0; i < 256 * 256; i++) {
    px[i] = mapStyleLut[px[i]];
    if ((i & 8191) == 8191) rxpump::run();
  }
}

// Muda o estilo ou liga-se o mapa online: os mosaicos guardados em memória não servem.
static int8_t mapStyleKey() { return int8_t(tilenet::prefs().style | (tilenet::active() ? 2 : 0)); }
static TileSlot* tile(int z, uint32_t x, uint32_t y) {
  const uint32_t now = millis();
  TileSlot* victim = &tileCache[0];
  for (TileSlot& t : tileCache) {
    if (t.z == z && t.x == x && t.y == y && t.style == mapStyleKey()) {
      t.used = now;
      if (t.missing) tilenet::want(z, x, y);  // ainda no ecrã: o pedido continua de pé
      return &t;
    }
    if (t.used < victim->used) victim = &t;
  }
  TileSlot& t = *victim;
  t.z = int8_t(z);
  t.x = x;
  t.y = y;
  t.used = now;
  t.ok = false;
  t.missing = false;
  t.style = mapStyleKey();
  if (!tileBuf) tileBuf = (uint8_t*)malloc(TILE_BUF);
  if (!tileBuf) return &t;
  char p[48];
  // 1.º o mapa online guardado (o original do OSM: leva o estilo), depois o pacote antigo
  snprintf(p, sizeof(p), MD_TILES_DIR "/%d/%u/%u.png", z, unsigned(x), unsigned(y));
  size_t n = storage::readFile(p, tileBuf, TILE_BUF);
  bool png = n > 0, osm = n > 0;
  if (!n) {
    snprintf(p, sizeof(p), MD_MAPS_DIR "/%d/%u/%u.jpg", z, unsigned(x), unsigned(y));
    n = storage::readFile(p, tileBuf, TILE_BUF);
  }
  if (!n) {
    snprintf(p, sizeof(p), MD_MAPS_DIR "/%d/%u/%u.png", z, unsigned(x), unsigned(y));
    n = storage::readFile(p, tileBuf, TILE_BUF);
    png = n > 0;
  }
  if (!n) {
    tilenet::want(z, x, y);  // com o mapa online, descarrega-se (e volta a pedir-se no desenho seguinte)
    t.missing = true;
    return &t;
  }
  if (!t.spr) {
    t.spr = new LGFX_Sprite(&cv);
    t.spr->setColorDepth(16);
    t.spr->setPsram(true);
    if (!t.spr->createSprite(256, 256)) { delete t.spr; t.spr = nullptr; return &t; }
  }
  rxpump::run();  // ler e descodificar um mosaico demora: o rádio primeiro
  t.spr->fillScreen(C_BG);
  t.ok = png ? t.spr->drawPng(tileBuf, n, 0, 0) : t.spr->drawJpg(tileBuf, n, 0, 0);
  rxpump::run();
  if (t.ok && osm) styleTile(t.spr);
  return &t;
}

// Um mosaico novo chegou ao cartão (ou mudou o estilo): esquece o que se guardou dele.
static void forgetTile(int z, uint32_t x, uint32_t y) {
  for (TileSlot& t : tileCache)
    if (t.z == z && t.x == x && t.y == y) t.z = -1;
}

static void mercator(double lat, double lon, int z, double& px, double& py) {
  const double n = 256.0 * double(1UL << z);
  if (lat > 85) lat = 85;
  if (lat < -85) lat = -85;
  px = (lon + 180.0) / 360.0 * n;
  const double sn = sin(lat * M_PI / 180.0);
  py = (0.5 - log((1 + sn) / (1 - sn)) / (4 * M_PI)) * n;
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

// ── gráficos e linhas de valores ────────────────────────────────────────────
// Gráfico de barras num cartão: título em cima, barras arredondadas.
static void chartCard(int x, int y, int w, int h, const char* title, const char* right, const float* v, int n,
                      float maxV, uint16_t color, float limit = -1, const uint16_t* colors = nullptr) {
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
    else cv.fillRoundRect(bx, gy + gh - bh, bwi, bh, bwi >= 4 ? 2 : 0, colors ? colors[i] : color);
  }
  if (limit >= 0 && limit <= maxV) {
    int ly = gy + gh - int(gh * limit / maxV);
    for (int xx = gx; xx < gx + gw; xx += 5) cv.drawFastHLine(xx, ly, 3, C_RED);
  }
}

// Histograma do SNR (16 colunas de 2 dB, −20 … +12): cada coluna com a cor do
// seu SNR, no meio da coluna.
static void snrHistCard(int x, int y, int w, int h, const float* v, float maxV) {
  uint16_t colors[16];
  for (int i = 0; i < 16; i++) colors[i] = snrColor(-20.0f + 2 * i + 1);
  chartCard(x, y, w, h, "SNR", "-20 \xE2\x80\xA6 +12 dB", v, 16, maxV, C_ACCENT, -1, colors);
}
// Histograma do RSSI (10 colunas de 10 dB, −130 … −30), cor pelo meio da coluna.
static void rssiHistCard(int x, int y, int w, int h, const float* v, float maxV) {
  uint16_t colors[10];
  for (int i = 0; i < 10; i++) colors[i] = rssiColor(-130.0f + 10 * i + 5);
  chartCard(x, y, w, h, "RSSI", "-130 \xE2\x80\xA6 -30", v, 10, maxV, C_BLUE, -1, colors);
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

// ── tempo no ar da última hora (duty cycle) ─────────────────────────────────
// A conta é do rádio: todas as apps, e também o que se emitiu antes de reiniciar.
static uint16_t airColor(const AirInfo& a) { return a.waitMs ? C_RED : dutyColor(a.pct(), a.limitPct); }
static void fmtAirS(char* out, size_t cap, uint32_t ms) { snprintf(out, cap, ms && ms < 10000 ? "%.1f" : "%.0f", ms / 1000.0); }
static void airUsedText(const AirInfo& a, char* out, size_t cap) {
  char u[12];
  fmtAirS(u, sizeof(u), a.usedMs);
  if (a.unlimited()) snprintf(out, cap, L("%s s \xC2\xB7 sem limite", "%s s \xC2\xB7 no limit"), u);
  else snprintf(out, cap, L("%s de %u s", "%s of %u s"), u, unsigned(a.limitMs / 1000));
}
static void airBar(const AirInfo& a, int x, int y, int w) {
  cv.fillRoundRect(x, y, w, 4, 2, C_LINE);
  if (a.unlimited() || !a.limitMs || !a.usedMs) return;
  int fw = a.usedMs >= a.limitMs ? w : int(int64_t(w) * a.usedMs / a.limitMs);
  cv.fillRoundRect(x, y, fw < 3 ? 3 : fw, 4, 2, airColor(a));
}
// Uma linha (ecrãs sem espaço para o cartão).
static void airStrip(const AirInfo& a, int x, int y, int w) {
  char b[48];
  const char* t = L("Tempo no ar (1 h)", "Airtime (1 h)");
  txt(x, y, t, C_DIM, F_SMALL, textdatum_t::middle_left);
  airUsedText(a, b, sizeof(b));
  txt(x + w, y, b, airColor(a), F_SMALLB, textdatum_t::middle_right);
  const int x0 = x + txtW(t, F_SMALL) + 8, x1 = x + w - txtW(b, F_SMALLB) - 8;
  if (x1 - x0 > 20) airBar(a, x0, y - 2, x1 - x0);
}
// Cartão: usado e limite, barra, o que liberta a seguir e quanto está livre.
// Com altura (≥ 70), também cada minuto da última hora, o de agora à direita.
static constexpr int AIR_CARD_H = 42;
static void airCardFull(const AirInfo& a, int x, int y, int w, int h) {
  char b[72], s[12];
  cv.fillRoundRect(x, y, w, h, 7, C_PANEL);
  txt(x + 8, y + 10, L("Tempo no ar \xC2\xB7 \xC3\xBAltima hora", "Airtime \xC2\xB7 last hour"), C_DIM, F_SMALL, textdatum_t::middle_left);
  airUsedText(a, b, sizeof(b));
  txt(x + w - 8, y + 10, b, airColor(a), F_BOLD, textdatum_t::middle_right);
  airBar(a, x + 8, y + 20, w - 16);
  const int old = a.oldest();
  if (a.waitMs == UINT32_MAX) {
    snprintf(b, sizeof(b), "%s", L("o maior pacote n\xC3\xA3o cabe no limite", "the largest packet exceeds the limit"));
  } else if (a.waitMs) {
    snprintf(b, sizeof(b), L("esgotado: volta daqui a %u min", "used up: back in %u min"), unsigned((a.waitMs + 59999) / 60000));
  } else if (old >= 0) {
    fmtAirS(s, sizeof(s), a.mins[old]);
    snprintf(b, sizeof(b), L("liberta %s s daqui a %d min", "%s s frees up in %d min"), s, AirLedger::N - old);
  } else {
    snprintf(b, sizeof(b), "%s", L("nada emitido", "nothing sent"));
  }
  txt(x + 8, y + 33, b, a.waitMs ? C_RED : C_DIM, F_SMALL, textdatum_t::middle_left);
  if (!a.unlimited()) {
    fmtAirS(s, sizeof(s), a.freeMs());
    snprintf(b, sizeof(b), L("livre %s s", "%s s free"), s);
    txt(x + w - 8, y + 33, b, C_DIM, F_SMALL, textdatum_t::middle_right);
  }
  if (h < 70) return;
  const int by = y + 44, bh = h - 44 - 18, cw = w - 16;
  uint32_t peak = a.unlimited() ? 1 : a.limitMs / AirLedger::N;  // o limite gasto por igual
  for (uint32_t m : a.mins) peak = max(peak, m);
  for (int k = 0; k < AirLedger::N; k++) {
    if (!a.mins[k]) continue;
    const int bx = x + 8 + cw - (k + 1) * cw / AirLedger::N, bw = cw / AirLedger::N - 1;
    const int v = max(1, int(int64_t(bh) * a.mins[k] / peak));
    cv.fillRect(bx, by + bh - v, bw, v, k == old && !a.unlimited() ? C_GOLD : C_BLUE);
  }
  cv.drawFastHLine(x + 8, by + bh, cw, C_LINE);
  txt(x + 8, y + h - 8, L("h\xC3\xA1 60 min", "60 min ago"), C_FAINT, F_SMALL, textdatum_t::middle_left);
  txt(x + w - 8, y + h - 8, L("agora", "now"), C_FAINT, F_SMALL, textdatum_t::middle_right);
  txt(x + w / 2, y + h - 8, L("todas as apps, por minuto", "all apps, per minute"), C_FAINT, F_SMALL, textdatum_t::middle_center);
}

// ── campos editáveis (definições) ───────────────────────────────────────────
enum FieldType : uint8_t { FT_BOOL, FT_NUM, FT_ENUM, FT_TEXT, FT_ACTION, FT_HEADER, FT_INFO,  // INFO: só leitura
                           FT_NOTE };  // NOTE: uma linha de texto corrido, sem cartão
struct FieldView {
  FieldType type;
  char label[40];
  char value[FIELD_VALUE_LEN];
  int8_t on = -1;    // ponto ligado/desligado antes do nome (-1 = sem ponto)
  bool fav = false;  // estrela depois do nome
};

// Aviso no fim das definições de todas as apps: o FieldDeck é independente.
// É o único sítio das apps com o nome da marca: a atribuição que as regras de
// marca pedem para quem usa o logótipo M-Powered.
static constexpr int NOTE_LINES = 7;
static void noteGet(int i, FieldView& fv) {
  static const char* const pt[NOTE_LINES] = {
      "As apps FieldDeck s\xC3\xA3o independentes e n\xC3\xA3o oficiais:",
      "n\xC3\xA3o s\xC3\xA3o afiliadas nem aprovadas pelas redes que",
      "suportam nem pelas outras tecnologias usadas.",
      "O log\xC3\xB3tipo M-Powered e a marca Meshtastic\xC2\xAE s\xC3\xA3o",
      "da Meshtastic LLC. MeshCore: software livre (MIT);",
      "o nome e outras marcas s\xC3\xA3o dos seus titulares.",
      "Sem garantia: use por sua conta e risco."};
  static const char* const en[NOTE_LINES] = {
      "FieldDeck apps are independent and unofficial:",
      "not affiliated with or endorsed by the networks",
      "they support or by any other technology used.",
      "The M-Powered logo and the Meshtastic\xC2\xAE mark",
      "belong to Meshtastic LLC. MeshCore: free software (MIT);",
      "the name and other marks belong to their owners.",
      "No warranty: use at your own risk."};
  fv.type = FT_NOTE;
  if (i < 0 || i >= NOTE_LINES) i = 0;
  fv.label[0] = 0;
  snprintf(fv.value, sizeof(fv.value), "%s", L(pt[i], en[i]));  // label só tem 40
}

// Filtro das listas de definições, antes do resto do tratamento. Num campo
// numérico ou de lista: OK entra e sai do ajuste; fora do ajuste ←→ não mudam
// nada (mudam de separador); ↑↓, Del ou Esc saem do ajuste. true = consumido.
static bool adjustFilter(const InputEvent& ev, FieldType t) {
  if (t != FT_NUM && t != FT_ENUM) { adjusting = false; return false; }
  if (touchAdjust) return false;
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  if (click) { adjusting = !adjusting; return true; }
  if (ev.kind == IN_LEFT || ev.kind == IN_RIGHT) return !adjusting;
  if (!adjusting) return false;
  if (ev.kind == IN_UP || ev.kind == IN_DOWN) { adjusting = false; return false; }
  if (ev.kind == IN_KEY && (ev.key == 0x08 || ev.key == 0x1B)) { adjusting = false; return true; }
  return false;
}

// Lista de campos em cartões agrupados por secção, como nas definições de um telemóvel.
static void drawFieldList(int count, int& sel, int& top, void (*get)(int, FieldView&), int bottom) {
  const int RH = 22, y0 = TOP + 3;
  const ScrollRows sr = scrollBegin(sel, top, count, 1, RH, y0, bottom);
  if (nScrollAreas && scrollAreas[nScrollAreas - 1].sel == &sel) {
    scrollAreas[nScrollAreas - 1].aux = reinterpret_cast<void*>(get);
    scrollAreas[nScrollAreas - 1].skip = [](void* aux, int i) {
      FieldView v;
      reinterpret_cast<void (*)(int, FieldView&)>(aux)(i, v);
      return v.type == FT_HEADER;  // como as setas: só os títulos se saltam
    };
  }
  FieldView fv, nb;
  char f[200];
  for (int idx = sr.first; idx < sr.last; idx++) {
    fv = FieldView();
    get(idx, fv);
    const int y = sr.y(idx);
    const bool s = sr.selected(idx);
    if (fv.type == FT_NOTE) {  // texto corrido (o aviso no fim das definições)
      txt(12, y + RH / 2, fv.value, C_FAINT, F_SMALL, textdatum_t::middle_left);
      continue;
    }
    if (fv.type != FT_HEADER && fv.type != FT_INFO)
      hitAdd(0, y, W, RH, HK_ROW, idx, &sel,
             fv.type == FT_BOOL ? HF_DIRECT
             : fv.type == FT_ENUM ? (HF_ADJ | HF_CYCLE)
             : fv.type == FT_NUM ? HF_ADJ : 0);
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
    const bool adjRow = fv.type == FT_NUM || fv.type == FT_ENUM;
    const bool active = s && (editing || (adjusting && adjRow));
    if (s) {
      cv.fillRoundRect(x, y, w, RH, 7, active ? C_BLUE_D : C_SEL);
      cv.drawRoundRect(x, y, w, RH, 7, active ? C_BLUE : C_ACCENT);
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
    const bool arrows = adjRow;
    fit(fv.value, maxV - (arrows ? 22 : 0), f, sizeof(f), F_BODY);
    uint16_t vc = arrows ? C_ACCENT : fv.type == FT_INFO ? C_TEXT : C_DIM;
    if (active) vc = C_TEXT;
    if (arrows && active && !editing) {
      // a ajustar: ◂ valor ▸ em destaque
      const int cy = y + RH / 2, tw = txtW(f, F_BOLD);
      cv.fillTriangle(vr, cy, vr - 5, cy - 4, vr - 5, cy + 4, C_TEXT);
      txt(vr - 10, cy, f, vc, F_BOLD, textdatum_t::middle_right);
      const int lx2 = vr - 14 - tw;
      cv.fillTriangle(lx2 - 5, cy, lx2, cy - 4, lx2, cy + 4, C_TEXT);
    } else if (arrows) {
      txt(vr, y + RH / 2, "\xE2\x86\x94", C_FAINT, F_SMALL, textdatum_t::middle_right);
      txt(vr - 17, y + RH / 2, f, vc, F_BODY, textdatum_t::middle_right);
    } else {
      txt(vr, y + RH / 2, f, vc, F_BODY, textdatum_t::middle_right);
    }
  }
  scrollEnd(sr);
}

// ── definições do mapa (as mesmas em todas as apps com mapa) ────────────────
// Ficam no NVS comum (tilenet): a rede Wi-Fi e o estilo configuram-se numa app
// e valem em todas. Cada app põe estas linhas na sua lista (antes de Sistema) e
// passa-lhes os eventos quando a linha escolhida é uma delas.
enum MapCfgRow : uint8_t { MAPCF_H, MAPCF_ONLINE, MAPCF_STYLE, MAPCF_SSID, MAPCF_PASS, MAPCF_STATE, MAPCF_ROWS };
static void mapCfgGet(int r, FieldView& fv) {
  const tilenet::Prefs& p = tilenet::prefs();
  fv.type = FT_INFO;
  auto lab = [&](const char* pt, const char* en) { snprintf(fv.label, sizeof(fv.label), "%s", L(pt, en)); };
  switch (r) {
    case MAPCF_H: fv.type = FT_HEADER; lab("Mapa (comum \xC3\xA0s apps)", "Map (shared by the apps)"); break;
    case MAPCF_ONLINE:
      fv.type = FT_BOOL;
      lab("Mapa online (Wi-Fi)", "Online map (Wi-Fi)");
      snprintf(fv.value, sizeof(fv.value), "%s", p.online ? L("sim", "on") : L("n\xC3\xA3o", "off"));
      break;
    case MAPCF_STYLE:
      fv.type = FT_ENUM;
      lab("Estilo do mapa", "Map style");
      snprintf(fv.value, sizeof(fv.value), "%s", p.style == tilenet::STYLE_LIGHT ? L("claro", "light") : L("escuro", "dark"));
      break;
    case MAPCF_SSID:
      fv.type = FT_TEXT;
      lab("  Rede Wi-Fi", "  Wi-Fi network");
      snprintf(fv.value, sizeof(fv.value), "%s", p.ssid[0] ? p.ssid : L("(vazio)", "(empty)"));
      break;
    case MAPCF_PASS: {
      fv.type = FT_TEXT;
      lab("  Palavra-passe", "  Password");
      const size_t n = strlen(p.pass);
      if (!n) snprintf(fv.value, sizeof(fv.value), "%s", L("(vazio)", "(empty)"));
      else snprintf(fv.value, sizeof(fv.value), "%.*s\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2", n > 8 ? 2 : 0, p.pass);
      break;
    }
    case MAPCF_STATE: {
      lab("  Estado", "  Status");
      if (p.online && !p.ssid[0]) snprintf(fv.value, sizeof(fv.value), "%s", L("falta a rede Wi-Fi", "Wi-Fi network missing"));
      else if (tilenet::savedThisSession())
        snprintf(fv.value, sizeof(fv.value), "%s \xC2\xB7 %u %s", tilenet::stateText(langEn), unsigned(tilenet::savedThisSession()),
                 L("novos", "new"));
      else snprintf(fv.value, sizeof(fv.value), "%s", tilenet::stateText(langEn));
      break;
    }
  }
}
// true = tratado. Usa a edição de texto do kit (editing, editBuf).
static bool mapCfgHandle(int r, const InputEvent& ev) {
  tilenet::Prefs& p = tilenet::prefs();
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') {
      editing = false;
      if (r == MAPCF_SSID) snprintf(p.ssid, sizeof(p.ssid), "%s", editBuf);
      else if (r == MAPCF_PASS) snprintf(p.pass, sizeof(p.pass), "%s", editBuf);
      tilenet::savePrefs();
    } else if (ev.kind == IN_KEY && ev.key == 0x1B) editing = false;
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY) appendKey(editBuf, sizeof(editBuf), ev.key, r == MAPCF_SSID ? 32 : 64);
    return true;
  }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  const bool lr = ev.kind == IN_LEFT || ev.kind == IN_RIGHT;
  switch (r) {
    case MAPCF_ONLINE:
      if (!click && !lr) return false;
      p.online = !p.online;
      tilenet::savePrefs();
      if (p.online && !p.ssid[0]) toastSet(L("Escreva a rede Wi-Fi em baixo", "Enter the Wi-Fi network below"), 2500);
      return true;
    case MAPCF_STYLE:
      if (!lr && !(click && touchAdjust)) return false;
      p.style = p.style == tilenet::STYLE_LIGHT ? tilenet::STYLE_DARK : tilenet::STYLE_LIGHT;
      tilenet::savePrefs();
      return true;
    case MAPCF_SSID:
    case MAPCF_PASS:
      if (!click) return false;
      editing = true;
      snprintf(editBuf, sizeof(editBuf), "%s", r == MAPCF_SSID ? p.ssid : "");  // a palavra-passe escreve-se de novo
      return true;
  }
  return false;
}

// ── barra de topo ───────────────────────────────────────────────────────────
struct TopBarInfo {
  const char* title = "";
  int tab = 0, tabs = 1;
  unsigned unread = 0;
  const char* alert = nullptr;  // ex.: "LoRa!" (vermelho) ou "DUTY"
  uint16_t alertColor = C_RED;
  uint8_t ble = 0;  // 0 desligado, 1 à espera da app, 2 a emparelhar, 3 app ligada
  bool back = false;  // num sub-ecrã: "‹" volta atrás ao toque
};
static constexpr int EDGE_PX = 24;   // margem lateral de onde um deslize muda de separador (no mapa)

static void drawTopBar(const TopBarInfo& tb) {
  cv.fillRect(0, 0, W, TOP - 1, C_PANEL);
  cv.drawFastHLine(0, TOP - 1, W, C_LINE);
  char buf[48];
  topTab = tb.tab;
  topTabs = tb.tabs;
  int tx = 8;
  if (tb.back) {
    cv.drawLine(12, 11, 17, 6, C_ACCENT);
    cv.drawLine(12, 11, 17, 16, C_ACCENT);
    cv.drawLine(13, 11, 18, 6, C_ACCENT);
    cv.drawLine(13, 11, 18, 16, C_ACCENT);
    hitAdd(0, 0, 26, TOP + 6, HK_BACK);
    tx = 26;
  }
  txt(tx, 11, tb.title, C_TEXT, F_BOLD, textdatum_t::middle_left);
  int x = tx + txtW(tb.title, F_BOLD) + 8;
  hitAdd(tx - 4, 0, x + 10 - tx, TOP + 6, HK_GRID);
  helpTitle = tb.title;
  navUnread = tb.unread;
  if (hintText[0]) {  // ⓘ: as teclas deste ecrã
    const int ix = x + 1;
    cv.fillCircle(ix, 11, 7, C_BLUE);
    cv.fillRect(ix - 1, 10, 2, 5, TFT_WHITE);  // o "i" desenhado: fica centrado ao píxel
    cv.fillRect(ix - 1, 7, 2, 2, TFT_WHITE);
    hitAdd(ix - 10, 0, 20, TOP + 6, HK_HELP);
    x += 18;
  }
  int r = W - 6;
  // bateria
  int pct = power::percent();
  if (pct > 100) snprintf(buf, sizeof(buf), "USB");
  else snprintf(buf, sizeof(buf), "%d%%", pct < 0 ? 0 : pct);
  txt(r, 11, buf, pct >= 0 && pct <= 20 ? C_RED : C_TEXT, F_SMALL, textdatum_t::middle_right);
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
  if (tb.ble) {
    icBluetooth(r - 7, 5, tb.ble == 3 ? C_BLUE : tb.ble == 2 ? C_GOLD : C_FAINT);
    r -= 15;
  }
  if (tb.unread && r > x + 30) {
    snprintf(buf, sizeof(buf), "%u", tb.unread);
    txt(r, 11, buf, C_GOLD, F_BOLD, textdatum_t::middle_right);
    r -= txtW(buf, F_BOLD) + 17;
    icEnvelope(r, 6, C_GOLD);
    r -= 8;
  }
  if (tb.alert) badge(r - 36, 3, tb.alert, tb.alertColor, 36);
}

// ── animação de arranque ──────────────────────────────────────────────────
// ── mostrar o quadro ────────────────────────────────────────────────────────
// O ecrã não tem DMA (o SPI é partilhado com o LoRa e o cartão) e um quadro
// inteiro são 150 KB, ~31 ms a 40 MHz. Guardamos uma cópia do que já está no
// ecrã e só enviamos a faixa de linhas que mudou: o relógio de segundo a segundo,
// o cursor ou uma linha da lista custam uma fracção disso.
static uint16_t* shownFb = nullptr;  // o que o ecrã mostra (na PSRAM)
static bool shownOk = false;
static void present() {
  const uint16_t* fb = static_cast<const uint16_t*>(cv.getBuffer());
  const size_t rowB = size_t(W) * sizeof(uint16_t);
  if (!shownFb) {
#ifdef ESP_PLATFORM
    shownFb = static_cast<uint16_t*>(heap_caps_malloc(rowB * H, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
    shownFb = static_cast<uint16_t*>(malloc(rowB * H));
#endif
  }
  if (!fb || !shownFb || !shownOk) {
    cv.pushSprite(0, 0);
    if (fb && shownFb) {
      memcpy(shownFb, fb, rowB * H);
      shownOk = true;
    }
    return;
  }
  int y0 = 0;
  while (y0 < H && !memcmp(fb + y0 * W, shownFb + y0 * W, rowB)) y0++;
  if (y0 == H) return;  // nada mudou
  int y1 = H - 1;
  while (y1 > y0 && !memcmp(fb + y1 * W, shownFb + y1 * W, rowB)) y1--;
  tft.setClipRect(0, y0, W, y1 - y0 + 1);
  cv.pushSprite(0, 0);
  tft.clearClipRect();
  memcpy(shownFb + y0 * W, fb + y0 * W, rowB * (y1 - y0 + 1));
}

// Quando desenhar: logo depois de mexer (teclas, toque) ou com uma animação a
// correr, a ~30 fps; o resto (rádio, mensagens) até `idleMs`; sem nada, 1 vez
// por segundo para os relógios e as idades.
static uint32_t uiInputMs = 0;
static void noteUiInput() { uiInputMs = millis(); }
static bool frameDue(uint32_t now, uint32_t lastDraw, bool dirty, uint32_t idleMs = 120) {
  const bool live = uiAnim || now - uiInputMs < 400;
  if (!dirty && !uiAnim && now - lastDraw < 1000) return false;
  return now - lastDraw >= (live ? 30u : idleMs);
}

#include "ui/bootanim.h"
#include "ui/notifyanim.h"

static void initDisplay(uint8_t brightness) {
  loadFonts();
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(C_BG);
  cv.setColorDepth(16);
  cv.setPsram(true);
  cv.createSprite(W, H);
  backlightSet(brightness);
}

// ── mapa: cena genérica (nós, ligações, nós escolhido) ──────────────────────
struct MapPt {
  double lat = 0, lon = 0;
  uint32_t id = 0;       // cor estável e identidade
  char label[12] = "";   // nome curto
  uint16_t color = C_TEXT;
  bool focus = false;
};
struct MapSeg {
  double la1 = 0, lo1 = 0, la2 = 0, lo2 = 0;
  uint16_t color = C_FAINT;
  bool thick = false;
  bool dashed = false;  // passa por cima de nós sem posição (não se sabe por onde vai)
  char label[10] = "";  // p. ex. o SNR do salto, a meio da linha
  int8_t side = 0;      // desvio (px) à direita do sentido: a ida e a volta lado a lado
};

// Rota de um traceroute (ou de um trace) no mapa, como no MeshDeckWeb: a ida
// (verde vivo, grossa) e a volta (verde escuro, fina), salto a salto, com o SNR
// de cada um. Os nós sem posição saltam-se e a linha até ao seguinte com
// posição fica tracejada. pos(i) dá a posição do i-ésimo nó da cadeia.
static constexpr uint16_t ROUTE_FWD = 0x3EAA;   // ≈ #39d353
static constexpr uint16_t ROUTE_BACK = 0x1C47;  // ≈ #1f8a3a
template <typename PosFn>
static int routeSegs(MapSeg* out, int cap, int chainLen, PosFn pos, const float* snr, bool forward) {
  int n = 0, prev = -1;
  double pla = 0, plo = 0;
  for (int i = 0; i < chainLen && n < cap; i++) {
    double la, lo;
    if (!pos(i, la, lo)) continue;
    if (prev >= 0) {
      MapSeg& g = out[n++];
      g = MapSeg();
      g.la1 = pla; g.lo1 = plo; g.la2 = la; g.lo2 = lo;
      g.color = forward ? ROUTE_FWD : ROUTE_BACK;
      g.thick = forward;
      g.dashed = i - prev > 1;
      g.side = 2;  // a volta vai no sentido contrário: fica do outro lado
      if (snr && !g.dashed && !isnan(snr[i])) snprintf(g.label, sizeof(g.label), "%+.1f", snr[i]);
    }
    prev = i;
    pla = la;
    plo = lo;
  }
  return n;
}
struct MapScene {
  const MapPt* pts = nullptr;
  int n = 0;
  const MapSeg* segs = nullptr;
  int ns = 0;
  int focus = -1;  // índice em pts, ou -1
  bool haveMe = false;
  double myLat = 0, myLon = 0;
  bool haveCenter = false;  // centro dado (sem GPS: onde houver dados)
  double cLat = 0, cLon = 0;
};
// Camada por baixo dos nós (a Cobertura desenha aqui as amostras).
typedef std::function<bool(double, double, int&, int&)> MapProj;
static void (*mapOverlay)(const MapProj& proj) = nullptr;

// Deslocado com o dedo: o centro fica onde o deixaram até '0' (ou "centrar").
static bool mapFree = false;
static double mapFreeLat = 0, mapFreeLon = 0;
// O que foi desenhado da última vez (para converter píxeis em graus).
static int mapLastZ = -1;  // 0 = radar
static float mapLastKmpp = 0;
static double mapLastLat = 0, mapLastLon = 0;

// Centro do mapa: a nossa posição; com um nó escolhido, o meio entre os dois.
static bool mapCenter(const MapScene& s, double& lat, double& lon) {
  if (s.haveCenter) { lat = s.cLat; lon = s.cLon; return true; }
  const MapPt* f = s.focus >= 0 ? &s.pts[s.focus] : nullptr;
  if (s.haveMe && f) { lat = (s.myLat + f->lat) / 2; lon = (s.myLon + f->lon) / 2; return true; }
  if (s.haveMe) { lat = s.myLat; lon = s.myLon; return true; }
  if (f) { lat = f->lat; lon = f->lon; return true; }
  if (!s.n) return false;
  lat = lon = 0;
  for (int i = 0; i < s.n; i++) { lat += s.pts[i].lat; lon += s.pts[i].lon; }
  lat /= s.n;
  lon /= s.n;
  return true;
}

// Há mosaico deste zoom no centro? (os mapas podem ter mais detalhe só numa
// região, p. ex. Europa até z7 e Portugal até z14). Guarda a última resposta.
static bool tileAt(int z, double lat, double lon) {
  static uint32_t cx[19], cy[19];
  static int8_t known[19];  // 0 desconhecido, 1 há, -1 não há
  double px, py;
  mercator(lat, lon, z, px, py);
  const uint32_t x = uint32_t(px / 256), y = uint32_t(py / 256);
  if (known[z] && cx[z] == x && cy[z] == y) return known[z] > 0;
  if (tilenet::active()) return true;  // o que faltar descarrega-se
  char p[48];
  snprintf(p, sizeof(p), MD_TILES_DIR "/%d/%u/%u.png", z, unsigned(x), unsigned(y));
  bool ok = storage::exists(p);
  if (!ok) {
    snprintf(p, sizeof(p), MD_MAPS_DIR "/%d/%u/%u.jpg", z, unsigned(x), unsigned(y));
    ok = storage::exists(p);
  }
  if (!ok) {
    snprintf(p, sizeof(p), MD_MAPS_DIR "/%d/%u/%u.png", z, unsigned(x), unsigned(y));
    ok = storage::exists(p);
  }
  cx[z] = x;
  cy[z] = y;
  known[z] = ok ? 1 : -1;
  return ok;
}

static int autoZoom(const MapScene& s, double clat, double clon) {
  const MapPt* f = s.focus >= 0 ? &s.pts[s.focus] : nullptr;
  int best = -1;
  const uint32_t zooms = mapZooms();
  for (int z = MAP_AUTO_MAX_Z; z >= 1; z--) {
    if (!(zooms & (1UL << z))) continue;
    if (!tileAt(z, clat, clon)) continue;  // sem mosaico aqui: um zoom mais largo
    if (best < 0) best = z;
    double cx, cy;
    mercator(clat, clon, z, cx, cy);
    auto inside = [&](double la, double lo) {
      double x, y;
      mercator(la, lo, z, x, y);
      return fabs(x - cx) < W / 2 - 24 && fabs(y - cy) < (MAP_BOTTOM - MAP_TOP) / 2 - 30;
    };
    bool fits = true;
    if (f) {
      fits = inside(f->lat, f->lon) && (!s.haveMe || inside(s.myLat, s.myLon));
      for (int i = 0; i < s.ns && fits; i++)  // e a rota até lá (traceroute, caminho)
        if (s.segs[i].thick) fits = inside(s.segs[i].la1, s.segs[i].lo1) && inside(s.segs[i].la2, s.segs[i].lo2);
    } else {
      // sem nó escolhido: que caibam os nós a menos de 15 km
      for (int i = 0; i < s.n && fits; i++) {
        if (haversineKm(clat, clon, s.pts[i].lat, s.pts[i].lon) > 15) continue;
        fits = inside(s.pts[i].lat, s.pts[i].lon);
      }
    }
    if (fits) return z;
    best = z;
  }
  return best;
}

// Cartão do nó escolhido, no canto superior esquerdo.
static void mapCard(uint32_t id, const char* shortName, const char* title, const char* sub) {
  char fl[64];
  const int y = MAP_TOP + 5;
  fit(title, 120, fl, sizeof(fl), F_BOLD);
  int w = max(txtW(fl, F_BOLD), txtW(sub, F_SMALL)) + 58;
  cv.fillRoundRect(5, y, w, 30, 7, C_PANEL);
  cv.drawRoundRect(5, y, w, 30, 7, C_LINE);
  badge(10, y + 7, shortName, nodeColor(id), 38, 16);
  txt(53, y + 3, fl, C_TEXT, F_BOLD);
  txt(53, y + 17, sub, C_DIM, F_SMALL);
}

// "4.8 km · NE 38° · " (se houver as duas posições) + idade.
static void distBearingAge(bool haveMe, double myLat, double myLon, bool hasPos, double lat, double lon, uint32_t ageMs,
                           char* buf, size_t cap) {
  char a[16];
  buf[0] = 0;
  if (hasPos && haveMe) {
    static const char* cp[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
    static const char* cpEn[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    double brg = bearingDeg(myLat, myLon, lat, lon);
    fmtDist(haversineKm(myLat, myLon, lat, lon), a, sizeof(a));
    snprintf(buf, cap, "%s \xC2\xB7 %s %.0f\xC2\xB0 \xC2\xB7 ", a, (langEn ? cpEn : cp)[int((brg + 22.5) / 45) % 8], brg);
  }
  fmtAge(ageMs, a, sizeof(a));
  snprintf(buf + strlen(buf), cap - strlen(buf), "%s", a);
}

static void drawMapPins(const MapScene& s, const std::function<bool(double, double, int&, int&)>& proj, int& offscreen,
                        bool dots) {
  offscreen = 0;
  if (mapOverlay) mapOverlay(proj);
  // desvio perpendicular à linha, à direita de quem vai: a ida e a volta (sentidos
  // opostos) ficam uma de cada lado, cada uma com o seu SNR
  auto shift = [](int& x1, int& y1, int& x2, int& y2, float px) {
    const float dx = float(x2 - x1), dy = float(y2 - y1), len = sqrtf(dx * dx + dy * dy);
    if (len < 1 || px == 0) return;
    const int ox = int(lroundf(-dy / len * px)), oy = int(lroundf(dx / len * px));
    x1 += ox; x2 += ox; y1 += oy; y2 += oy;
  };
  for (int i = 0; i < s.ns; i++) {
    const MapSeg& g = s.segs[i];
    int x1, y1, x2, y2;
    proj(g.la1, g.lo1, x1, y1);
    proj(g.la2, g.lo2, x2, y2);
    shift(x1, y1, x2, y2, g.side);
    if (g.dashed) {
      const int steps = max(abs(x2 - x1), abs(y2 - y1)) / 4 + 1;
      for (int k = 0; k < steps; k += 2) {
        const float t0 = float(k) / steps, t1 = float(k + 1) / steps;
        const int ax = x1 + int((x2 - x1) * t0), ay = y1 + int((y2 - y1) * t0);
        const int bx = x1 + int((x2 - x1) * t1), by = y1 + int((y2 - y1) * t1);
        cv.drawLine(ax, ay, bx, by, g.color);
        if (g.thick) cv.drawLine(ax + 1, ay, bx + 1, by, g.color);
      }
    } else {
      cv.drawLine(x1, y1, x2, y2, g.color);
      if (g.thick) {
        cv.drawLine(x1 + 1, y1, x2 + 1, y2, g.color);
        cv.drawLine(x1, y1 + 1, x2, y2 + 1, g.color);
      }
    }
  }
  // SNR de cada salto, a meio da linha (a ida um pouco acima, a volta abaixo)
  for (int i = 0; i < s.ns; i++) {
    const MapSeg& g = s.segs[i];
    if (!g.label[0]) continue;
    int x1, y1, x2, y2;
    proj(g.la1, g.lo1, x1, y1);
    proj(g.la2, g.lo2, x2, y2);
    if (abs(x2 - x1) + abs(y2 - y1) < 40) continue;  // curta demais: o rótulo tapava os nós
    const int w = txtW(g.label, F_SMALL) + 6;
    int ax = x1, ay = y1, bx = x2, by = y2;
    shift(ax, ay, bx, by, g.side * 6.0f);  // do lado da sua linha
    const int mx = (ax + bx) / 2, my = (ay + by) / 2;
    cv.fillRoundRect(mx - w / 2, my - 7, w, 13, 4, C_BG);
    cv.drawRoundRect(mx - w / 2, my - 7, w, 13, 4, g.color);
    txt(mx, my, g.label, C_TEXT, F_SMALL, textdatum_t::middle_center);
  }
  // linha tracejada até ao nó escolhido
  if (s.focus >= 0 && s.haveMe) {
    int x1, y1, x2, y2;
    proj(s.myLat, s.myLon, x1, y1);
    proj(s.pts[s.focus].lat, s.pts[s.focus].lon, x2, y2);
    const int steps = max(abs(x2 - x1), abs(y2 - y1)) / 3 + 1;
    for (int k = 0; k < steps; k += 2) {
      float t0 = float(k) / steps, t1 = float(k + 1) / steps;
      cv.drawLine(x1 + int((x2 - x1) * t0), y1 + int((y2 - y1) * t0), x1 + int((x2 - x1) * t1),
                  y1 + int((y2 - y1) * t1), C_ACCENT);
    }
  }
  // nós: primeiro os marcadores, depois os rótulos (o escolhido primeiro);
  // um rótulo que ficaria por cima de outro é omitido e fica só o marcador.
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < s.n; i++) {
      const MapPt& p = s.pts[i];
      if ((pass == 1) != p.focus) continue;
      int x, y;
      if (!proj(p.lat, p.lon, x, y)) { offscreen++; continue; }
      if (dots) hitAdd(x - 12, y - 12, 24, 24, HK_PIN, i);
      else hitAdd(x - 12, y - 30, 24, 34, HK_PIN, i);
      if (dots) {
        cv.fillCircle(x, y, 5, C_BG);
        cv.fillCircle(x, y, 4, p.color);
      } else {
        icPin(x, y, p.color);
      }
    }
  struct Box { int16_t x0, y0, x1, y1; };
  Box boxes[32];
  int nb = 0;
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < s.n; i++) {
      const MapPt& p = s.pts[i];
      if ((pass == 0) != p.focus) continue;
      int x, y;
      if (!proj(p.lat, p.lon, x, y)) continue;
      char lab[12];
      displayText(p.label, lab, sizeof(lab));
      const int w = txtW(lab, F_SMALLB) + 10;
      Box b = dots ? Box{int16_t(x + 7), int16_t(y - 7), int16_t(x + 7 + w), int16_t(y + 8)}
                   : Box{int16_t(x - w / 2), int16_t(y - 31), int16_t(x + w / 2), int16_t(y - 16)};
      bool hit = false;
      for (int k = 0; k < nb && !hit; k++)
        hit = b.x0 < boxes[k].x1 && b.x1 > boxes[k].x0 && b.y0 < boxes[k].y1 && b.y1 > boxes[k].y0;
      if (hit && !p.focus) continue;
      if (nb < 32) boxes[nb++] = b;
      cv.fillRoundRect(b.x0, b.y0, w, 15, 4, p.focus ? C_ACCENT : C_BG);
      cv.drawRoundRect(b.x0, b.y0, w, 15, 4, p.color);
      txt(b.x0 + w / 2, b.y0 + 8, lab, p.focus ? C_BG : C_TEXT, F_SMALLB, textdatum_t::middle_center);
    }
  // nó local: ponto azul com halo
  if (s.haveMe) {
    int x, y;
    if (proj(s.myLat, s.myLon, x, y)) {
      cv.fillCircle(x, y, 10, C_BLUE_D);
      cv.fillCircle(x, y, 6, C_TEXT);
      cv.fillCircle(x, y, 4, C_BLUE);
    }
  }
}

static void drawRadar(const MapScene& s, double clat, double clon, float kmPerPx) {
  const int cx = W / 2, cy = (MAP_TOP + MAP_BOTTOM) / 2 + 4;
  const int radiusPx = (MAP_BOTTOM - MAP_TOP) / 2 - 8;
  const double kx = 111.32 * cos(clat * M_PI / 180.0), ky = 110.57;
  double maxKm = 0.5;
  for (int i = 0; i < s.n; i++) {
    double km = haversineKm(clat, clon, s.pts[i].lat, s.pts[i].lon);
    if (km < 80 && km > maxKm) maxKm = km;
  }
  float kmpp = kmPerPx > 0 ? kmPerPx : float(maxKm * 1.15 / radiusPx);
  mapLastKmpp = kmpp;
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
      s,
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
  if (tilenet::active()) {
    char b[48];
    snprintf(b, sizeof(b), "radar \xC2\xB7 %s", tilenet::stateText(langEn));
    pill(8, MAP_BOTTOM - 21, b, C_DIM, C_PANEL);
  } else {
    pill(8, MAP_BOTTOM - 21, L("radar \xC2\xB7 sem mapa no SD", "radar \xC2\xB7 no SD map"), C_DIM, C_PANEL);
  }
}

// Desenha mosaicos (se houver) ou radar. false = ninguém tem posição.
static bool drawMapScene(const MapScene& s, int& mapZoom, float kmPerPx) {
  {  // mosaicos que o mapa online acabou de descarregar: gravados, voltam a ler-se
    int nz;
    uint32_t nx, ny;
    for (int k = 0; k < 2 && tilenet::poll(nz, nx, ny); k++) forgetTile(nz, nx, ny);
  }
  const uint32_t zooms = mapZooms();
  double clat, clon;
  mapLastZ = -1;
  if (mapFree) {
    clat = mapFreeLat;
    clon = mapFreeLon;
  } else if (!mapCenter(s, clat, clon)) {
    txt(W / 2, 96, L("Nenhum n\xC3\xB3 com posi\xC3\xA7\xC3\xA3o.", "No node has a position."), C_DIM, F_BODY,
        textdatum_t::top_center);
    txt(W / 2, 116, L("Espera pelo GPS ou por posi\xC3\xA7\xC3\xB5" "es da rede.", "Wait for GPS or mesh positions."), C_FAINT,
        F_SMALL, textdatum_t::top_center);
    return false;
  }
  int z = 0;
  if (zooms) {
    z = mapZoom && (zooms & (1UL << mapZoom)) ? mapZoom : autoZoom(s, clat, clon);
    if (mapZoom && !(zooms & (1UL << mapZoom))) mapZoom = 0;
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
          s,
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
      char zb[48];
      snprintf(zb, sizeof(zb), "zoom %d%s", z, mapZoom ? "" : " auto");
      const tilenet::State ns = tilenet::state();
      if (ns != tilenet::ST_OFF && ns != tilenet::ST_IDLE) {  // a descarregar, sem Wi-Fi…
        const size_t l = strlen(zb);
        snprintf(zb + l, sizeof(zb) - l, " \xC2\xB7 %s", tilenet::stateText(langEn));
      }
      pill(6, MAP_BOTTOM - 20, zb, ns == tilenet::ST_NO_WIFI || ns == tilenet::ST_ERROR ? C_ORANGE : C_DIM, C_PANEL);
      txt(W - 4, MAP_BOTTOM - 2, "\xC2\xA9 OpenStreetMap", C_FAINT, F_SMALL, textdatum_t::bottom_right);
    }
    cv.clearClipRect();
  }
  if (!drewTiles) {
    cv.fillRect(0, MAP_TOP, W, MAP_BOTTOM - MAP_TOP, C_BG);
    drawRadar(s, clat, clon, kmPerPx);
  }
  mapLastZ = drewTiles ? z : 0;
  mapLastLat = clat;
  mapLastLon = clon;
  if (touchUi) {  // botões para o dedo: zoom e voltar a centrar
    const int bx = W - 34, by = (MAP_TOP + MAP_BOTTOM) / 2 - 30;
    for (int k = 0; k < 2; k++) {
      const int yy = by + k * 34;
      cv.fillRoundRect(bx, yy, 28, 28, 8, C_PANEL);
      cv.drawRoundRect(bx, yy, 28, 28, 8, C_LINE);
      cv.fillRect(bx + 8, yy + 13, 12, 2, C_TEXT);
      if (k == 0) cv.fillRect(bx + 13, yy + 8, 2, 12, C_TEXT);
      hitAdd(bx, yy, 28, 28, HK_KEY, 0x100 + (k == 0 ? IN_UP : IN_DOWN));
    }
    if (mapFree) {
      const char* c = L("centrar", "recenter");
      const int pw = txtW(c, F_SMALL) + 12;
      pill(W - 6 - pw, by + 72, c, C_ACCENT, C_ACCENT_D);
      hitAdd(W - 10 - pw, by + 68, pw + 8, 22, HK_KEY, '0');
    }
  }
  return true;
}

// Arrastar o mapa: fixa o zoom (ou a escala do radar) e muda o centro.
static void mapPanBy(int dx, int dy, int& mapZoom, float& kmPerPx) {
  if (mapLastZ < 0) return;
  double lat = mapLastLat, lon = mapLastLon;
  if (mapLastZ > 0) {
    mapZoom = mapLastZ;
    double px, py;
    mercator(lat, lon, mapLastZ, px, py);
    px -= dx;
    py -= dy;
    const double n = 256.0 * double(1UL << mapLastZ);
    lon = px / n * 360.0 - 180.0;
    lat = atan(sinh(M_PI * (1 - 2 * py / n))) * 180.0 / M_PI;
  } else {
    if (kmPerPx <= 0) kmPerPx = mapLastKmpp;
    const double kx = 111.32 * cos(lat * M_PI / 180.0);
    lon -= dx * kmPerPx / kx;
    lat += dy * kmPerPx / 110.57;
  }
  mapFree = true;
  mapFreeLat = mapLastLat = lat;
  mapFreeLon = mapLastLon = lon;
}

// ↑↓ zoom (mosaicos: zooms que existem no cartão; radar: escala), '0' automático.
static bool handleMapZoom(const MapScene& s, const InputEvent& ev, int& mapZoom, float& kmPerPx) {
  const uint32_t zooms = mapZooms();
  if (zooms && (ev.kind == IN_UP || ev.kind == IN_DOWN)) {
    double clat, clon;
    int z = mapZoom;
    if (!z && mapCenter(s, clat, clon)) z = autoZoom(s, clat, clon);
    const int d = ev.kind == IN_UP ? 1 : -1;
    for (int k = z + d; k >= 1 && k <= 18; k += d)
      if (zooms & (1UL << k)) { mapZoom = k; break; }
    return true;
  }
  const int radiusPx = (BOTTOM - TOP) / 2 - 8;
  bool used = true;
  if (kmPerPx <= 0 && (ev.kind == IN_UP || ev.kind == IN_DOWN)) kmPerPx = 10.0f / radiusPx;
  if (ev.kind == IN_UP) kmPerPx /= 1.5f;
  else if (ev.kind == IN_DOWN) kmPerPx *= 1.5f;
  else if (ev.kind == IN_KEY && ev.key == '0') { kmPerPx = 0; mapZoom = 0; mapFree = false; }
  else used = false;
  if (kmPerPx > 0 && kmPerPx < 0.0005f) kmPerPx = 0.0005f;
  return used;
}

// ── bússola (Navegação) ─────────────────────────────────────────────────────
static void drawCompass(int cx, int cy, int R, float up) {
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
    txt(x, y + 1, (langEn ? ptsEn : pts)[i], i == 0 ? C_RED : C_DIM, i == 0 ? F_BOLD : F_SMALL, textdatum_t::middle_center);
  }
}

// Com o norte em cima: o nosso rumo, um triângulo na borda da bússola.
static void drawCourseMark(int cx, int cy, int R, float relDeg) {
  const float a = relDeg * float(M_PI) / 180.0f;
  const float s = sinf(a), c = cosf(a);
  const int tx = cx + int(s * (R - 3)), ty = cy - int(c * (R - 3));
  const int bx = cx + int(s * (R - 15)), by = cy - int(c * (R - 15));
  const int lx = bx + int(c * 6), ly = by + int(s * 6), rx = bx - int(c * 6), ry = by - int(s * 6);
  cv.fillTriangle(tx, ty, lx, ly, rx, ry, C_GOLD);
}

static void drawNeedle(int cx, int cy, int R, float relDeg, uint16_t col) {
  float a = relDeg * float(M_PI) / 180.0f;
  int tx = cx + int(sinf(a) * (R - 24)), ty = cy - int(cosf(a) * (R - 24));
  int lx = cx + int(cosf(a) * 9), ly = cy + int(sinf(a) * 9);
  int rx = cx - int(cosf(a) * 9), ry = cy - int(sinf(a) * 9);
  int bx = cx - int(sinf(a) * (R - 42)), by = cy + int(cosf(a) * (R - 42));
  cv.fillTriangle(bx, by, lx, ly, rx, ry, C_LINE);
  cv.fillTriangle(tx, ty, lx, ly, rx, ry, col);
  cv.fillCircle(cx, cy, 5, C_TEXT);
  cv.fillCircle(cx, cy, 2, C_BG);
}

// Distância grande + rumo. Devolve o y seguinte.
static int drawDistance(int x0, int y, double km, double brg, uint16_t col) {
  char num[16], unit[8], buf[48];
  if (km < 1) { snprintf(num, sizeof(num), "%.0f", km * 1000); snprintf(unit, sizeof(unit), "m"); }
  else if (km < 100) { snprintf(num, sizeof(num), "%.1f", km); snprintf(unit, sizeof(unit), "km"); }
  else { snprintf(num, sizeof(num), "%.0f", km); snprintf(unit, sizeof(unit), "km"); }
  txt(x0, y, num, C_TEXT, F_BIG);
  txt(x0 + txtW(num, F_BIG) + 4, y + 18, unit, C_DIM, F_TITLE);
  y += 42;
  static const char* cp[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
  static const char* cpEn[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  snprintf(buf, sizeof(buf), "%s %.0f\xC2\xB0 %s", L("Rumo", "Bearing"), brg, (langEn ? cpEn : cp)[int((brg + 22.5) / 45) % 8]);
  txt(x0, y, buf, col, F_BOLD);
  return y + 17;
}

// Cartão com o estado do nosso GPS.
static void gpsCard(int x0, int gy) {
  const GpsState& g = gps::state();
  char buf[64];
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
}

// ── conversa ────────────────────────────────────────────────────────────────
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

// Um balão. O texto, a linha de baixo (hora, estado ou sinal) e opcionalmente
// uma citação (resposta) e o rótulo de quem escreveu.
struct Bubble {
  const char* text = "";
  bool mine = false;
  char meta[96] = "";
  uint16_t metaColor = C_DIM;
  int checks = 0;       // 0, 1 (retransmitida) ou 2 (entregue)
  bool hasQuote = false;
  char quote[140] = "";
  bool showBadge = false;
  uint32_t badgeId = 0;
  char badgeText[12] = "";
  bool highlight = false;  // contorno dourado (a mensagem a que se responde)
  uint32_t epoch = 0;
};

// A conversa rola ao píxel, como as listas, mas conta-se de baixo: pos = 0 é a
// mensagem mais recente encostada à caixa de escrita. As alturas medem-se uma
// vez por mensagem e só até onde já se rolou (podem ser centenas).
struct BubbleH { uint32_t key; int16_t h, row; };  // row: com o intervalo e o dia
static constexpr int BUBBLE_CACHE = 800;
static BubbleH* bubbleH = nullptr;
static int bubbleN = 0;       // medidas: as [0, bubbleN) mais recentes

static bool bubbleAlloc() {
  if (bubbleH) return true;
#ifdef ESP_PLATFORM
  bubbleH = static_cast<BubbleH*>(heap_caps_malloc(sizeof(BubbleH) * BUBBLE_CACHE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
  bubbleH = static_cast<BubbleH*>(malloc(sizeof(BubbleH) * BUBBLE_CACHE));
#endif
  return bubbleH != nullptr;
}
// Conversa aberta: começa no fim, sem deslizar desde onde a outra ficou.
static void chatReset(int* sel) {
  Scroll& s = scrollOf(sel);
  s.pos = s.vel = 0;
  s.free = s.held = false;
  s.rest = true;
  bubbleN = 0;
}
// Mensagem enviada: desliza até ao fim.
static void chatToEnd(int* sel) {
  Scroll& s = scrollOf(sel);
  s.vel = 0;
  s.free = s.held = false;
  *sel = -1;
}
// A mensagem mais recente que se vê (pelo menos metade) com `px` rolados.
static int bubbleAt(int px) {
  int acc = 0;
  for (int k = 0; k < bubbleN; k++) {
    if (acc + bubbleH[k].h / 2 >= px) return k;
    acc += bubbleH[k].row;
  }
  return bubbleN ? bubbleN - 1 : 0;
}

// Balões de baixo para cima; get(k) devolve o k-ésimo mais recente e id(k) o
// que o identifica (e a hora), sem formatar nada.
static void drawBubbles(int n, int& sel, int areaTop, int bottom, const std::function<uint32_t(int, uint32_t&)>& id,
                        const std::function<void(int, Bubble&)>& get) {
  static constexpr int GAP = 6, DAY_H = 16, PAD = 2;
  static constexpr int UNKNOWN = 1 << 24;  // ainda não se mediu até à mais antiga
  Scroll& s = scrollOf(&sel);
  const int viewH = bottom - areaTop;
  char lines[8][120], f[160];
  if (n > BUBBLE_CACHE) n = BUBBLE_CACHE;
  if (!bubbleAlloc()) n = 0;
  Bubble m;
  uint32_t ep = 0;
  auto measure = [&](int k) {
    m = Bubble();
    get(k, m);
    return int16_t(6 + (m.hasQuote ? 17 : 0) + wrap(m.text, 214, lines, 8, F_BODY) * 15 + 15);
  };
  // dia a escrever por cima da mensagem k (-1 = nenhum)
  auto dayAbove = [&](int k) -> int32_t {
    uint32_t e0 = 0, e1 = 0;
    id(k, e0);
    const int32_t d0 = dayOf(e0);
    if (k + 1 >= n) return d0;
    id(k + 1, e1);
    const int32_t d1 = dayOf(e1);
    return d0 >= 0 && d1 >= 0 && d0 != d1 ? d0 : -1;
  };
  auto rowH = [&](int k) { return int(bubbleH[k].row = int16_t(bubbleH[k].h + GAP + (dayAbove(k) >= 0 ? DAY_H : 0))); };

  // Chegaram mensagens: as medidas, a escolha e o que se está a ler não mudam de sítio.
  if (bubbleN && n) {
    int shift = 0;
    while (shift < n && id(shift, ep) != bubbleH[0].key) shift++;
    if (shift == n) {
      bubbleN = 0;  // outra conversa, ou apagada
    } else if (shift) {
      if (bubbleN > BUBBLE_CACHE - shift) bubbleN = BUBBLE_CACHE - shift;
      memmove(bubbleH + shift, bubbleH, sizeof(BubbleH) * size_t(bubbleN));
      bubbleN += shift;
      int added = 0;
      for (int k = 0; k < shift; k++) {
        bubbleH[k].h = measure(k);
        bubbleH[k].key = id(k, ep);
        added += rowH(k);
      }
      if (sel >= 0) sel += shift;
      s.pos += float(added);  // sem nada escolhido nem rolado, desliza a partir daqui
      if (sel < 0 && !s.free && s.pos > viewH) s.pos = float(viewH);
    }
  }
  if (bubbleN > n) bubbleN = n;
  if (sel >= n) sel = n - 1;

  int known = PAD;  // altura das já medidas
  for (int k = 0; k < bubbleN; k++) known += rowH(k);
  auto measureTo = [&](int px) {
    while (bubbleN < n && known < px) {
      bubbleH[bubbleN].h = measure(bubbleN);
      bubbleH[bubbleN].key = id(bubbleN, ep);
      known += rowH(bubbleN++);
    }
    return bubbleN < n ? UNKNOWN : known > viewH ? known - viewH : 0;
  };
  const float dt = scrollDt(s);
  int maxPos;
  if (s.free) {
    sel = -1;
    maxPos = measureTo(int(s.pos) + viewH + 1);
    scrollFling(s, dt, maxPos);
    maxPos = measureTo(int(s.pos) + viewH + 1);
    if (s.pos > maxPos) { s.pos = float(maxPos); s.vel = 0; s.rest = true; }
    if (!s.held && s.vel == 0 && s.pos < 1) { s.pos = 0; s.free = false; }  // voltou ao fim
  } else {
    // a escolhida fica em baixo, junto à caixa de escrita
    int target = 0;
    for (int k = 0; k < sel; k++) {
      if (k >= bubbleN) measureTo(known + 1);
      target += rowH(k);
    }
    maxPos = measureTo(max(target, int(s.pos)) + viewH + 1);
    scrollEase(s, dt, float(target), maxPos);
  }
  if (!s.rest) uiAnim = true;

  static int noTop = 0;
  scrollArea(s, sel, &noTop, areaTop, bottom, 0, 1, n, maxPos > 32767 ? 32767 : maxPos, bubbleAt);
  scrollAreas[nScrollAreas - 1].chat = true;

  int y = bottom - PAD + int(lroundf(s.pos));
  for (int k = 0; k < bubbleN && y > areaTop; k++) {
    const int bh = bubbleH[k].h;
    const int32_t day = dayAbove(k);
    y -= bh;
    if (y < bottom) {
      m = Bubble();
      get(k, m);
      const int maxW = 214;
      const int nl = wrap(m.text, maxW, lines, 8, F_BODY);
      int bw = 0;
      for (int i = 0; i < nl; i++) bw = max(bw, txtW(lines[i], F_BODY));
      bw = max(bw, txtW(m.meta, F_SMALL) + (m.checks ? 16 : 0));
      if (m.hasQuote) bw = max(bw, min(maxW, txtW(m.quote, F_SMALL) + 8));
      bw += 16;
      const int bx = m.mine ? W - 6 - bw : 44;
      if (m.showBadge) badge(4, y + bh - 17, m.badgeText, nodeColor(m.badgeId), 36, 16);
      cv.fillRoundRect(bx, y, bw, bh, 9, m.mine ? C_MINE : C_PANEL2);
      if (k == sel) cv.drawRoundRect(bx, y, bw, bh, 9, C_ACCENT);
      if (m.highlight) cv.drawRoundRect(bx - 1, y - 1, bw + 2, bh + 2, 10, C_GOLD);
      int ty = y + 4;
      if (m.hasQuote) {
        cv.fillRoundRect(bx + 7, ty + 1, 2, 13, 1, C_ACCENT);
        fit(m.quote, bw - 22, f, sizeof(f), F_SMALL);
        txt(bx + 13, ty, f, C_DIM, F_SMALL);
        ty += 17;
      }
      for (int i = 0; i < nl; i++, ty += 15) txt(bx + 8, ty, lines[i], C_TEXT, F_BODY);
      txt(bx + 8, ty, m.meta, m.metaColor, F_SMALL);
      if (m.checks) icCheck(bx + 8 + txtW(m.meta, F_SMALL) + 4, ty + 3, C_ACCENT, m.checks == 2);
    }
    y -= GAP;
    if (day >= 0) {  // separador de dia entre esta e a anterior (mais antiga)
      if (y - 12 < bottom) daySeparator(y - 6, day);
      y -= DAY_H;
    }
  }
  // barra: com mensagens por medir, a altura total é estimada pela média
  ScrollRows r{};
  r.s = &s;
  r.y0 = areaTop;
  r.y1 = bottom;
  const int total = bubbleN ? int(long(known) * n / bubbleN) : 0;
  r.maxPos = total > viewH ? total - viewH : 0;
  r.off = r.maxPos - int(lroundf(s.pos));
  if (r.off < 0) r.off = 0;
  scrollEnd(r);
  if (!n) {
    txt(W / 2, 96, L("Sem mensagens ainda.", "No messages yet."), C_DIM, F_BODY, textdatum_t::top_center);
    txt(W / 2, 114, L("Escreve e carrega Enter.", "Type and press Enter."), C_FAINT, F_SMALL, textdatum_t::top_center);
  }
}

// Caixa de escrita no fundo; replyLine (opcional) fica por cima, a dourado.
static void composeBox(int bottom, const char* compose, const char* replyLine, size_t maxBytes) {
  char buf[160], f[160];
  int cy = bottom + 2;
  chatTyping = compose[0] != 0;
  if (replyLine) {
    cv.fillRoundRect(10, cy + 1, 2, 11, 1, C_GOLD);
    fit(replyLine, W - 30, f, sizeof(f), F_SMALL);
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
  snprintf(buf, sizeof(buf), "%u/%u", unsigned(strlen(compose)), unsigned(maxBytes));
  txt(W - 14, cy + 11, buf, strlen(compose) > maxBytes ? C_RED : C_FAINT, F_SMALL, textdatum_t::middle_right);
}
// ── toque ───────────────────────────────────────────────────────────────────
// Grelha dos separadores: aparece ao tocar no título.
static void drawTabGrid(int tabs, int cur, const char* (*name)(int)) {
  cv.fillRect(0, TOP, W, H - TOP, C_BG);
  const int cols = 3, rows = (tabs + cols - 1) / cols, gap = 6;
  const int gw = (W - 12 - gap * (cols - 1)) / cols, gh = (BOTTOM - TOP - 12 - gap * (rows - 1)) / rows;
  char n[4];
  for (int i = 0; i < tabs; i++) {
    const int x = 6 + (i % cols) * (gw + gap), y = TOP + 6 + (i / cols) * (gh + gap);
    cv.fillRoundRect(x, y, gw, gh, 9, i == cur ? C_ACCENT_D : C_PANEL);
    cv.drawRoundRect(x, y, gw, gh, 9, i == cur ? C_ACCENT : C_LINE);
    snprintf(n, sizeof(n), "%d", (i + 1) % 10);  // o 10.º é a tecla 0
    txt(x + 8, y + 6, n, C_FAINT, F_SMALLB);
    char f[40];
    fit(name(i), gw - 10, f, sizeof(f), F_BOLD);
    txt(x + gw / 2, y + gh / 2 + 2, f, i == cur ? C_ACCENT : C_TEXT, F_BOLD, textdatum_t::middle_center);
    hitAdd(x, y, gw, gh, HK_TAB, i);
  }
}

// O que cada interface sabe fazer; o resto é comum.
struct TouchHooks {
  void (*key)(const InputEvent&);  // como se viesse do teclado / trackball
  void (*setTab)(int);
  void (*back)();
  bool (*onMap)();
  void (*mapPin)(int idx);            // tocou num nó do mapa
  void (*mapPan)(int dx, int dy);
  void (*longPress)(const Hit* h);    // opcional
};

static GestureDetector gestures;
enum DragMode : uint8_t { DM_NONE, DM_PAN, DM_ADJ, DM_SCROLL, DM_HSWIPE, DM_PIXEL };
static DragMode dragMode = DM_NONE;
static int dragAcc = 0;
static Scroll* dragScroll = nullptr;  // DM_PIXEL: a lista que segue o dedo
static int dragMax = 0;
static int dragDir = -1;              // conversa: +1 (conta-se de baixo)
static float dragVel = 0;             // px/s, para a inércia ao largar
static uint32_t dragMs = 0;
static bool swallowTap = false;       // o toque parou uma lista a deslizar
static float pinchAcc = 1;

static void sendKind(const TouchHooks& h, InputKind k) {
  InputEvent e;
  e.kind = k;
  h.key(e);
}
static void sendKey(const TouchHooks& h, char c) {
  InputEvent e;
  e.kind = IN_KEY;
  e.key = c;
  h.key(e);
}

static void touchTap(const TouchHooks& h, const Gesture& g) {
  if (swallowTap) { swallowTap = false; return; }  // só parou a lista
  // um toque fecha o aviso de baixo; no próprio aviso não faz mais nada
  if (toastText[0] && toastBox[2]) {
    const bool inside = g.x >= toastBox[0] && g.x < toastBox[0] + toastBox[2] && g.y >= toastBox[1] - 4 &&
                        g.y < toastBox[1] + toastBox[3] + 4;
    toastText[0] = 0;
    toastBox[2] = 0;
    if (inside) return;
  }
  const Hit* hit = hitAt(g.x, g.y);
  if (tabGrid) {
    tabGrid = false;
    if (hit && hit->kind == HK_TAB) h.setTab(hit->value);
    return;
  }
  if (!hit) return;
  if (editing && hit->kind == HK_ROW && *hit->sel != hit->value) return;  // a escrever: só ‹ ou Enter
  switch (hit->kind) {
    case HK_GRID: tabGrid = true; break;
    case HK_HELP: helpOpen = !helpOpen; break;
    case HK_BACK: h.back(); break;
    case HK_TAB: h.setTab(hit->value); break;
    case HK_KEY:
      if (hit->value >= 0x100) sendKind(h, InputKind(hit->value - 0x100));
      else sendKey(h, char(hit->value));
      break;
    case HK_PIN: h.mapPin(hit->value); break;
    case HK_ROW:
      if (const ScrollArea* a = scrollAreaOf(hit->sel); a && a->s->free) {
        // lista solta: o toque escolhe a linha (e abre logo as que abrem ao toque)
        scrollPin(*a, hit->value, true);
        adjusting = false;
        if (hit->flags & HF_DIRECT) sendKind(h, IN_CLICK);
        break;
      }
      if (*hit->sel != hit->value) {
        *hit->sel = hit->value;
        adjusting = false;
        if (hit->flags & HF_DIRECT) sendKind(h, IN_CLICK);
      } else if (hit->flags & HF_CYCLE) {
        touchAdjust = true;  // tocar numa lista já seleccionada avança (gesto deliberado)
        sendKind(h, IN_RIGHT);
        touchAdjust = false;
      } else {
        sendKind(h, IN_CLICK);
      }
      break;
  }
}

// A ajuda aberta: qualquer gesto, em qualquer sítio, só a fecha (até levantar o dedo).
static bool helpSwallow = false;

static void touchGesture(const TouchHooks& h, const Gesture& g) {
  if (helpOpen) {
    helpOpen = false;
    helpSwallow = true;
    dragMode = DM_NONE;
    return;
  }
  if (helpSwallow) return;
  const bool map = h.onMap && h.onMap() && !tabGrid;
  switch (g.kind) {
    case G_TAP: touchTap(h, g); break;
    case G_DOUBLE_TAP:
      if (map && !hitAt(g.x, g.y)) sendKind(h, IN_UP);  // duplo toque no mapa: aproximar
      else touchTap(h, g);
      break;
    case G_LONG: {
      if (tabGrid) break;
      const Hit* hit = hitAt(g.x, g.y);
      if (h.longPress && hit) h.longPress(hit);
      break;
    }
    case G_DRAG:
      if (tabGrid) break;
      if (dragMode == DM_NONE) {
        const bool horiz = abs(g.dx) > abs(g.dy);
        const Hit* hit = hitAt(g.x, g.y, 0);
        dragAcc = 0;
        // No mapa o arrasto desloca-o; para mudar de separador desliza-se
        // a partir da barra de cima ou de uma das margens laterais.
        const bool edge = g.y < TOP || g.y >= BOTTOM || g.x < EDGE_PX || g.x >= W - EDGE_PX;
        const ScrollArea* sa = horiz ? nullptr : scrollAreaAt(g.y);
        if (map && !(horiz && edge)) dragMode = DM_PAN;
        else if (horiz && hit && hit->kind == HK_ROW && (hit->flags & HF_ADJ) && *hit->sel == hit->value) dragMode = DM_ADJ;
        else if (sa && (sa->maxPos > 0 || sa->chat)) {
          dragMode = DM_PIXEL;  // a lista segue o dedo, sem escolher nada
          dragScroll = sa->s;
          dragDir = sa->chat ? 1 : -1;
          dragMax = sa->chat ? 1 << 24 : sa->maxPos;  // a conversa acerta o fim ao desenhar
          dragScroll->free = true;
          dragScroll->held = true;
          dragScroll->vel = 0;
          dragVel = 0;
          dragMs = millis();
          adjusting = false;
        } else dragMode = horiz ? DM_HSWIPE : DM_SCROLL;
      }
      if (dragMode == DM_PIXEL) {
        Scroll& s = *dragScroll;
        s.pos += dragDir * g.dy;
        if (s.pos < 0) s.pos = 0;
        if (s.pos > dragMax) s.pos = float(dragMax);
        const uint32_t now = millis();
        const float dt = float(now - dragMs);
        if (dt > 0) {
          const float v = dragDir * g.dy * 1000.0f / (dt < 8 ? 8 : dt);
          dragVel = dt > 100 ? v : dragVel * 0.35f + v * 0.65f;
        }
        dragMs = now;
        s.rest = false;
      } else if (dragMode == DM_PAN) {
        h.mapPan(g.dx, g.dy);
      } else if (dragMode == DM_ADJ) {
        touchAdjust = true;  // arrastar sobre o valor ajusta-o
        for (dragAcc += g.dx; dragAcc >= 26; dragAcc -= 26) sendKind(h, IN_RIGHT);
        for (; dragAcc <= -26; dragAcc += 26) sendKind(h, IN_LEFT);
        touchAdjust = false;
      } else if (dragMode == DM_SCROLL) {
        // dedo para cima = a lista sobe = a selecção desce
        for (dragAcc += g.dy; dragAcc >= 24; dragAcc -= 24) sendKind(h, IN_UP);
        for (; dragAcc <= -24; dragAcc += 24) sendKind(h, IN_DOWN);
      }
      break;
    case G_SWIPE:
      if (dragMode == DM_PIXEL && dragScroll) {
        // largou: continua com a velocidade do dedo (parado há pouco = sem inércia)
        dragScroll->held = false;
        float v = millis() - dragMs > 80 ? 0 : dragVel;
        if (v > 4000) v = 4000;
        if (v < -4000) v = -4000;
        dragScroll->vel = fabsf(v) < 120 ? 0 : v;
        dragScroll->rest = false;
        dragScroll = nullptr;
      }
      if (dragMode == DM_HSWIPE && abs(g.dx) > 50 && abs(g.dx) > 2 * abs(g.dy))
      {
        const int nt = topTab + (g.dx < 0 ? 1 : -1);  // sem dar a volta
        if (nt >= 0 && nt < topTabs) h.setTab(nt);
      }
      dragMode = DM_NONE;
      break;
    case G_PINCH:
      if (!map) break;
      pinchAcc *= g.scale;
      if (pinchAcc > 1.35f) { sendKind(h, IN_UP); pinchAcc = 1; }
      else if (pinchAcc < 0.74f) { sendKind(h, IN_DOWN); pinchAcc = 1; }
      break;
  }
}

// Leitura do ecrã tátil → gestos → acções. Devolve true se fez alguma coisa.
static bool touchFeed(const TouchHooks& h, uint32_t now, uint8_t n, const int16_t* xs, const int16_t* ys) {
  bool any = false;
  noteUiInput();
  if (n == 0) pinchAcc = 1;
  if (n > 0 && !gestures.active()) {  // dedo pousado: pára qualquer lista a deslizar
    swallowTap = false;
    for (int i = 0; i < nScrollAreas; i++)
      if (scrollAreas[i].s->vel != 0) {
        scrollAreas[i].s->vel = 0;
        swallowTap = true;
        any = true;
      }
  }
  gestures.feed(now, n, xs, ys, [&](const Gesture& g) { touchGesture(h, g); any = true; });
  if (n == 0) helpSwallow = false;
  return any;
}
static bool touchTick(const TouchHooks& h, uint32_t now) {
  bool any = false;
  gestures.tick(now, [&](const Gesture& g) { touchGesture(h, g); any = true; });
  return any;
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
