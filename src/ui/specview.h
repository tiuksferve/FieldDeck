// specview.h — o ecrã do analisador de espectro, comum às apps.
//
// Inclui-se depois de ui/kit.h, fora do namespace (usa o mesmo ecrã, letras e
// toques do kit). Cada app diz que frequências marcar e como ligar/desligar o
// varrimento; com uma rede só (M-Powered, MeshCore) mostra também os
// indicadores do nosso canal.
#pragma once
#include <ctype.h>

#include "app/spectrum.h"
#include "hw/sound.h"

namespace ui {

struct SpecMark {
  float mhz = 0;
  float bwKHz = 0;           // largura do canal (0 = só a linha)
  uint16_t color = C_ACCENT;
  const char* label = "";    // etiqueta curta no gráfico
  char key = 0;              // tecla que salta para esta frequência
};

struct SpecDeps {
  spec::Spectrum* sp = nullptr;
  bool (*scan)(bool on) = nullptr;  // pára a rede e prepara o rádio / devolve-o
  SpecMark marks[2];
  int nMarks = 0;
  uint8_t sf = 0;                   // da nossa rede; 0 = sem indicadores do canal
  const char* paused1 = "";         // aviso antes de começar (2 linhas)
  const char* paused2 = "";
  const char* keysHint = "";        // teclas das marcas, p. ex. "M C|redes"
};

static spec::Span svSpans[2];
static int svNSpans = 0, svSpanIdx = 0;
static float svSpanFor = 0;  // frequência da 1.ª marca quando se escolheram as faixas
static int svCursor = 0;
static bool svRunning = false;
static bool svSound = false;
static uint32_t svLastTick = 0;
static uint32_t svLastSweeps = 0;
static spec::Occupancy svOcc;

static constexpr float SV_DB_TOP = -50, SV_DB_BOT = -130;  // escala do gráfico
static constexpr int SV_GX = 30, SV_GW = W - SV_GX - 4;
static constexpr int SV_GY = TOP + 22, SV_GH = 62;
static constexpr int SV_WY = SV_GY + SV_GH + 4;
static constexpr int SV_INFO_H = 26;  // faixa dos indicadores (só com uma rede)

static int svBinX(const spec::Spectrum& sp, int b) { return SV_GX + b * SV_GW / sp.span().bins; }
static int svBinW(const spec::Spectrum& sp, int b) { return svBinX(sp, b + 1) - svBinX(sp, b); }
static int svDbY(float db, int y0, int h) {
  float t = (SV_DB_TOP - db) / (SV_DB_TOP - SV_DB_BOT);
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  return y0 + int(t * (h - 1));
}
static int svMhzX(const spec::Spectrum& sp, float mhz) {
  const spec::Span& s = sp.span();
  return SV_GX + int((mhz - s.startMHz + s.stepMHz / 2) / (s.stepMHz * s.bins) * SV_GW);
}
// cascata: fundo azul-escuro → azul → ciano → amarelo → vermelho. O ruído de
// fundo fica já num azul visível (e não quase preto), para se ver a textura e
// perceber que a cascata está a correr mesmo sem ninguém a emitir.
static uint16_t svHeat(float above) {
  static const uint8_t st[][3] = {{8, 12, 30}, {20, 50, 140}, {30, 170, 220}, {245, 210, 60}, {255, 70, 50}};
  float t = (above + 6) / 42.0f;
  t = t < 0 ? 0 : t > 0.999f ? 0.999f : t;
  const float k = t * 4;
  const int i = int(k);
  const float f = k - i;
  auto mix = [&](int c) { return uint8_t(st[i][c] + (st[i + 1][c] - st[i][c]) * f); };
  return rgb(mix(0), mix(1), mix(2));
}

static void svFmtMHz(float mhz, char* out, size_t cap) {
  snprintf(out, cap, "%.3f", mhz);
  for (char* p = out; *p; p++)
    if (*p == '.') *p = ',';
}

static void svToast(const char* s) {
  snprintf(toastText, sizeof(toastText), "%s", s);
  toastUntil = millis() + 2500;
}

static bool specRunning() { return svRunning; }

// As faixas dependem da frequência das redes: escolhem-se na primeira vez e
// outra vez se a frequência mudar.
static void specInit(const SpecDeps& d) {
  const float f0 = d.nMarks ? d.marks[0].mhz : 868.0f;
  if (svNSpans && f0 == svSpanFor) return;
  svSpanFor = f0;
  const float f1 = d.nMarks > 1 ? d.marks[1].mhz : f0;
  svNSpans = spec::spansFor(f0, f1, svSpans, 2);
  svSpanIdx = 0;
  d.sp->configure(svSpans[0]);
  const int b = d.sp->binOf(f0);
  svCursor = b >= 0 ? b : svSpans[0].bins / 2;
  svOcc.reset();
}

static bool specStart(const SpecDeps& d) {
  svRunning = d.scan(true);
  if (!svRunning) svToast(L("O r\xC3\xA1" "dio n\xC3\xA3o responde", "Radio not responding"));
  svOcc.reset();
  svLastSweeps = d.sp->sweeps;
  return svRunning;
}
static void specStop(const SpecDeps& d) {
  if (!svRunning) return;
  d.scan(false);
  svRunning = false;
}

static void svSetSpan(const SpecDeps& d, int idx) {
  spec::Spectrum& sp = *d.sp;
  const float f = sp.freqOf(svCursor);
  svSpanIdx = idx;
  const bool fixed = sp.fixed;
  const float fixedMHz = sp.fixedMHz;
  sp.configure(svSpans[idx]);
  sp.fixed = fixed;
  sp.fixedMHz = fixedMHz;
  const int b = sp.binOf(f);
  svCursor = b >= 0 ? b : sp.span().bins / 2;
  svOcc.reset();
  if (svRunning) specStart(d);  // filtro novo
}

static void svMarkers(const SpecDeps& d, int y0, int h, bool labels) {
  const spec::Spectrum& sp = *d.sp;
  for (int i = 0; i < d.nMarks; i++) {
    const SpecMark& m = d.marks[i];
    if (sp.binOf(m.mhz) < 0) continue;
    const int x = svMhzX(sp, m.mhz);
    if (m.bwKHz > 0 && d.nMarks == 1) {  // a largura do canal, por baixo da linha
      int x0 = svMhzX(sp, m.mhz - m.bwKHz / 2000.0f), x1 = svMhzX(sp, m.mhz + m.bwKHz / 2000.0f);
      if (x1 - x0 >= 3) {
        cv.drawFastHLine(x0, y0 + h - 1, x1 - x0, m.color);
        cv.drawFastVLine(x0, y0 + h - 4, 4, m.color);
        cv.drawFastVLine(x1, y0 + h - 4, 4, m.color);
      }
    }
    for (int y = y0; y < y0 + h; y += 4) cv.drawFastVLine(x, y, 2, m.color);
    // a 1.ª à esquerda da linha, a 2.ª à direita: podem estar muito perto
    if (labels && m.label[0]) {
      const int bw = 21;
      int bx = i == 0 ? x - bw - 2 : x + 2;
      if (bx > SV_GX + SV_GW - bw) bx = SV_GX + SV_GW - bw;
      if (bx < SV_GX) bx = SV_GX;
      badge(bx, y0 + (i == 0 ? 14 : 28), m.label, m.color, bw, 12, C_BG, F_SMALLB);
    }
  }
}

// Rótulo apagado + valor colorido; devolve o x seguinte.
static int svKv(int x, int y, const char* label, const char* value, uint16_t color) {
  txt(x, y, label, C_FAINT, F_SMALL, textdatum_t::middle_left);
  x += txtW(label, F_SMALL) + 3;
  txt(x, y, value, color, F_SMALLB, textdatum_t::middle_left);
  return x + txtW(value, F_SMALLB) + 9;
}

// Indicadores do nosso canal: ruído, o sinal mais fraco que se descodifica,
// ocupação, o sinal mais forte fora do canal e a sub-banda (limite de emissão).
static void svDrawInfo(const SpecDeps& d, int y) {
  const spec::Spectrum& sp = *d.sp;
  const SpecMark& m = d.marks[0];
  char a[24], b[24], c[24];
  cv.fillRect(0, y, W, SV_INFO_H, C_BG);
  cv.drawFastHLine(SV_GX, y, SV_GW, C_LINE);
  const int y1 = y + 7, y2 = y + 19;
  int x = 6;
  if (!sp.sweeps || sp.binOf(m.mhz) < 0) {
    txt(x, y1, sp.sweeps ? L("O canal da rede est\xC3\xA1 fora desta faixa (\xE2\x86\x91\xE2\x86\x93)",
                             "The mesh channel is outside this span (\xE2\x86\x91\xE2\x86\x93)")
                         : L("Indicadores do canal: OK para medir", "Channel indicators: OK to measure"),
        C_FAINT, F_SMALL, textdatum_t::middle_left);
  } else {
    const float nf = spec::channelFloor(sp, m.mhz, m.bwKHz);
    snprintf(a, sizeof(a), "%.0f dBm", nf);
    x = svKv(x, y1, L("ru\xC3\xAD" "do", "noise"), a, noiseColor(int(nf)));
    snprintf(b, sizeof(b), "%.0f dBm", spec::minSignalDbm(nf, sp.span().bwKHz, m.bwKHz, d.sf));
    x = svKv(x, y1, L("descodifica at\xC3\xA9", "decodes down to"), b, C_TEXT);
    const int occ = svOcc.pct();
    if (occ < 0) snprintf(c, sizeof(c), "\xE2\x80\x94");
    else snprintf(c, sizeof(c), "%d %%", occ);
    svKv(x, y1, L("ocupa\xC3\xA7\xC3\xA3o", "busy"), c, occ < 0 ? C_FAINT : chutilColor(float(occ)));
  }
  x = 6;
  const int o = sp.sweeps ? spec::strongestOutside(sp, m.mhz, m.bwKHz) : -1;
  if (o >= 0) {
    char f[16];
    svFmtMHz(sp.freqOf(o), f, sizeof(f));
    snprintf(a, sizeof(a), "%s %.0f", f, sp.peak[o]);
    const float above = sp.peak[o] - sp.noiseFloor();
    x = svKv(x, y2, L("m\xC3\xA1x. fora do canal", "max. off-channel"), a, above > spec::BUSY_DB ? C_GOLD : C_DIM);
  }
  const spec::SubBand* sb = spec::subBandOf(m.mhz);
  if (sb) {
    snprintf(b, sizeof(b), "%s/h", sb->label);
    svKv(x, y2, L("sub-banda", "sub-band"), b, C_TEXT);
  } else if (spec::isEu(m.mhz)) {
    svKv(x, y2, L("sub-banda", "sub-band"), L("outra", "other"), C_DIM);
  }
}

static void svDrawSweep(const SpecDeps& d) {
  spec::Spectrum& sp = *d.sp;
  const bool info = d.sf && d.nMarks;
  const int WY = SV_WY, WH = BOTTOM - 13 - WY - (info ? SV_INFO_H : 0);
  const int bins = sp.span().bins;
  const float nf = sp.sweeps ? sp.noiseFloor() : -125;
  // sub-bandas da UE
  if (spec::isEu(sp.span().startMHz) || spec::isEu(sp.span().endMHz())) {
    const spec::SubBand* sb;
    const int n = spec::euSubBands(&sb);
    for (int i = 0; i < n; i++) {
      int x0 = svMhzX(sp, sb[i].lo), x1 = svMhzX(sp, sb[i].hi);
      if (x1 < SV_GX || x0 > SV_GX + SV_GW) continue;
      x0 = x0 < SV_GX ? SV_GX : x0;
      x1 = x1 > SV_GX + SV_GW ? SV_GX + SV_GW : x1;
      cv.fillRect(x0, SV_GY, x1 - x0, SV_GH, C_PANEL);
      txt((x0 + x1) / 2, SV_GY + 6, sb[i].label, C_FAINT, F_SMALL, textdatum_t::middle_center);
    }
  }
  // grelha dBm
  for (int db = -60; db >= -120; db -= 20) {
    const int y = svDbY(float(db), SV_GY, SV_GH);
    for (int x = SV_GX; x < SV_GX + SV_GW; x += 3) cv.drawPixel(x, y, C_LINE);
    char b[8];
    snprintf(b, sizeof(b), "%d", db);
    txt(SV_GX - 3, y, b, C_FAINT, F_SMALL, textdatum_t::middle_right);
  }
  cv.drawRect(SV_GX - 1, SV_GY - 1, SV_GW + 2, SV_GH + 2, C_LINE);
  if (sp.sweeps) {
    for (int b = 0; b < bins; b++) {  // barras do último varrimento
      const int x = svBinX(sp, b), w = svBinW(sp, b) > 1 ? svBinW(sp, b) - 1 : 1;
      const int y = svDbY(sp.cur[b], SV_GY, SV_GH);
      cv.fillRect(x, y, w, SV_GY + SV_GH - y, sp.cur[b] - nf > spec::BUSY_DB ? C_ACCENT : C_ACCENT_D);
    }
    for (int b = 0; b + 1 < bins; b++) {  // máximos e fundo
      const int x0 = svBinX(sp, b) + svBinW(sp, b) / 2, x1 = svBinX(sp, b + 1) + svBinW(sp, b + 1) / 2;
      cv.drawLine(x0, svDbY(sp.peak[b], SV_GY, SV_GH), x1, svDbY(sp.peak[b + 1], SV_GY, SV_GH), C_GOLD);
      cv.drawLine(x0, svDbY(sp.floor_[b], SV_GY, SV_GH), x1, svDbY(sp.floor_[b + 1], SV_GY, SV_GH), C_DIM);
    }
  }
  svMarkers(d, SV_GY, SV_GH, true);
  // cascata
  cv.fillRect(SV_GX, WY, SV_GW, WH, rgb(8, 12, 30));
  const int rows = sp.rowsFilled < WH ? sp.rowsFilled : WH;
  for (int r = 0; r < rows; r++) {
    const int8_t* row = sp.row(r);
    for (int b = 0; b < bins; b++) cv.drawFastHLine(svBinX(sp, b), WY + r, svBinW(sp, b), svHeat(row[b] - nf));
  }
  svMarkers(d, WY, WH, false);
  // cursor
  const int cx = svBinX(sp, svCursor) + svBinW(sp, svCursor) / 2;
  cv.drawFastVLine(cx, SV_GY, SV_GH, C_TEXT);
  cv.drawFastVLine(cx, WY, WH, C_TEXT);
  cv.fillTriangle(cx - 4, WY - 4, cx + 4, WY - 4, cx, WY, C_TEXT);
  if (info) svDrawInfo(d, WY + WH + 1);
  // eixo das frequências
  char a[16], b[16], c[16];
  svFmtMHz(sp.span().startMHz, a, sizeof(a));
  svFmtMHz((sp.span().startMHz + sp.span().endMHz()) / 2, b, sizeof(b));
  svFmtMHz(sp.span().endMHz(), c, sizeof(c));
  txt(SV_GX, BOTTOM - 6, a, C_FAINT, F_SMALL, textdatum_t::middle_left);
  txt(SV_GX + SV_GW / 2, BOTTOM - 6, b, C_FAINT, F_SMALL, textdatum_t::middle_center);
  txt(SV_GX + SV_GW, BOTTOM - 6, c, C_FAINT, F_SMALL, textdatum_t::middle_right);
  // toque: escolher a frequência (24 zonas; o mesmo sítio outra vez = →)
  const int Z = 24;
  for (int z = 0; z < Z; z++) {
    const int b0 = z * bins / Z, b1 = (z + 1) * bins / Z;
    hitAdd(svBinX(sp, b0), SV_GY, svBinX(sp, b1) - svBinX(sp, b0), WY + WH - SV_GY, HK_ROW, (b0 + b1) / 2, &svCursor,
           HF_CYCLE);
  }
}

// Ocupação no modo fixo: a parte do histórico acima do fundo.
static int svFixedBusy(const spec::Spectrum& sp) {
  if (!sp.histN) return -1;
  int busy = 0;
  for (int i = 0; i < sp.histN; i++) busy += sp.histAt(i) - sp.fixedFloor > spec::BUSY_DB;
  return (busy * 100 + sp.histN / 2) / sp.histN;
}

static void svDrawFixed(const SpecDeps& d) {
  spec::Spectrum& sp = *d.sp;
  char buf[48];
  const int y0 = TOP + 22, h = BOTTOM - 14 - y0;
  if (sp.histN) {
    snprintf(buf, sizeof(buf), "%.1f", sp.fixedLast);
    const float above = sp.fixedLast - sp.fixedFloor;
    txt(SV_GX + 4, y0 + 18, buf, above > spec::BUSY_DB ? C_ACCENT : C_TEXT, F_TITLE, textdatum_t::middle_left);
    const int w = txtW(buf, F_TITLE);
    txt(SV_GX + 8 + w, y0 + 22, "dBm", C_DIM, F_SMALL, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "%s %+.1f dB", L("acima do fundo", "above floor"), above);
    txt(SV_GX + SV_GW, y0 + 4, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
    snprintf(buf, sizeof(buf), "%s %.1f \xC2\xB7 %s %.1f", L("m\xC3\xA1x", "max"), sp.fixedMax, L("fundo", "floor"),
             sp.fixedFloor);
    txt(SV_GX + SV_GW, y0 + 16, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
    const int busy = svFixedBusy(sp);
    snprintf(buf, sizeof(buf), "%s %d %%", L("ocupado", "busy"), busy);
    txt(SV_GX + SV_GW, y0 + 28, buf, chutilColor(float(busy)), F_SMALL, textdatum_t::middle_right);
  }
  const int gy = y0 + 38, gh = h - 38;
  for (int db = -60; db >= -120; db -= 20) {
    const int y = svDbY(float(db), gy, gh);
    for (int x = SV_GX; x < SV_GX + SV_GW; x += 3) cv.drawPixel(x, y, C_LINE);
    snprintf(buf, sizeof(buf), "%d", db);
    txt(SV_GX - 3, y, buf, C_FAINT, F_SMALL, textdatum_t::middle_right);
  }
  cv.drawRect(SV_GX - 1, gy - 1, SV_GW + 2, gh + 2, C_LINE);
  const int n = sp.histN < SV_GW ? sp.histN : SV_GW;
  if (n) cv.drawFastHLine(SV_GX, svDbY(sp.fixedFloor, gy, gh), SV_GW, C_DIM);
  for (int i = 0; i + 1 < n; i++) {  // o mais recente à direita
    const int x = SV_GX + SV_GW - 1 - i;
    const float v = sp.histAt(i);
    const int y = svDbY(v, gy, gh);
    const bool hot = v - sp.fixedFloor > spec::BUSY_DB;
    cv.drawFastVLine(x, y, gy + gh - y, hot ? C_ACCENT_D : C_PANEL2);
    cv.drawLine(x, y, x - 1, svDbY(sp.histAt(i + 1), gy, gh), hot ? C_ACCENT : C_DIM);
  }
  txt(SV_GX, BOTTOM - 6, "\xE2\x86\x90 12 s", C_FAINT, F_SMALL, textdatum_t::middle_left);
  snprintf(buf, sizeof(buf), "%s: %s", L("som", "sound"), svSound ? L("ligado", "on") : L("desligado", "off"));
  txt(SV_GX + SV_GW, BOTTOM - 6, buf, svSound ? C_GOLD : C_FAINT, F_SMALL, textdatum_t::middle_right);
  hitAdd(SV_GX, gy, SV_GW, gh, HK_KEY, 's');
}

static void drawSpectrumView(const SpecDeps& d) {
  specInit(d);
  spec::Spectrum& sp = *d.sp;
  char buf[64], f[16];
  // linha de cima: frequência do cursor, valores, estado
  const float mhz = sp.fixed ? sp.fixedMHz : sp.freqOf(svCursor);
  svFmtMHz(mhz, f, sizeof(f));
  snprintf(buf, sizeof(buf), "%s MHz", f);
  txt(6, TOP + 10, buf, C_TEXT, F_BOLD, textdatum_t::middle_left);
  const int x = 8 + txtW(buf, F_BOLD);
  if (!sp.fixed && sp.sweeps) {
    snprintf(buf, sizeof(buf), "%.0f \xC2\xB7 %s %.0f \xC2\xB7 %s %.0f dBm", sp.cur[svCursor], L("m\xC3\xA1x", "max"),
             sp.peak[svCursor], L("fundo", "floor"), sp.noiseFloor());
    char cut[64];
    fit(buf, W - 6 - 62 - 6 - (x + 4), cut, sizeof(cut), F_SMALL);  // sem tocar no estado
    txt(x + 4, TOP + 10, cut, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  const char* st = svRunning ? (sp.fixed ? L("FIXO", "FIXED") : L("A VARRER", "SWEEP")) : L("PARADO", "STOPPED");
  badge(W - 6 - 62, TOP + 3, st, svRunning ? C_GOLD : C_FAINT, 62, 15, C_BG, F_SMALLB);
  hitAdd(W - 70, TOP, 70, 20, HK_KEY, '\r');

  if (sp.fixed) svDrawFixed(d);
  else svDrawSweep(d);

  if (!svRunning && !sp.sweeps && !sp.histN) {
    const int cw = 250, ch = 62, cx = (W - cw) / 2, cy = SV_GY + 30;
    cv.fillRoundRect(cx, cy, cw, ch, 8, C_PANEL);
    cv.drawRoundRect(cx, cy, cw, ch, 8, C_LINE);
    txt(W / 2, cy + 16, L("OK para varrer a banda", "OK to sweep the band"), C_TEXT, F_BOLD, textdatum_t::middle_center);
    txt(W / 2, cy + 36, d.paused1, C_DIM, F_SMALL, textdatum_t::middle_center);
    txt(W / 2, cy + 49, d.paused2, C_DIM, F_SMALL, textdatum_t::middle_center);
  }
  char hint[128];
  if (sp.fixed)
    snprintf(hint, sizeof(hint), "%s", L("\xE2\x86\x90\xE2\x86\x92|sintonizar;F|varrer;S|som;X|limpar",
                                         "\xE2\x86\x90\xE2\x86\x92|tune;F|sweep;S|sound;X|clear"));
  else
    snprintf(hint, sizeof(hint), "%s;%s;X|%s", L("OK|varrer;\xE2\x86\x91\xE2\x86\x93|faixa;F|fixo", "OK|sweep;\xE2\x86\x91\xE2\x86\x93|span;F|fixed"),
             d.keysHint, L("limpar", "clear"));
  drawHint(hint);
}

static void handleSpectrumView(const SpecDeps& d, const InputEvent& ev) {
  specInit(d);
  spec::Spectrum& sp = *d.sp;
  const int bins = sp.span().bins;
  auto moveCursor = [&](int delta) {
    svCursor = (svCursor + delta + bins) % bins;
    if (sp.fixed) {
      sp.fixedMHz = sp.freqOf(svCursor);
      sp.fixedReset();
    }
  };
  if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && (ev.key == '\r' || ev.key == ' '))) {
    if (svRunning) specStop(d);
    else specStart(d);
    return;
  }
  if (ev.kind == IN_LEFT) { moveCursor(-1); return; }
  if (ev.kind == IN_RIGHT) { moveCursor(1); return; }
  // ↑ aproxima (o pormenor das redes), ↓ afasta (a banda toda). Sem alternar:
  // um giro da trackball dá vários passos e um número par deixava tudo igual.
  if (ev.kind == IN_UP || ev.kind == IN_DOWN) {
    const int want = ev.kind == IN_UP ? svNSpans - 1 : 0;
    if (want != svSpanIdx) svSetSpan(d, want);
    return;
  }
  if (ev.kind != IN_KEY) return;
  const char k = char(tolower(ev.key));
  for (int i = 0; i < d.nMarks; i++)
    if (d.marks[i].key && k == d.marks[i].key) {
      const int b = sp.binOf(d.marks[i].mhz);
      if (b >= 0) moveCursor(b - svCursor);
      return;
    }
  switch (k) {
    case 'f':
      sp.fixed = !sp.fixed;
      sp.fixedMHz = sp.freqOf(svCursor);
      sp.fixedReset();
      if (!svRunning) specStart(d);
      break;
    case 'x':
      sp.resetPeaks();
      sp.fixedReset();
      svOcc.reset();
      break;
    case 's':
      svSound = !svSound;
      break;
    default: break;
  }
}

// Uma volta do ciclo da interface: ocupação a cada varrimento novo e o som do
// modo fixo (tiques mais rápidos quanto mais forte o sinal). true = redesenhar.
static bool spectrumTick(const SpecDeps& d, uint32_t now) {
  if (!svRunning) return false;
  const spec::Spectrum& sp = *d.sp;
  if (d.nMarks && sp.sweeps != svLastSweeps) {
    svLastSweeps = sp.sweeps;
    const SpecMark& m = d.marks[0];
    if (sp.sweeps > 1 && sp.binOf(m.mhz) >= 0)
      svOcc.add(spec::channelLevel(sp, m.mhz, m.bwKHz) - spec::channelFloor(sp, m.mhz, m.bwKHz) > spec::BUSY_DB);
  }
  if (sp.fixed && svSound && sp.histN) {
    const uint32_t iv = spec::tickIntervalMs(sp.fixedLast - sp.fixedFloor);
    if (iv && now - svLastTick >= iv) {
      svLastTick = now;
      sound::play(sound::TONE_OK);
    }
  }
  return true;
}

}  // namespace ui
